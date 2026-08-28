// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.
//
// This file contains the code that lets a tab be dragged onto a pane, rather
// than onto the tab strip. Hit-testing the pane area, previewing where the drop
// would land, previewing a tab while the drag hovers its header, and committing
// the move - for a drag that started in this window or in another one - should
// all be handled in this file. Hypothetically, in the future, the contents of
// this file could be moved to a separate class entirely.
//

#include "pch.h"
#include "TerminalPage.h"

#include "PaneDropZone.h"
#include "Remoting.h"

using namespace winrt;
using namespace winrt::Microsoft::Terminal::Settings::Model;
using namespace winrt::Windows::ApplicationModel::DataTransfer;
using namespace winrt::Windows::Foundation::Collections;
using namespace winrt::Windows::UI::Core;
using namespace winrt::Windows::UI::Xaml::Controls;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Media;
using namespace ::TerminalApp;

namespace winrt
{
    namespace MUX = Microsoft::UI::Xaml;
    namespace WUX = Windows::UI::Xaml;
    using IInspectable = Windows::Foundation::IInspectable;
}

namespace winrt::TerminalApp::implementation
{
    // Function Description:
    // - Hands out process-unique IDs for tab drags. A drag ID lets the drop
    //   target recognize the exact tab that's being dragged, which tab indices
    //   and pointers can't do safely once tabs start moving around.
    uint64_t TerminalPage::_nextTabDragId() noexcept
    {
        static std::atomic<uint64_t> nextId{ 1 };
        return nextId.fetch_add(1, std::memory_order_relaxed);
    }

    // Method Description:
    // - Determine whether a DataPackage belongs to one of our own tab drags,
    //   and if so, pull out everything a pane-area drop target needs.
    // - We deliberately require the whole set of pane-drop properties. Anything
    //   else (files, text, a foreign app's package) isn't a pane drop.
    // Return Value:
    // - The source description, or nullopt if this isn't our internal tab drag.
    std::optional<TerminalPage::PaneDragSource> TerminalPage::_paneDragSourceFromDataView(const DataPackageView& dataView) noexcept
    {
        try
        {
            if (!dataView)
            {
                return std::nullopt;
            }

            const auto& props{ dataView.Properties() };

            // Same-process only, exactly like the tab strip drop path.
            if (winrt::unbox_value_or<uint32_t>(props.TryLookup(TabDragPidKey), 0u) != GetCurrentProcessId())
            {
                return std::nullopt;
            }

            const auto& windowIdObj{ props.TryLookup(TabDragWindowIdKey) };
            if (!windowIdObj)
            {
                return std::nullopt;
            }

            PaneDragSource source{};
            source.windowId = winrt::unbox_value_or<uint64_t>(windowIdObj, 0ull);
            source.dragId = winrt::unbox_value_or<uint64_t>(props.TryLookup(TabDragIdKey), 0ull);
            source.minSize.Width = winrt::unbox_value_or<float>(props.TryLookup(TabDragSourceMinWidthKey), 0.0f);
            source.minSize.Height = winrt::unbox_value_or<float>(props.TryLookup(TabDragSourceMinHeightKey), 0.0f);

            if (source.dragId == 0 || !(source.minSize.Width > 0.0f) || !(source.minSize.Height > 0.0f))
            {
                return std::nullopt;
            }

            return source;
        }
        CATCH_LOG();
        return std::nullopt;
    }

    // Method Description:
    // - Describe this drag in `data`: our window and process, plus - if this tab
    //   could become a pane somewhere - everything a pane-area drop target needs
    //   to validate itself against it.
    // - The Settings tab stays draggable as a tab, but it can never become a
    //   pane. Omitting the pane properties keeps content targets from ever
    //   recognizing it as a pane drop.
    // Return Value:
    // - The ID identifying this drag, or 0 if this tab can't become a pane.
    uint64_t TerminalPage::_describeTabDrag(const DataPackage& data, const winrt::com_ptr<Tab>& tab) const
    {
        const auto& props{ data.Properties() };
        props.Insert(TabDragWindowIdKey, winrt::box_value(_WindowProperties.WindowId()));
        props.Insert(TabDragPidKey, winrt::box_value<uint32_t>(GetCurrentProcessId()));

        if (!_tabSupportsPaneDrop(tab))
        {
            return 0;
        }

        // Identify this specific drag, so that a pane-area drop target in this
        // window can tell that we're the tab being dragged.
        const auto dragId{ _nextTabDragId() };

        // The whole dragged tree has to fit into half of whatever pane it's
        // dropped on, so the target needs to know how big it is.
        const auto sourceMinSize{ tab->GetMinSize() };

        props.Insert(TabDragIdKey, winrt::box_value<uint64_t>(dragId));
        props.Insert(TabDragSourceMinWidthKey, winrt::box_value<float>(sourceMinSize.Width));
        props.Insert(TabDragSourceMinHeightKey, winrt::box_value<float>(sourceMinSize.Height));
        return dragId;
    }

    // Method Description:
    // - Can `tab` take part in a pane drop, as either end of it? The settings
    //   tab isn't a terminal tab, and we never split it.
    bool TerminalPage::_tabSupportsPaneDrop(const winrt::com_ptr<Tab>& tab) const noexcept
    {
        return tab && tab->GetRootPane() && *tab != _settingsTab;
    }

    bool TerminalPage::_tabSupportsPaneDrop(const winrt::TerminalApp::Tab& tab) const
    {
        return tab && _tabSupportsPaneDrop(_GetTabImpl(tab));
    }

    // Method Description:
    // - Is `tab` the very tab that this drag is carrying? Only possible when the
    //   drag started in this window.
    bool TerminalPage::_paneDragSourceIsTab(const PaneDragSource& source, const winrt::com_ptr<Tab>& tab) const
    {
        return tab &&
               _stashed.draggedTab &&
               source.windowId == _WindowProperties.WindowId() &&
               source.dragId == _stashed.dragId &&
               _stashed.draggedTab.get() == tab.get();
    }

    // Method Description:
    // - Get `pane`'s root element's bounds, in TabContent coordinates.
    // - Panes that aren't currently in TabContent's visual tree (other tabs, or
    //   the hidden panes of a zoomed tab) are rejected.
    // Return Value:
    // - true if `bounds` was filled in with a non-empty rect.
    bool TerminalPage::_paneBoundsInTabContent(const std::shared_ptr<Pane>& pane, winrt::Windows::Foundation::Rect& bounds) const
    {
        bounds = { 0, 0, 0, 0 };

        if (!pane || !_tabContent)
        {
            return false;
        }

        try
        {
            const auto& element{ pane->GetRootElement() };
            if (!element || element.XamlRoot() != _tabContent.XamlRoot())
            {
                return false;
            }

            const auto width{ static_cast<float>(element.ActualWidth()) };
            const auto height{ static_cast<float>(element.ActualHeight()) };
            if (!(width > 0.0f) || !(height > 0.0f))
            {
                return false;
            }

            const auto origin{ element.TransformToVisual(_tabContent).TransformPoint({ 0, 0 }) };
            bounds = { origin.X, origin.Y, width, height };
            return true;
        }
        CATCH_LOG();
        return false;
    }

    // Method Description:
    // - Find the leaf pane of `tab` under `point` (in TabContent coordinates).
    // - A zoomed tab only draws its active pane, so that's the only pane that
    //   can be targeted there.
    // Return Value:
    // - The leaf pane, and its bounds via `bounds`, or nullptr.
    std::shared_ptr<Pane> TerminalPage::_paneDropLeafForPoint(const winrt::com_ptr<Tab>& tab,
                                                              const winrt::Windows::Foundation::Point& point,
                                                              winrt::Windows::Foundation::Rect& bounds) const
    {
        bounds = { 0, 0, 0, 0 };

        if (!tab)
        {
            return nullptr;
        }

        const auto contains = [&point](const winrt::Windows::Foundation::Rect& r) noexcept {
            return point.X >= r.X && point.X <= (r.X + r.Width) &&
                   point.Y >= r.Y && point.Y <= (r.Y + r.Height);
        };

        if (tab->IsZoomed())
        {
            const auto active{ tab->GetActivePane() };
            winrt::Windows::Foundation::Rect activeBounds{};
            if (active && _paneBoundsInTabContent(active, activeBounds) && contains(activeBounds))
            {
                bounds = activeBounds;
                return active;
            }
            return nullptr;
        }

        const auto root{ tab->GetRootPane() };
        if (!root)
        {
            return nullptr;
        }

        winrt::Windows::Foundation::Rect hitBounds{};
        const auto hit{ root->WalkTree([&](const auto& p) -> std::shared_ptr<Pane> {
            // Only leaves are splittable targets. Non-leaves have no content.
            if (!p->GetContent())
            {
                return nullptr;
            }

            winrt::Windows::Foundation::Rect paneBounds{};
            if (_paneBoundsInTabContent(p, paneBounds) && contains(paneBounds))
            {
                hitBounds = paneBounds;
                return p;
            }
            return nullptr;
        }) };

        if (hit)
        {
            bounds = hitBounds;
        }
        return hit;
    }

    // Function Description:
    // - The exact half of `paneBounds` that a dropped pane would occupy.
    winrt::Windows::Foundation::Rect TerminalPage::_paneDropPreviewBounds(const winrt::Windows::Foundation::Rect& paneBounds,
                                                                         const SplitDirection direction) noexcept
    {
        const auto halfWidth{ paneBounds.Width / 2.0f };
        const auto halfHeight{ paneBounds.Height / 2.0f };

        switch (direction)
        {
        case SplitDirection::Left:
            return { paneBounds.X, paneBounds.Y, halfWidth, paneBounds.Height };
        case SplitDirection::Right:
            return { paneBounds.X + halfWidth, paneBounds.Y, halfWidth, paneBounds.Height };
        case SplitDirection::Up:
            return { paneBounds.X, paneBounds.Y, paneBounds.Width, halfHeight };
        case SplitDirection::Down:
            return { paneBounds.X, paneBounds.Y + halfHeight, paneBounds.Width, halfHeight };
        default:
            return paneBounds;
        }
    }

    bool TerminalPage::PaneDropTarget::operator==(const PaneDropTarget& other) const noexcept
    {
        return tabIndex == other.tabIndex &&
               paneId == other.paneId &&
               direction == other.direction &&
               previewBounds.X == other.previewBounds.X &&
               previewBounds.Y == other.previewBounds.Y &&
               previewBounds.Width == other.previewBounds.Width &&
               previewBounds.Height == other.previewBounds.Height;
    }

    // Method Description:
    // - Work out what a drop at `point` (in TabContent coordinates) would do.
    // - Rejects everything that couldn't be committed: the settings tab, the
    //   dragged tab targeting itself, panes that aren't laid out, the center
    //   dead zone, and splits that neither tree would fit in.
    // Return Value:
    // - A fully validated target, or nullopt if a drop here isn't allowed.
    std::optional<TerminalPage::PaneDropTarget> TerminalPage::_calculatePaneDropTarget(const winrt::Windows::Foundation::Point& point,
                                                                                       const PaneDragSource& source) const
    {
        if (!_tabContent)
        {
            return std::nullopt;
        }

        const auto contentWidth{ static_cast<float>(_tabContent.ActualWidth()) };
        const auto contentHeight{ static_cast<float>(_tabContent.ActualHeight()) };
        if (!(contentWidth > 0.0f) || !(contentHeight > 0.0f))
        {
            return std::nullopt;
        }

        const auto tabIndex{ _GetFocusedTabIndex() };
        const auto projectedTab{ _GetFocusedTab() };
        const auto tab{ _GetFocusedTabImpl() };
        if (!tabIndex || !projectedTab || !_tabSupportsPaneDrop(tab))
        {
            return std::nullopt;
        }

        // Dropping a tab onto itself is a no-op, and would destroy the tab.
        if (_paneDragSourceIsTab(source, tab))
        {
            return std::nullopt;
        }

        winrt::Windows::Foundation::Rect paneBounds{};
        const auto leaf{ _paneDropLeafForPoint(tab, point, paneBounds) };
        if (!leaf)
        {
            return std::nullopt;
        }

        // We identify the destination by ID, so that we can revalidate it later
        // without holding the pane alive.
        const auto paneId{ leaf->Id() };
        if (!paneId)
        {
            return std::nullopt;
        }

        const auto zone{ PaneDropZoneForPoint(paneBounds, point) };
        if (!zone)
        {
            // Center dead zone: leave tab reorder/tear-out alone.
            return std::nullopt;
        }

        // Both the target's remaining half and the whole dragged tree have to fit.
        const auto realDirection{ tab->PreCalculateCanSplit(leaf,
                                                            *zone,
                                                            PaneDropSplitSize,
                                                            { contentWidth, contentHeight },
                                                            source.minSize) };
        if (!realDirection)
        {
            return std::nullopt;
        }

        PaneDropTarget target{};
        target.tab = winrt::make_weak(projectedTab);
        target.pane = leaf;
        target.tabIndex = *tabIndex;
        target.paneId = *paneId;
        target.direction = *realDirection;
        target.paneBounds = paneBounds;
        target.previewBounds = _paneDropPreviewBounds(paneBounds, *realDirection);
        return target;
    }

    // Method Description:
    // - Recompute the drop target for `point` and keep the preview in sync.
    // Return Value:
    // - true if a drop at `point` would be accepted.
    bool TerminalPage::_updatePaneDropTarget(const winrt::Windows::Foundation::Point& point, const PaneDragSource& source)
    {
        auto target{ _calculatePaneDropTarget(point, source) };
        if (!target)
        {
            _paneDropTarget = std::nullopt;
            _hidePaneDropPreview();
            return false;
        }

        if (!_paneDropTarget || !(*_paneDropTarget == *target))
        {
            _paneDropTarget = std::move(target);
            _showPaneDropPreview(*_paneDropTarget);
        }
        return true;
    }

    // Method Description:
    // - Outline the pane a drop would land on, and fill the half of it the
    //   dropped tree would take.
    // - The overlay is delay-loaded: the first preview of the session realizes
    //   it, and every later one finds it already there.
    void TerminalPage::_showPaneDropPreview(const PaneDropTarget& target)
    {
        if (!PaneDropOverlay())
        {
            std::ignore = FindName(L"PaneDropOverlay");
        }

        const auto& overlay{ PaneDropOverlay() };
        const auto& outline{ PaneDropTargetOutline() };
        const auto& preview{ PaneDropPreview() };
        if (!overlay || !outline || !preview)
        {
            return;
        }

        // Themed resources, resolved once per theme change into _paneResources.
        outline.BorderBrush(_paneResources.dropTargetBorderBrush);
        preview.BorderBrush(_paneResources.dropTargetBorderBrush);
        preview.Background(_paneResources.dropPreviewBrush);

        Canvas::SetLeft(outline, target.paneBounds.X);
        Canvas::SetTop(outline, target.paneBounds.Y);
        outline.Width(target.paneBounds.Width);
        outline.Height(target.paneBounds.Height);

        Canvas::SetLeft(preview, target.previewBounds.X);
        Canvas::SetTop(preview, target.previewBounds.Y);
        preview.Width(target.previewBounds.Width);
        preview.Height(target.previewBounds.Height);

        overlay.Visibility(Visibility::Visible);
    }

    void TerminalPage::_hidePaneDropPreview()
    {
        if (const auto& overlay{ PaneDropOverlay() })
        {
            overlay.Visibility(Visibility::Collapsed);
        }
    }

    // Method Description:
    // - Drop the target we were previewing, and the preview with it.
    // - Idempotent, so DragLeave, Drop, TabDragCompleted, the drag watchdog and
    //   teardown can all call it, in any order and any number of times.
    void TerminalPage::_clearPaneDropState()
    {
        _paneDropTarget = std::nullopt;
        _hidePaneDropPreview();
    }

    // Method Description:
    // - Turn an already-validated drop target into the identity-based form we
    //   can safely hold onto: weak references plus the IDs needed to prove,
    //   later, that we're still looking at the same tab and the same pane.
    // Return Value:
    // - nullopt if the target no longer describes a real tab/pane of ours.
    std::optional<TerminalPage::PendingPaneDropTarget> TerminalPage::_makePendingPaneDropTarget(const PaneDropTarget& target) const
    {
        const auto tab{ target.tab.get() };
        if (!tab)
        {
            return std::nullopt;
        }

        uint32_t tabIndex{};
        if (!_tabs.IndexOf(tab, tabIndex))
        {
            return std::nullopt;
        }

        const auto tabImpl{ _GetTabImpl(tab) };
        if (!_tabSupportsPaneDrop(tabImpl))
        {
            return std::nullopt;
        }

        const auto pane{ target.pane.lock() };
        if (!pane || tabImpl->GetRootPane()->FindPane(target.paneId) != pane)
        {
            return std::nullopt;
        }

        PendingPaneDropTarget pending{};
        pending.tab = winrt::make_weak(tab);
        pending.pane = pane;
        pending.paneId = target.paneId;
        pending.direction = target.direction;
        return pending;
    }

    // Method Description:
    // - Remember where a drop from one of our own tabs should land. The source
    //   tab is held strongly, because we're going to take its root apart and the
    //   tab-drag machinery is free to let go of it before we run.
    // Return Value:
    // - true if we stashed something.
    bool TerminalPage::_stashPendingLocalPaneMove(const PaneDropTarget& target,
                                                  const winrt::com_ptr<Tab>& sourceTab)
    {
        _clearPendingPaneMoves();

        if (!sourceTab)
        {
            return false;
        }

        auto pending{ _makePendingPaneDropTarget(target) };
        if (!pending)
        {
            return false;
        }

        PendingLocalPaneMove move{};
        move.target = std::move(*pending);
        move.sourceTab = sourceTab;
        _pendingLocalPaneMove = std::move(move);
        return true;
    }

    // Method Description:
    // - Remember where the content of a drop from *another* window should land,
    //   along with the tabs we already had. Whichever tab isn't in that snapshot
    //   afterwards is the temporary tab the transfer created for us.
    // Return Value:
    // - true if we stashed something.
    bool TerminalPage::_stashPendingRemotePaneMove(const PaneDropTarget& target)
    {
        _clearPendingPaneMoves();

        auto pending{ _makePendingPaneDropTarget(target) };
        if (!pending)
        {
            return false;
        }

        PendingRemotePaneMove move{};
        move.target = std::move(*pending);
        move.preexistingTabs = _snapshotTabIdentities();
        _pendingRemotePaneMove = std::move(move);
        return true;
    }

    // Method Description:
    // - Forget any accepted-but-uncommitted drop. Idempotent, and safe to call
    //   from cleanup paths that may or may not have been the one to set it.
    void TerminalPage::_clearPendingPaneMoves() noexcept
    {
        _pendingLocalPaneMove = std::nullopt;
        _pendingRemotePaneMove = std::nullopt;
    }

    // Method Description:
    // - Take the pending local move, if there is one. The state is gone from the
    //   page whether or not the caller goes on to succeed: this is the one-shot
    //   guarantee that keeps a re-entrant commit from running twice.
    std::optional<TerminalPage::PendingLocalPaneMove> TerminalPage::_takePendingLocalPaneMove() noexcept
    {
        return std::exchange(_pendingLocalPaneMove, std::nullopt);
    }

    // Method Description:
    // - Take the pending remote move, if there is one. See
    //   _takePendingLocalPaneMove for the one-shot semantics.
    std::optional<TerminalPage::PendingRemotePaneMove> TerminalPage::_takePendingRemotePaneMove() noexcept
    {
        return std::exchange(_pendingRemotePaneMove, std::nullopt);
    }

    // Method Description:
    // - Snapshot the tabs we have right now, by identity.
    std::vector<winrt::TerminalApp::Tab> TerminalPage::_snapshotTabIdentities() const
    {
        std::vector<winrt::TerminalApp::Tab> tabs;
        tabs.reserve(_tabs.Size());
        for (const auto& tab : _tabs)
        {
            tabs.emplace_back(tab);
        }
        return tabs;
    }

    // Method Description:
    // - Find the one tab that has appeared since `preexisting` was taken.
    // - Identity, never index: a transfer can reorder the tab strip, and the
    //   user can be adding or closing tabs while all this happens.
    // Return Value:
    // - That tab, or nullptr unless *exactly* one tab is new. If more than one
    //   appeared we can't tell which one is ours, and guessing would move
    //   somebody else's terminal.
    winrt::TerminalApp::Tab TerminalPage::_tabAddedSinceSnapshot(const std::vector<winrt::TerminalApp::Tab>& preexisting) const
    {
        winrt::TerminalApp::Tab found{ nullptr };

        for (const auto& tab : _tabs)
        {
            if (std::find(preexisting.begin(), preexisting.end(), tab) != preexisting.end())
            {
                continue;
            }

            if (found)
            {
                return nullptr;
            }
            found = tab;
        }

        return found;
    }

    // Method Description:
    // - Prove that a pending target is still good, immediately before we mutate
    //   anything. This is the last line of defence: between accepting the drop
    //   and committing it, the destination tab can be closed, the destination
    //   pane can be split or closed, and the window can be resized.
    // - Deliberately free of side effects. In particular it never unzooms:
    //   unzooming is a commit, and this runs before we've decided to commit.
    // Arguments:
    // - target: the pending target to check.
    // - incomingMinSize: the minimum size of the tree that would be attached.
    // - availableSpace: the space the destination tab has to lay out in.
    // Return Value:
    // - The live tab, pane and resolved direction, or nullopt if this drop can
    //   no longer be committed.
    std::optional<TerminalPage::ResolvedPaneDropTarget> TerminalPage::_resolvePendingPaneDrop(const PendingPaneDropTarget& target,
                                                                                              const winrt::Windows::Foundation::Size& incomingMinSize,
                                                                                              const winrt::Windows::Foundation::Size& availableSpace) const
    {
        const auto tab{ target.tab.get() };
        if (!tab)
        {
            return std::nullopt;
        }

        // The tab may still be alive but no longer ours - closed, or moved to
        // another window.
        uint32_t index{};
        if (!_tabs.IndexOf(tab, index))
        {
            return std::nullopt;
        }

        const auto tabImpl{ _GetTabImpl(tab) };
        if (!_tabSupportsPaneDrop(tabImpl))
        {
            return std::nullopt;
        }

        const auto pane{ target.pane.lock() };
        if (!pane)
        {
            return std::nullopt;
        }

        // The pane object can outlive its place in the tree. Only the tree is
        // authoritative, so ask it, and make sure the ID still names this pane.
        if (tabImpl->GetRootPane()->FindPane(target.paneId) != pane)
        {
            return std::nullopt;
        }

        // A zoomed tab only draws its zoomed pane. Anything else is invisible,
        // so the user cannot have meant it.
        if (tabImpl->IsZoomed() && tabImpl->GetActivePane() != pane)
        {
            return std::nullopt;
        }

        const auto direction{ tabImpl->PreCalculateCanSplit(pane,
                                                            target.direction,
                                                            PaneDropSplitSize,
                                                            availableSpace,
                                                            incomingMinSize) };
        if (!direction)
        {
            return std::nullopt;
        }

        ResolvedPaneDropTarget resolved{};
        resolved.tab = tabImpl;
        resolved.pane = pane;
        resolved.direction = *direction;
        return resolved;
    }

    // Method Description:
    // - _resolvePendingPaneDrop against the space our content area has right now.
    std::optional<TerminalPage::ResolvedPaneDropTarget> TerminalPage::_resolvePendingPaneDrop(const PendingPaneDropTarget& target,
                                                                                              const winrt::Windows::Foundation::Size& incomingMinSize) const
    {
        if (!_tabContent)
        {
            return std::nullopt;
        }

        const winrt::Windows::Foundation::Size availableSpace{ static_cast<float>(_tabContent.ActualWidth()),
                                                               static_cast<float>(_tabContent.ActualHeight()) };
        if (!(availableSpace.Width > 0.0f) || !(availableSpace.Height > 0.0f))
        {
            return std::nullopt;
        }

        return _resolvePendingPaneDrop(target, incomingMinSize, availableSpace);
    }

    // Method Description:
    // - Shared DragEnter/DragOver body for the pane area.
    // - Only ever acts on one of our own tab drags. Anything else - files, text,
    //   another app's package - is left exactly as TermControl left it, so the
    //   existing copy-on-drop behaviour is untouched.
    void TerminalPage::_trackPaneDragOverContent(const winrt::Windows::UI::Xaml::DragEventArgs& e)
    {
        const auto source{ _paneDragSourceFromDataView(e.DataView()) };
        if (!source || !_tabContent)
        {
            return;
        }

        // The pointer has left the tab strip, so stop hunting for a new tab to
        // preview and keep whichever one we already switched to.
        _markTabHoverDragEnteredContent();
        _refreshTabDragLeakGuard();

        // Never trust the previous position: the tab under us can change.
        if (_updatePaneDropTarget(e.GetPosition(_tabContent), *source))
        {
            e.AcceptedOperation(DataPackageOperation::Move);
            e.Handled(true);
        }
        else
        {
            // AcceptedOperation is sticky across DragOver messages. Explicitly
            // clear a previous edge target so the center still tears out.
            e.AcceptedOperation(DataPackageOperation::None);
            e.Handled(true);
        }
    }

    void TerminalPage::_onTabContentDragEnter(const winrt::Windows::Foundation::IInspectable& /*sender*/,
                                              const winrt::Windows::UI::Xaml::DragEventArgs& e)
    {
        _trackPaneDragOverContent(e);
    }

    void TerminalPage::_onTabContentDragOver(const winrt::Windows::Foundation::IInspectable& /*sender*/,
                                             const winrt::Windows::UI::Xaml::DragEventArgs& e)
    {
        _trackPaneDragOverContent(e);
    }

    // Method Description:
    // - The drag left the pane area, or moved between two descendants of it.
    // - We can't tell those apart, so this only undoes the *preview*. The very
    //   next DragEnter/DragOver puts it back. In particular it must never touch
    //   an accepted-but-uncommitted drop: WinUI raises DragLeave after Drop.
    void TerminalPage::_onTabContentDragLeave(const winrt::Windows::Foundation::IInspectable& /*sender*/,
                                              const winrt::Windows::UI::Xaml::DragEventArgs& e)
    {
        if (!_paneDragSourceFromDataView(e.DataView()))
        {
            return;
        }

        _paneDropTarget = std::nullopt;
        _hidePaneDropPreview();
        // The leak guard is still our only backstop for a drag that just stops
        // existing, so keep it armed rather than letting this be the end of it.
        _refreshTabDragLeakGuard();
    }

    // Method Description:
    // - A tab was dropped onto the pane area. Work out - from scratch - what
    //   that means, stash it, and let the rest of the drag machinery unwind.
    // - Nothing is mutated here. A same-window drop happens while WinUI still
    //   owns the reorder, so committing here would corrupt the tab strip.
    void TerminalPage::_onTabContentDrop(const winrt::Windows::Foundation::IInspectable& /*sender*/,
                                         const winrt::Windows::UI::Xaml::DragEventArgs& e)
    {
        const auto source{ _paneDragSourceFromDataView(e.DataView()) };
        if (!source || !_tabContent)
        {
            return;
        }

        // Recompute the target: the preview can be stale by a frame, and it is
        // never what we commit against.
        const auto target{ _calculatePaneDropTarget(e.GetPosition(_tabContent), *source) };
        _clearPaneDropState();
        if (!target)
        {
            e.AcceptedOperation(DataPackageOperation::None);
            e.Handled(true);
            return;
        }

        const auto sameWindow{ source->windowId == _WindowProperties.WindowId() };
        auto stashed{ false };

        if (sameWindow)
        {
            // It has to be the exact tab we're dragging right now, not merely a
            // drag that claims our window ID.
            if (_stashed.draggedTab && _stashed.dragId == source->dragId)
            {
                stashed = _stashPendingLocalPaneMove(*target, _stashed.draggedTab);
            }
        }
        else
        {
            stashed = _stashPendingRemotePaneMove(*target);
        }

        if (!stashed)
        {
            e.AcceptedOperation(DataPackageOperation::None);
            e.Handled(true);
            return;
        }

        // Only now: accepting a Move is what suppresses TabDroppedOutside.
        e.AcceptedOperation(DataPackageOperation::Move);
        e.Handled(true);

        if (sameWindow)
        {
            // _TabDragCompleted posts the commit once WinUI is done with the
            // dragged container.
            return;
        }

        // Ask the source window for its content. This whole chain is
        // synchronous, and lands in AttachContent below. UINT32_MAX is "no
        // particular tab index", which makes the source's content arrive as a
        // temporary new tab rather than being replayed into an existing tree.
        auto clearRemote = wil::scope_exit([this]() noexcept { _pendingRemotePaneMove = std::nullopt; });
        const auto request{ winrt::make_self<RequestReceiveContentArgs>(source->windowId,
                                                                        _WindowProperties.WindowId(),
                                                                        UINT32_MAX) };
        RequestReceiveContent.raise(*this, *request);
    }

    // Method Description:
    // - Splice an already-detached tree into a validated target, or - if that
    //   somehow fails - give it a tab of its own. Content is never dropped.
    // Return Value:
    // - true if it landed where the user aimed it.
    bool TerminalPage::_attachDetachedRootToTarget(std::shared_ptr<Pane> root, const ResolvedPaneDropTarget& resolved)
    {
        if (!root)
        {
            return false;
        }

        if (resolved.tab && resolved.tab->AttachPane(root, resolved.pane, resolved.direction, PaneDropSplitSize))
        {
            _selectTabForDrag(*resolved.tab, true);

            // Same user-visible operation as movePane, so announce it the same way.
            if (auto autoPeer = Automation::Peers::FrameworkElementAutomationPeer::FromElement(*this))
            {
                autoPeer.RaiseNotificationEvent(Automation::Peers::AutomationNotificationKind::ActionCompleted,
                                                Automation::Peers::AutomationNotificationProcessing::ImportantMostRecent,
                                                RS_fmt(L"TerminalPage_PaneMovedAnnouncement_ExistingTab", resolved.tab->Title()),
                                                L"TerminalPageMovePaneToExistingTab" /* unique name for this notification category */);
            }
            return true;
        }

        // We're past the point of no return: the tree has no home. A normal tab
        // is a worse outcome than the user asked for, but it isn't data loss.
        _CreateNewTabFromPane(std::move(root));
        return false;
    }

    // Method Description:
    // - Take `tab` out of zoom so that its real tree is the one we operate on.
    // - The tab we're showing has to go through _UnZoomIfNeeded, which also
    //   drops the zoomed content out of TabContent; any other tab isn't in the
    //   content area at all, so a bare ExitZoom is both correct and enough.
    void TerminalPage::_exitZoomForPaneMove(const winrt::com_ptr<Tab>& tab)
    {
        if (!tab || !tab->IsZoomed())
        {
            return;
        }

        if (const auto focused{ _GetFocusedTabImpl() }; focused && focused.get() == tab.get())
        {
            _UnZoomIfNeeded();
        }
        else
        {
            tab->ExitZoom();
        }
    }

    // Method Description:
    // - Move the whole tree of `sourceTab` onto the pending target's pane. This
    //   is the shared body of both commit flavours: everything is revalidated
    //   here, and nothing is detached until every check has passed.
    // Arguments:
    // - sourceTab: the tab whose root we're moving. It is emptied and removed.
    // - target: the accepted destination, as captured at drop time.
    // - restoreSelectionOnFailure: what a *pre-mutation* failure should do with
    //   the tab we previewed for this drag. The local path has nothing to show
    //   for the drag and puts the pre-hover selection back; the remote path has
    //   already landed the content as a tab and leaves the selection alone.
    // Return Value:
    // - true if the tree landed on the target pane.
    bool TerminalPage::_commitPaneMove(const winrt::com_ptr<Tab>& sourceTab,
                                       const PendingPaneDropTarget& target,
                                       const bool restoreSelectionOnFailure)
    {
        const auto fail = [&]() {
            _endPaneDrag(restoreSelectionOnFailure, restoreSelectionOnFailure);
            return false;
        };

        uint32_t sourceIndex{};
        if (!sourceTab || !_tabs.IndexOf(*sourceTab, sourceIndex) || !_tabSupportsPaneDrop(sourceTab))
        {
            return fail();
        }

        auto resolved{ _resolvePendingPaneDrop(target, sourceTab->GetMinSize()) };
        if (!resolved || resolved->tab.get() == sourceTab.get())
        {
            return fail();
        }

        const auto destinationTab{ resolved->tab };
        const auto sourceWasZoomed{ sourceTab->IsZoomed() };
        const auto destinationWasZoomed{ destinationTab->IsZoomed() };
        const auto failAfterUnzoom = [&]() {
            if (sourceWasZoomed && !sourceTab->IsZoomed())
            {
                sourceTab->EnterZoom();
            }
            if (destinationWasZoomed && !destinationTab->IsZoomed())
            {
                destinationTab->EnterZoom();
            }
            return fail();
        };

        // Both trees have to be in their real (unzoomed) shape before we can
        // touch them, and unzooming changes the space available, so re-prove
        // the target afterwards.
        _exitZoomForPaneMove(sourceTab);
        _exitZoomForPaneMove(destinationTab);

        resolved = _resolvePendingPaneDrop(target, sourceTab->GetMinSize());
        if (!resolved || resolved->tab.get() == sourceTab.get())
        {
            return failAfterUnzoom();
        }

        // Past here we mutate. DetachRoot raises the tab's Closed event, which
        // removes the now-empty source tab through the normal lifecycle.
        auto root{ sourceTab->DetachRoot() };
        if (!root)
        {
            return failAfterUnzoom();
        }

        uint32_t leftover{};
        if (_tabs.IndexOf(*sourceTab, leftover))
        {
            _RemoveTab(*sourceTab);
        }

        const auto attached{ _attachDetachedRootToTarget(std::move(root), *resolved) };

        _markTabHoverDropCommitted();
        _endPaneDrag(false);
        return attached;
    }

    // Method Description:
    // - Commit a drop whose source tab is one of ours. Posted from the tail of
    //   _TabDragCompleted, so the tab strip is settled by the time we run.
    // - A failure here leaves the source tab exactly as it was.
    // Return Value:
    // - true if the move happened.
    bool TerminalPage::_commitPendingLocalPaneMove()
    {
        auto move{ _takePendingLocalPaneMove() };
        if (!move)
        {
            return false;
        }

        return _commitPaneMove(move->sourceTab, move->target, true);
    }

    // Method Description:
    // - Commit a drop whose content came from another window. By the time we're
    //   called the transfer has already happened: the content is sitting in a
    //   temporary tab of ours, and the source tab is gone.
    // - Every failure below therefore leaves that temporary tab in place. This
    //   must never become a no-op.
    // Return Value:
    // - true if the temporary tab was merged into the target.
    bool TerminalPage::_commitPendingRemotePaneMove(PendingRemotePaneMove& move)
    {
        const auto tempTab{ _tabAddedSinceSnapshot(move.preexistingTabs) };
        if (!tempTab)
        {
            // No new tab, or more than one: we can't tell which is ours, and
            // guessing would move somebody else's terminal.
            return false;
        }

        // The transfer is not supposed to be able to produce a settings tab, but
        // we're about to take this tree apart on the strength of "it wasn't here
        // before", so prove it rather than assume it.
        return _commitPaneMove(_GetTabImpl(tempTab), move.target, false);
    }

    // Method Description:
    // - Run the same-window commit once the dispatcher is clear of the drag.
    void TerminalPage::_postPendingLocalPaneMove()
    {
        if (!_pendingLocalPaneMove)
        {
            return;
        }

        Dispatcher().RunAsync(CoreDispatcherPriority::Normal, [weakThis{ get_weak() }]() {
            if (const auto page{ weakThis.get() })
            {
                page->_commitPendingLocalPaneMove();
            }
        });
    }

    // Method Description:
    // - A tab is going away. Drop every reference the pane-drag machinery holds
    //   to it, so that cleanup can't restore a dead tab and a later commit can't
    //   resurrect one. Consumers take their state before they mutate anything,
    //   so this never pulls the rug out from under one.
    void TerminalPage::_forgetTabInPaneDragState(const winrt::TerminalApp::Tab& tab)
    {
        if (!tab)
        {
            return;
        }

        if (_tabHoverSwitch.pendingTab == tab)
        {
            _tabHoverSwitchTimer.Stop();
            _tabHoverSwitch.pendingTab = nullptr;
        }
        if (_tabHoverSwitch.switchedTab == tab)
        {
            _tabHoverSwitch.switchedTab = nullptr;
        }
        if (_tabHoverSwitch.restoreTab == tab)
        {
            _tabHoverSwitch.restoreTab = nullptr;
        }

        if (_pendingLocalPaneMove &&
            (_pendingLocalPaneMove->target.tab.get() == tab ||
             (_pendingLocalPaneMove->sourceTab && *_pendingLocalPaneMove->sourceTab == tab)))
        {
            _pendingLocalPaneMove = std::nullopt;
        }

        if (_pendingRemotePaneMove && _pendingRemotePaneMove->target.tab.get() == tab)
        {
            _pendingRemotePaneMove = std::nullopt;
        }
    }

    // Function Description:
    // - Is `point`, expressed relative to an element's top-left corner, inside
    //   an element of `width` x `height`?
    bool TerminalPage::_pointWithinSize(const winrt::Windows::Foundation::Point& point, const double width, const double height) noexcept
    {
        return point.X >= 0.0f && point.X < static_cast<float>(width) &&
               point.Y >= 0.0f && point.Y < static_cast<float>(height);
    }

    // Method Description:
    // - Which tab is the drag pointer actually over?
    // - We ask each tab's own header where the pointer is, rather than trusting
    //   the selected index. The selection is exactly what we're about to
    //   change, so it can't also be our source of truth.
    // Return Value:
    // - The hovered tab, or nullptr if the pointer isn't over one.
    winrt::TerminalApp::Tab TerminalPage::_tabStripTabUnderPoint(const winrt::Windows::UI::Xaml::DragEventArgs& e) const
    {
        for (const auto& tab : _tabs)
        {
            if (const auto item{ tab.TabViewItem() })
            {
                if (_pointWithinSize(e.GetPosition(item), item.ActualWidth(), item.ActualHeight()))
                {
                    return tab;
                }
            }
        }
        return nullptr;
    }

    // Method Description:
    // - Can we preview `tab` as a pane-drop destination for this drag?
    // - The settings tab has no terminal panes, and in the source window the
    //   dragged tab itself can never be its own destination.
    bool TerminalPage::_canHoverSwitchToTab(const winrt::TerminalApp::Tab& tab, const PaneDragSource& source) const
    {
        return _tabSupportsPaneDrop(tab) && !_paneDragSourceIsTab(source, _GetTabImpl(tab));
    }

    // Method Description:
    // - Called for every tab-strip DragOver of one of our own tab drags. Keeps
    //   the 500ms hover timer pointed at whatever tab is under the pointer.
    void TerminalPage::_updateTabHoverSwitch(const PaneDragSource& source, const winrt::Windows::UI::Xaml::DragEventArgs& e)
    {
        // A different drag can't inherit the previous drag's preview state.
        if (_tabHoverSwitch.dragId != 0 && _tabHoverSwitch.dragId != source.dragId)
        {
            _clearTabHoverSwitchState(true, false);
        }

        _tabHoverSwitch.dragId = source.dragId;
        _tabHoverSwitch.sourceWindowId = source.windowId;

        const auto tab{ _tabStripTabUnderPoint(e) };
        if (!_canHoverSwitchToTab(tab, source))
        {
            // Between tabs, past the last tab, or over a tab we'd never switch
            // to. Stop counting down, but keep any tab we already previewed:
            // the pointer is probably on its way down into that tab's content.
            _disarmTabHoverSwitch();
            return;
        }

        if (_tabHoverSwitch.switchedTab && _tabHoverSwitch.switchedTab == tab)
        {
            // Already previewing this one. Re-selecting it would just flicker.
            _disarmTabHoverSwitch();
            return;
        }

        if (_tabHoverSwitch.pendingTab &&
            _tabHoverSwitch.pendingTab == tab &&
            _tabHoverSwitchTimer.IsEnabled())
        {
            // Same tab as last time: let the timer keep running. Restarting it
            // on every DragOver would mean we'd never reach 500ms.
            return;
        }

        _armTabHoverSwitch(source, tab);
    }

    void TerminalPage::_armTabHoverSwitch(const PaneDragSource& source, const winrt::TerminalApp::Tab& tab)
    {
        _tabHoverSwitch.dragId = source.dragId;
        _tabHoverSwitch.sourceWindowId = source.windowId;
        _tabHoverSwitch.pendingTab = tab;

        if (!_tabHoverSwitchTimer)
        {
            _tabHoverSwitchTimer.Interval(TabHoverSwitchDelay);
            _tabHoverSwitchTimer.Tick({ get_weak(), &TerminalPage::_onTabHoverSwitchTick });
        }

        _tabHoverSwitchTimer.Stop();
        _tabHoverSwitchTimer.Start();
    }

    // Method Description:
    // - Stop waiting to switch, without touching a tab we already previewed.
    void TerminalPage::_disarmTabHoverSwitch()
    {
        _tabHoverSwitchTimer.Stop();
        _tabHoverSwitch.pendingTab = nullptr;
    }

    // Method Description:
    // - The pointer sat still on the same tab for the whole delay. Show that
    //   tab's content, but don't take focus away from wherever it is now.
    // Arguments:
    // - sender, e: not used
    void TerminalPage::_onTabHoverSwitchTick(const winrt::Windows::Foundation::IInspectable& /*sender*/,
                                             const winrt::Windows::Foundation::IInspectable& /*e*/)
    {
        _tabHoverSwitchTimer.Stop();

        const auto tab{ _tabHoverSwitch.pendingTab };
        _tabHoverSwitch.pendingTab = nullptr;

        uint32_t index{};
        if (!tab || !_tabs.IndexOf(tab, index))
        {
            // The tab was closed while we were counting down.
            return;
        }

        if (_tabHoverSwitch.switchedTab && _tabHoverSwitch.switchedTab == tab)
        {
            return;
        }

        const auto current{ _GetFocusedTab() };
        if (current && current == tab)
        {
            // Already the visible tab: nothing to switch, nothing to restore.
            _tabHoverSwitch.switchedTab = tab;
            _refreshTabDragLeakGuard();
            return;
        }

        // Remember what the user was looking at before the *first* hover
        // switch. Hovering a second tab still restores the original one.
        if (!_tabHoverSwitch.restoreTab && current)
        {
            _tabHoverSwitch.restoreTab = current;
        }

        _tabHoverSwitch.switchedTab = tab;
        _selectTabForDrag(tab, false);
        _refreshTabDragLeakGuard();
    }

    // Method Description:
    // - Make `tab` the visible tab for the sake of a drag.
    // - With `focusContent` false this is a preview: the content is swapped in,
    //   but we don't hand focus to its terminal, the same way the command
    //   palette previews tabs while it's open.
    void TerminalPage::_selectTabForDrag(const winrt::TerminalApp::Tab& tab, const bool focusContent)
    {
        if (!tab || !_tabView)
        {
            return;
        }

        const auto item{ tab.TabViewItem() };
        if (!item)
        {
            return;
        }

        try
        {
            const winrt::Windows::Foundation::IInspectable target{ item };
            if (_tabView.SelectedItem() == target)
            {
                // Don't re-select: that's a visible flicker for no reason.
                if (focusContent)
                {
                    tab.Focus(winrt::Windows::UI::Xaml::FocusState::Programmatic);
                    _UpdateMRUTab(tab);
                }
                return;
            }

            // _OnTabSelectionChanged normally does the content swap for us, but
            // it's suppressed while tabs are being rearranged or removed - both
            // of which happen during a drag - so do it ourselves in that case.
            const auto selectionEventWillUpdate{ !_rearranging && !_removing };

            _previewingTabSelection = !focusContent;
            const auto resetPreviewing = wil::scope_exit([&]() noexcept { _previewingTabSelection = false; });

            _tabView.SelectedItem(item);
            if (!selectionEventWillUpdate)
            {
                _UpdatedSelectedTab(tab);
            }
        }
        CATCH_LOG();
    }

    // Method Description:
    // - (Re)start the leak guard. WinUI never tells a cross-window drop target
    //   that a drag was cancelled, and it doesn't raise DragOver for a pointer
    //   that isn't moving, so this is our only backstop for a drag that simply
    //   stops existing. It may only undo the preview - never commit anything.
    void TerminalPage::_refreshTabDragLeakGuard()
    {
        _tabDragLeakGuardTimer.Stop();

        // The source window gets TabDragCompleted reliably. Its fallback must
        // not expire while the pointer is still over content.
        if (_tabHoverSwitch.sourceWindowId == _WindowProperties.WindowId() &&
            _tabHoverSwitch.dragId == _stashed.dragId)
        {
            return;
        }

        if (!_tabDragLeakGuardTimer)
        {
            _tabDragLeakGuardTimer.Interval(TabDragLeakGuardTimeout);
            _tabDragLeakGuardTimer.Tick({ get_weak(), &TerminalPage::_onTabDragLeakGuardTick });
        }

        _tabDragLeakGuardTimer.Start();
    }

    // Method Description:
    // - The drag has been silent for long enough that we have to assume it's
    //   gone. A target window cannot know whether it truly ended, so restore
    //   the visible tab without moving focus or MRU state.
    // Arguments:
    // - sender, e: not used
    void TerminalPage::_onTabDragLeakGuardTick(const winrt::Windows::Foundation::IInspectable& /*sender*/,
                                               const winrt::Windows::Foundation::IInspectable& /*e*/)
    {
        _stopTabDragLeakGuard();
        _endPaneDrag(true, false);
    }

    void TerminalPage::_stopTabDragLeakGuard()
    {
        _tabDragLeakGuardTimer.Stop();
    }

    // Method Description:
    // - The drag moved off the tab headers and into the content area. Keep the
    //   previewed tab up and stop hunting for a new one.
    void TerminalPage::_markTabHoverDragEnteredContent()
    {
        if (_tabHoverSwitch.dragId == 0)
        {
            return;
        }

        _disarmTabHoverSwitch();
        _refreshTabDragLeakGuard();
    }

    // Method Description:
    // - A pane drop committed against the previewed tab, so the preview is now
    //   the real selection and must not be undone.
    void TerminalPage::_markTabHoverDropCommitted()
    {
        _tabHoverSwitch.committed = true;
        _disarmTabHoverSwitch();
        _stopTabDragLeakGuard();
    }

    // Method Description:
    // - Forget everything about the hovering drag, optionally putting the
    //   pre-hover tab back.
    // - Identity-based and idempotent: it's safe to call from the tab-strip
    //   drop, TabDragCompleted, the leak guard and teardown, in any order and
    //   any number of times, and it tolerates either tab having been closed.
    void TerminalPage::_clearTabHoverSwitchState(const bool restoreSelection, const bool focusRestoredTab)
    {
        _tabHoverSwitchTimer.Stop();
        _stopTabDragLeakGuard();

        const auto state{ _tabHoverSwitch };
        _tabHoverSwitch = {};

        if (!restoreSelection || state.committed || !state.switchedTab || !state.restoreTab)
        {
            return;
        }

        uint32_t index{};
        if (!_tabs.IndexOf(state.restoreTab, index))
        {
            // The tab we'd restore is gone. Leave the selection alone.
            return;
        }

        if (!_tabView)
        {
            return;
        }

        // Only undo our own preview. If anything else moved the selection in
        // the meantime, that's the user's intent and we leave it alone.
        const auto item{ state.switchedTab.TabViewItem() };
        if (!item || _tabView.SelectedItem() != winrt::Windows::Foundation::IInspectable{ item })
        {
            return;
        }

        _selectTabForDrag(state.restoreTab, focusRestoredTab);
    }

    // Method Description:
    // - The single exit from an in-flight pane drag: stop both timers, drop the
    //   preview, and decide what happens to the tab we previewed.
    // Arguments:
    // - restoreSelection: put the pre-hover tab back. Callers that have already
    //   changed the selection on purpose (a tab reorder, a committed drop, a
    //   transferred tab) pass false.
    // - focusRestoredTab: whether restoring should also move focus and MRU.
    //   Only the paths that own the focus - a drag that ended in this window -
    //   pass true.
    void TerminalPage::_endPaneDrag(const bool restoreSelection, const bool focusRestoredTab)
    {
        _clearTabHoverSwitchState(restoreSelection, focusRestoredTab);
        _clearPaneDropState();
    }
}
