// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

/*++
Module Name:
- PaneDropZone.h

Abstract:
- Pure geometry helpers for figuring out where a drag is hovering within a leaf
  pane, and which direction a pane dropped there should be split into.
- This is deliberately free of any XAML or Pane dependencies so that it can be
  unit tested without a XAML island.
--*/

#pragma once

#include <winrt/Windows.Foundation.h>
#include <winrt/Microsoft.Terminal.Settings.Model.h>

namespace TerminalApp
{
    // The fraction of a pane's width (or height) that each of the four edge drop
    // zones occupies. The remaining center half of the pane (in both axes) is a
    // dead zone, so that normal tab dragging and tear-out remain available.
    inline constexpr float PaneDropZoneFraction{ 0.25f };

    // Method Description:
    // - Determine which edge drop zone of a leaf pane the given point is in, and
    //   therefore which direction a pane dropped there should be split into.
    // - The outer quarter of each edge is that edge's drop zone. The inner
    //   boundary is exclusive, so a point exactly on it is part of the dead zone.
    // - At a corner, where the point is within two edge zones, the nearest edge
    //   wins. "Nearest" is measured as a fraction of the pane's own dimension, so
    //   the corner is split along its diagonal regardless of the pane's aspect
    //   ratio. Exact ties resolve to the horizontal (Left/Right) direction.
    // Arguments:
    // - paneBounds: the bounds of the leaf pane, in the same coordinate space as
    //   `point`.
    // - point: the position of the pointer.
    // Return Value:
    // - The direction to split in, or nullopt if the point is in the center dead
    //   zone, outside the pane, or the pane has no area.
    inline std::optional<winrt::Microsoft::Terminal::Settings::Model::SplitDirection> PaneDropZoneForPoint(const winrt::Windows::Foundation::Rect& paneBounds,
                                                                                                           const winrt::Windows::Foundation::Point& point) noexcept
    {
        using SplitDirection = winrt::Microsoft::Terminal::Settings::Model::SplitDirection;

        if (!(paneBounds.Width > 0.0f) || !(paneBounds.Height > 0.0f))
        {
            return std::nullopt;
        }

        const auto x = point.X - paneBounds.X;
        const auto y = point.Y - paneBounds.Y;
        if (!(x >= 0.0f && x <= paneBounds.Width && y >= 0.0f && y <= paneBounds.Height))
        {
            return std::nullopt;
        }

        // How far the point is from each edge, as a fraction of the pane.
        const auto fromLeft = x / paneBounds.Width;
        const auto fromRight = 1.0f - fromLeft;
        const auto fromTop = y / paneBounds.Height;
        const auto fromBottom = 1.0f - fromTop;

        const auto horizontal = fromLeft <= fromRight ?
                                    std::pair{ SplitDirection::Left, fromLeft } :
                                    std::pair{ SplitDirection::Right, fromRight };
        const auto vertical = fromTop <= fromBottom ?
                                  std::pair{ SplitDirection::Up, fromTop } :
                                  std::pair{ SplitDirection::Down, fromBottom };

        // If we're not in any edge zone, we're in the center dead zone.
        if (horizontal.second >= PaneDropZoneFraction && vertical.second >= PaneDropZoneFraction)
        {
            return std::nullopt;
        }

        return horizontal.second <= vertical.second ? horizontal.first : vertical.first;
    }
}
