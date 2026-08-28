// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#include "pch.h"

#include "../TerminalApp/TerminalPage.h"
#include "../TerminalApp/TerminalWindow.h"
#include "../TerminalApp/MinMaxCloseControl.h"
#include "../TerminalApp/TabRowControl.h"
#include "../TerminalApp/ShortcutActionDispatch.h"
#include "../TerminalApp/Tab.h"
#include "../TerminalApp/CommandPalette.h"
#include "../TerminalApp/ContentManager.h"
#include "CppWinrtTailored.h"

using namespace Microsoft::Console;
using namespace TerminalApp;
using namespace winrt::TerminalApp;
using namespace winrt::Microsoft::Terminal::Settings::Model;

using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace WEX::Common;

using namespace winrt::Windows::ApplicationModel::DataTransfer;
using namespace winrt::Windows::Foundation::Collections;
using namespace winrt::Windows::System;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using namespace winrt::Windows::UI::Core;
using namespace winrt::Windows::UI::Text;

namespace winrt
{
    namespace MUX = Microsoft::UI::Xaml;
    namespace WUX = Windows::UI::Xaml;
    using IInspectable = Windows::Foundation::IInspectable;
}

namespace TerminalAppLocalTests
{
    // TODO:microsoft/terminal#3838:
    // Unfortunately, these tests _WILL NOT_ work in our CI. We're waiting for
    // an updated TAEF that will let us install framework packages when the test
    // package is deployed. Until then, these tests won't deploy in CI.

    class TabTests
    {
        // For this set of tests, we need to activate some XAML content. For
        // release builds, the application runs as a centennial application,
        // which lets us run full trust, and means that we need to use XAML
        // Islands to host our UI. However, in these tests, we don't really need
        // to run full trust - we just need to get some UI elements created. So
        // we can just rely on the normal UWP activation to create us.
        //
        // IMPORTANTLY! When tests need to make XAML objects, or do XAML things,
        // make sure to use RunOnUIThread. This helper will dispatch a lambda to
        // be run on the UI thread.

        BEGIN_TEST_CLASS(TabTests)
            TEST_CLASS_PROPERTY(L"RunAs", L"UAP")
            TEST_CLASS_PROPERTY(L"UAP:AppXManifest", L"TestHostAppXManifest.xml")
        END_TEST_CLASS()

        // These four tests act as canary tests. If one of them fails, then they
        // can help you identify if something much lower in the stack has
        // failed.
        TEST_METHOD(EnsureTestsActivate);
        TEST_METHOD(TryCreateConnectionType);
        TEST_METHOD(TryCreateXamlObjects);

        TEST_METHOD(TryInitializePage);

        TEST_METHOD(CreateSimpleTerminalXamlType);
        TEST_METHOD(CreateTerminalMuxXamlType);

        TEST_METHOD(CreateTerminalPage);

        TEST_METHOD(TryDuplicateBadTab);
        TEST_METHOD(TryDuplicateBadPane);

        TEST_METHOD(TryZoomPane);
        TEST_METHOD(MoveFocusFromZoomedPane);
        TEST_METHOD(CloseZoomedPane);

        TEST_METHOD(SwapPanes);

        TEST_METHOD(PreCalculateCanSplitForPaneDrop);
        TEST_METHOD(AttachPaneTreeToExactTarget);
        TEST_METHOD(PaneDragMetadataOmitsSettingsTab);
        TEST_METHOD(PaneDropPreviewGeometry);
        TEST_METHOD(PendingPaneDropStateAndIdentity);
        TEST_METHOD(CommitLocalPaneMoveIntoExactTarget);
        TEST_METHOD(LocalPaneMoveValidationFailureLeavesSourceAlone);
        TEST_METHOD(AttachContentMergesRemoteTabIntoTarget);
        TEST_METHOD(RemoteLateFailureLeavesContentAsNormalTab);
        TEST_METHOD(SettingsTabRejectedAsPaneDropSourceAtCommit);
        TEST_METHOD(SettingsTabRejectedAsPaneDropDestinationAtCommit);
        TEST_METHOD(TabHoverSwitchRestoreSemantics);
        TEST_METHOD(TabDragLeakGuardArming);
        TEST_METHOD(DetachRootOfNestedTreeDoesNotThrow);

        TEST_METHOD(NextMRUTab);
        TEST_METHOD(VerifyCommandPaletteTabSwitcherOrder);

        TEST_METHOD(TestWindowRenameSuccessful);
        TEST_METHOD(TestWindowRenameFailure);

        TEST_METHOD(TestPreviewCommitScheme);
        TEST_METHOD(TestPreviewDismissScheme);
        TEST_METHOD(TestPreviewSchemeWhilePreviewing);

        TEST_METHOD(TestClampSwitchToTab);

        TEST_CLASS_SETUP(ClassSetup)
        {
            return true;
        }

        TEST_METHOD_CLEANUP(MethodCleanup)
        {
            return true;
        }

    private:
        void _initializeTerminalPage(winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage>& page,
                                     CascadiaSettings initialSettings);
        winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage> _commonSetup();
        static void _splitFocusedTab(winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage>& page,
                                     SplitDirection direction);
        static void _makeDropTarget(winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage>& page,
                                    uint32_t tabIndex,
                                    uint32_t paneId,
                                    SplitDirection direction,
                                    const winrt::Windows::Foundation::Size& sourceMinSize,
                                    winrt::TerminalApp::implementation::TerminalPage::PaneDropTarget& dropTarget,
                                    winrt::TerminalApp::implementation::TerminalPage::PaneDragSource& dragSource);
        static IVector<ActionAndArgs> _takeTabContentForTransfer(
            winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage>& page,
            const winrt::com_ptr<winrt::TerminalApp::implementation::Tab>& tab);
        winrt::com_ptr<winrt::TerminalApp::implementation::WindowProperties> _windowProperties;
        winrt::com_ptr<winrt::TerminalApp::implementation::ContentManager> _contentManager;
    };

    template<typename TFunction>
    void TestOnUIThread(const TFunction& function)
    {
        const auto result = RunOnUIThread(function);
        VERIFY_SUCCEEDED(result);
    }

    void TabTests::EnsureTestsActivate()
    {
        // This test was originally used to ensure that XAML Islands was
        // initialized correctly. Now, it's used to ensure that the tests
        // actually deployed and activated. This test _should_ always pass.
        VERIFY_IS_TRUE(true);
    }

    void TabTests::TryCreateConnectionType()
    {
        // Verify we can create a WinRT type we authored
        // Just creating it is enough to know that everything is working.
        winrt::Microsoft::Terminal::TerminalConnection::EchoConnection conn{};
        VERIFY_IS_NOT_NULL(conn);
    }

    void TabTests::TryCreateXamlObjects()
    {
        auto result = RunOnUIThread([]() {
            VERIFY_IS_TRUE(true, L"Congrats! We're running on the UI thread!");

            auto v = winrt::Windows::ApplicationModel::Core::CoreApplication::GetCurrentView();
            VERIFY_IS_NOT_NULL(v, L"Ensure we have a current view");
            // Verify we can create a some XAML objects
            // Just creating all of them is enough to know that everything is working.
            winrt::Windows::UI::Xaml::Controls::UserControl controlRoot;
            VERIFY_IS_NOT_NULL(controlRoot, L"Try making a UserControl");
            winrt::Windows::UI::Xaml::Controls::Grid root;
            VERIFY_IS_NOT_NULL(root, L"Try making a Grid");
            winrt::Windows::UI::Xaml::Controls::SwapChainPanel swapChainPanel;
            VERIFY_IS_NOT_NULL(swapChainPanel, L"Try making a SwapChainPanel");
            winrt::Windows::UI::Xaml::Controls::Primitives::ScrollBar scrollBar;
            VERIFY_IS_NOT_NULL(scrollBar, L"Try making a ScrollBar");
        });

        VERIFY_SUCCEEDED(result);
    }

    void TabTests::CreateSimpleTerminalXamlType()
    {
        winrt::com_ptr<winrt::TerminalApp::implementation::MinMaxCloseControl> mmcc{ nullptr };

        auto result = RunOnUIThread([&mmcc]() {
            mmcc = winrt::make_self<winrt::TerminalApp::implementation::MinMaxCloseControl>();
            VERIFY_IS_NOT_NULL(mmcc);
        });
        VERIFY_SUCCEEDED(result);
    }

    void TabTests::CreateTerminalMuxXamlType()
    {
        winrt::com_ptr<winrt::TerminalApp::implementation::TabRowControl> tabRowControl{ nullptr };

        auto result = RunOnUIThread([&tabRowControl]() {
            tabRowControl = winrt::make_self<winrt::TerminalApp::implementation::TabRowControl>();
            VERIFY_IS_NOT_NULL(tabRowControl);
        });
        VERIFY_SUCCEEDED(result);
    }

    void TabTests::CreateTerminalPage()
    {
        winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage> page{ nullptr };

        _windowProperties = winrt::make_self<winrt::TerminalApp::implementation::WindowProperties>();
        winrt::TerminalApp::WindowProperties props = *_windowProperties;

        _contentManager = winrt::make_self<winrt::TerminalApp::implementation::ContentManager>();
        winrt::TerminalApp::ContentManager contentManager = *_contentManager;

        auto result = RunOnUIThread([&page, props, contentManager]() {
            page = winrt::make_self<winrt::TerminalApp::implementation::TerminalPage>(props, contentManager);
            VERIFY_IS_NOT_NULL(page);
        });
        VERIFY_SUCCEEDED(result);
    }

    // Method Description:
    // - This is a helper to set up a TerminalPage for a unittest. This method
    //   does a couple things:
    //   * Create()'s a TerminalPage with the given settings. Constructing a
    //     TerminalPage so that we can get at its implementation is wacky, so
    //     this helper will do it correctly for you, even if this doesn't make a
    //     ton of sense on the surface. This is also why you need to pass both a
    //     projection and a com_ptr to this method.
    //   * It will use the provided settings object to initialize the TerminalPage
    //   * It will add the TerminalPage to the test Application, so that we can
    //     get actual layout events. Much of the Terminal assumes there's a
    //     non-zero ActualSize to the Terminal window, and adding the Page to
    //     the Application will make it behave as expected.
    //   * It will wait for the TerminalPage to finish initialization before
    //     returning control to the caller. It does this by creating an event and
    //     only setting the event when the TerminalPage raises its Initialized
    //     event, to signal that startup is complete. At this point, there will
    //     be one tab with the default profile in the page.
    //   * It will also ensure that the first tab is focused, since that happens
    //     asynchronously in the application typically.
    // Arguments:
    // - page: a TerminalPage implementation ptr that will receive the new TerminalPage instance
    // - initialSettings: a CascadiaSettings to initialize the TerminalPage with.
    // Return Value:
    // - <none>
    void TabTests::_initializeTerminalPage(winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage>& page,
                                           CascadiaSettings initialSettings)
    {
        // This is super wacky, but we can't just initialize the
        // com_ptr<impl::TerminalPage> in the lambda and assign it back out of
        // the lambda. We'll crash trying to get a weak_ref to the TerminalPage
        // during TerminalPage::Create() below.
        //
        // Instead, create the winrt object, then get a com_ptr to the
        // implementation _from_ the winrt object. This seems to work, even if
        // it's weird.
        winrt::TerminalApp::TerminalPage projectedPage{ nullptr };

        _windowProperties = winrt::make_self<winrt::TerminalApp::implementation::WindowProperties>();
        winrt::TerminalApp::WindowProperties props = *_windowProperties;
        _contentManager = winrt::make_self<winrt::TerminalApp::implementation::ContentManager>();
        winrt::TerminalApp::ContentManager contentManager = *_contentManager;
        Log::Comment(NoThrowString().Format(L"Construct the TerminalPage"));
        auto result = RunOnUIThread([&projectedPage, &page, initialSettings, props, contentManager]() {
            projectedPage = winrt::TerminalApp::TerminalPage(props, contentManager);
            page.copy_from(winrt::get_self<winrt::TerminalApp::implementation::TerminalPage>(projectedPage));
            page->SetSettings(initialSettings, false);
        });
        VERIFY_SUCCEEDED(result);

        VERIFY_IS_NOT_NULL(page);
        VERIFY_IS_NOT_NULL(page->_settings);

        ::details::Event waitForInitEvent;
        if (!waitForInitEvent.IsValid())
        {
            VERIFY_SUCCEEDED(HRESULT_FROM_WIN32(::GetLastError()));
        }
        page->Initialized([&waitForInitEvent](auto&&, auto&&) {
            waitForInitEvent.Set();
        });

        Log::Comment(L"Create() the TerminalPage");

        result = RunOnUIThread([&page]() {
            VERIFY_IS_NOT_NULL(page);
            VERIFY_IS_NOT_NULL(page->_settings);
            page->Create();
            Log::Comment(L"Create()'d the page successfully");

            // Build a NewTab action, to make sure we start with one. The real
            // Terminal will always get one from AppCommandlineArgs.
            NewTerminalArgs newTerminalArgs{};
            NewTabArgs args{ newTerminalArgs };
            ActionAndArgs newTabAction{ ShortcutAction::NewTab, args };
            // push the arg onto the front
            page->_startupActions.push_back(std::move(newTabAction));
            Log::Comment(L"Added a single newTab action");

            auto app = ::winrt::Windows::UI::Xaml::Application::Current();

            winrt::TerminalApp::TerminalPage pp = *page;
            winrt::Windows::UI::Xaml::Window::Current().Content(pp);
            winrt::Windows::UI::Xaml::Window::Current().Activate();
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(L"Wait for the page to finish initializing...");
        VERIFY_SUCCEEDED(waitForInitEvent.Wait());
        Log::Comment(L"...Done");

        result = RunOnUIThread([&page]() {
            // In the real app, this isn't a problem, but doesn't happen
            // reliably in the unit tests.
            Log::Comment(L"Ensure we set the first tab as the selected one.");
            auto tab = page->_tabs.GetAt(0);
            auto tabImpl = page->_GetTabImpl(tab);
            page->_tabView.SelectedItem(tabImpl->TabViewItem());
            page->_UpdatedSelectedTab(tab);
        });
        VERIFY_SUCCEEDED(result);
    }

    void TabTests::TryInitializePage()
    {
        // This is a very simple test to prove we can create settings and a
        // TerminalPage and not only create them successfully, but also create a
        // tab using those settings successfully.

        // - - - IMPORTANT - - -
        // GH#14623: "closeOnExit": "never" is important for all test profiles. Without
        // it, the spawned process exits immediately in the UAP test environment,
        // and the default "automatic" close-on-exit behavior removes the
        // tab/pane asynchronously, racing against test assertions.
        static constexpr std::wstring_view settingsJson0{ LR"(
        {
            "defaultProfile": "{6239a42c-1111-49a3-80bd-e8fdd045185c}",
            "profiles": [
                {
                    "name" : "profile0",
                    "guid": "{6239a42c-1111-49a3-80bd-e8fdd045185c}",
                    "historySize": 1,
                    "closeOnExit": "never"
                },
                {
                    "name" : "profile1",
                    "guid": "{6239a42c-2222-49a3-80bd-e8fdd045185c}",
                    "historySize": 2,
                    "closeOnExit": "never"
                }
            ]
        })" };

        CascadiaSettings settings0{ settingsJson0, {} };
        VERIFY_IS_NOT_NULL(settings0);

        // This is super wacky, but we can't just initialize the
        // com_ptr<impl::TerminalPage> in the lambda and assign it back out of
        // the lambda. We'll crash trying to get a weak_ref to the TerminalPage
        // during TerminalPage::Create() below.
        //
        // Instead, create the winrt object, then get a com_ptr to the
        // implementation _from_ the winrt object. This seems to work, even if
        // it's weird.
        winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage> page{ nullptr };
        _initializeTerminalPage(page, settings0);

        auto result = RunOnUIThread([&page]() {
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());
        });
        VERIFY_SUCCEEDED(result);
    }

    void TabTests::TryDuplicateBadTab()
    {
        // * Create a tab with a profile with GUID 1
        // * Reload the settings so that GUID 1 is no longer in the list of profiles
        // * Try calling _DuplicateFocusedTab on tab 1
        // * No new tab should be created (and more importantly, the app should not crash)
        //
        // Created to test GH#2455

        static constexpr std::wstring_view settingsJson0{ LR"(
        {
            "defaultProfile": "{6239a42c-1111-49a3-80bd-e8fdd045185c}",
            "profiles": [
                {
                    "name" : "profile0",
                    "guid": "{6239a42c-1111-49a3-80bd-e8fdd045185c}",
                    "historySize": 1,
                    "closeOnExit": "never"
                },
                {
                    "name" : "profile1",
                    "guid": "{6239a42c-2222-49a3-80bd-e8fdd045185c}",
                    "historySize": 2,
                    "closeOnExit": "never"
                }
            ]
        })" };

        static constexpr std::wstring_view settingsJson1{ LR"(
        {
            "defaultProfile": "{6239a42c-1111-49a3-80bd-e8fdd045185c}",
            "profiles": [
                {
                    "name" : "profile1",
                    "guid": "{6239a42c-2222-49a3-80bd-e8fdd045185c}",
                    "historySize": 2,
                    "closeOnExit": "never"
                }
            ]
        })" };

        CascadiaSettings settings0{ settingsJson0, {} };
        VERIFY_IS_NOT_NULL(settings0);

        CascadiaSettings settings1{ settingsJson1, {} };
        VERIFY_IS_NOT_NULL(settings1);

        const auto guid1 = Microsoft::Console::Utils::GuidFromString(L"{6239a42c-1111-49a3-80bd-e8fdd045185c}");
        const auto guid2 = Microsoft::Console::Utils::GuidFromString(L"{6239a42c-2222-49a3-80bd-e8fdd045185c}");
        const auto guid3 = Microsoft::Console::Utils::GuidFromString(L"{6239a42c-3333-49a3-80bd-e8fdd045185c}");

        // This is super wacky, but we can't just initialize the
        // com_ptr<impl::TerminalPage> in the lambda and assign it back out of
        // the lambda. We'll crash trying to get a weak_ref to the TerminalPage
        // during TerminalPage::Create() below.
        //
        // Instead, create the winrt object, then get a com_ptr to the
        // implementation _from_ the winrt object. This seems to work, even if
        // it's weird.
        winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage> page{ nullptr };
        _initializeTerminalPage(page, settings0);

        auto result = RunOnUIThread([&page]() {
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(L"Duplicate the first tab");
        result = RunOnUIThread([&page]() {
            page->_DuplicateFocusedTab();
            VERIFY_ARE_EQUAL(2u, page->_tabs.Size());
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(NoThrowString().Format(
            L"Change the settings of the TerminalPage so the first profile is "
            L"no longer in the list of profiles"));
        result = RunOnUIThread([&page, settings1]() {
            page->_settings = settings1;
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(L"Duplicate the tab, and don't crash");
        result = RunOnUIThread([&page]() {
            page->_DuplicateFocusedTab();
            VERIFY_ARE_EQUAL(3u, page->_tabs.Size(), L"We should successfully duplicate a tab hosting a deleted profile.");
        });
        VERIFY_SUCCEEDED(result);
    }

    void TabTests::TryDuplicateBadPane()
    {
        // * Create a tab with a profile with GUID 1
        // * Reload the settings so that GUID 1 is no longer in the list of profiles
        // * Try calling _SplitPane(Duplicate) on tab 1
        // * No new pane should be created (and more importantly, the app should not crash)
        //
        // Created to test GH#2455

        static constexpr std::wstring_view settingsJson0{ LR"(
        {
            "defaultProfile": "{6239a42c-1111-49a3-80bd-e8fdd045185c}",
            "profiles": [
                {
                    "name" : "profile0",
                    "guid": "{6239a42c-1111-49a3-80bd-e8fdd045185c}",
                    "historySize": 1,
                    "closeOnExit": "never"
                },
                {
                    "name" : "profile1",
                    "guid": "{6239a42c-2222-49a3-80bd-e8fdd045185c}",
                    "historySize": 2,
                    "closeOnExit": "never"
                }
            ]
        })" };

        static constexpr std::wstring_view settingsJson1{ LR"(
        {
            "defaultProfile": "{6239a42c-1111-49a3-80bd-e8fdd045185c}",
            "profiles": [
                {
                    "name" : "profile1",
                    "guid": "{6239a42c-2222-49a3-80bd-e8fdd045185c}",
                    "historySize": 2,
                    "closeOnExit": "never"
                }
            ]
        })" };

        CascadiaSettings settings0{ settingsJson0, {} };
        VERIFY_IS_NOT_NULL(settings0);

        CascadiaSettings settings1{ settingsJson1, {} };
        VERIFY_IS_NOT_NULL(settings1);

        const auto guid1 = Microsoft::Console::Utils::GuidFromString(L"{6239a42c-1111-49a3-80bd-e8fdd045185c}");
        const auto guid2 = Microsoft::Console::Utils::GuidFromString(L"{6239a42c-2222-49a3-80bd-e8fdd045185c}");
        const auto guid3 = Microsoft::Console::Utils::GuidFromString(L"{6239a42c-3333-49a3-80bd-e8fdd045185c}");

        // This is super wacky, but we can't just initialize the
        // com_ptr<impl::TerminalPage> in the lambda and assign it back out of
        // the lambda. We'll crash trying to get a weak_ref to the TerminalPage
        // during TerminalPage::Create() below.
        //
        // Instead, create the winrt object, then get a com_ptr to the
        // implementation _from_ the winrt object. This seems to work, even if
        // it's weird.
        winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage> page{ nullptr };
        _initializeTerminalPage(page, settings0);

        auto result = RunOnUIThread([&page]() {
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());
        });
        VERIFY_SUCCEEDED(result);

        result = RunOnUIThread([&page]() {
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(1, tab->GetLeafPaneCount());
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(NoThrowString().Format(L"Duplicate the first pane"));
        result = RunOnUIThread([&page]() {
            page->_SplitPane(nullptr, SplitDirection::Automatic, 0.5f, page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr));

            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(2, tab->GetLeafPaneCount());
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(NoThrowString().Format(
            L"Change the settings of the TerminalPage so the first profile is "
            L"no longer in the list of profiles"));
        result = RunOnUIThread([&page, settings1]() {
            page->_settings = settings1;
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(NoThrowString().Format(L"Duplicate the pane, and don't crash"));
        result = RunOnUIThread([&page]() {
            page->_SplitPane(nullptr, SplitDirection::Automatic, 0.5f, page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr));

            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(3,
                             tab->GetLeafPaneCount(),
                             L"We should successfully duplicate a pane hosting a deleted profile.");
        });
        VERIFY_SUCCEEDED(result);

        auto cleanup = wil::scope_exit([] {
            auto result = RunOnUIThread([]() {
                // There's something causing us to crash north of
                // TSFInputControl::NotifyEnter, or LayoutRequested. It's very
                // unclear what that issue is. Since these tests don't run in
                // CI, simply log a message so that the dev running these tests
                // knows it's expected.
                Log::Comment(L"This test often crashes on cleanup, even when it succeeds. If it succeeded, then crashes, that's okay.");
            });
            VERIFY_SUCCEEDED(result);
        });
    }

    // Method Description:
    // - This is a helper method for setting up a TerminalPage with some common
    //   settings, and creating the first tab.
    // Arguments:
    // - <none>
    // Return Value:
    // - The initialized TerminalPage, ready to use.
    winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage> TabTests::_commonSetup()
    {
        static constexpr std::wstring_view settingsJson0{ LR"(
        {
            "defaultProfile": "{6239a42c-1111-49a3-80bd-e8fdd045185c}",
            "showTabsInTitlebar": false,
            "profiles": [
                {
                    "name" : "profile0",
                    "guid": "{6239a42c-1111-49a3-80bd-e8fdd045185c}",
                    "tabTitle" : "Profile 0",
                    "historySize": 1,
                    "closeOnExit": "never"
                },
                {
                    "name" : "profile1",
                    "guid": "{6239a42c-2222-49a3-80bd-e8fdd045185c}",
                    "tabTitle" : "Profile 1",
                    "historySize": 2,
                    "closeOnExit": "never"
                },
                {
                    "name" : "profile2",
                    "guid": "{6239a42c-3333-49a3-80bd-e8fdd045185c}",
                    "tabTitle" : "Profile 2",
                    "historySize": 3,
                    "closeOnExit": "never"
                },
                {
                    "name" : "profile3",
                    "guid": "{6239a42c-4444-49a3-80bd-e8fdd045185c}",
                    "tabTitle" : "Profile 3",
                    "historySize": 4,
                    "closeOnExit": "never"
                }
            ],
            "schemes":
            [
                {
                    "name": "Campbell",
                    "foreground": "#CCCCCC",
                    "background": "#0C0C0C",
                    "cursorColor": "#FFFFFF",
                    "black": "#0C0C0C",
                    "red": "#C50F1F",
                    "green": "#13A10E",
                    "yellow": "#C19C00",
                    "blue": "#0037DA",
                    "purple": "#881798",
                    "cyan": "#3A96DD",
                    "white": "#CCCCCC",
                    "brightBlack": "#767676",
                    "brightRed": "#E74856",
                    "brightGreen": "#16C60C",
                    "brightYellow": "#F9F1A5",
                    "brightBlue": "#3B78FF",
                    "brightPurple": "#B4009E",
                    "brightCyan": "#61D6D6",
                    "brightWhite": "#F2F2F2"
                },
                {
                    "name": "Vintage",
                    "foreground": "#C0C0C0",
                    "background": "#000000",
                    "cursorColor": "#FFFFFF",
                    "black": "#000000",
                    "red": "#800000",
                    "green": "#008000",
                    "yellow": "#808000",
                    "blue": "#000080",
                    "purple": "#800080",
                    "cyan": "#008080",
                    "white": "#C0C0C0",
                    "brightBlack": "#808080",
                    "brightRed": "#FF0000",
                    "brightGreen": "#00FF00",
                    "brightYellow": "#FFFF00",
                    "brightBlue": "#0000FF",
                    "brightPurple": "#FF00FF",
                    "brightCyan": "#00FFFF",
                    "brightWhite": "#FFFFFF"
                },
                {
                    "name": "One Half Light",
                    "foreground": "#383A42",
                    "background": "#FAFAFA",
                    "cursorColor": "#4F525D",
                    "black": "#383A42",
                    "red": "#E45649",
                    "green": "#50A14F",
                    "yellow": "#C18301",
                    "blue": "#0184BC",
                    "purple": "#A626A4",
                    "cyan": "#0997B3",
                    "white": "#FAFAFA",
                    "brightBlack": "#4F525D",
                    "brightRed": "#DF6C75",
                    "brightGreen": "#98C379",
                    "brightYellow": "#E4C07A",
                    "brightBlue": "#61AFEF",
                    "brightPurple": "#C577DD",
                    "brightCyan": "#56B5C1",
                    "brightWhite": "#FFFFFF"
                }
            ]
        })" };

        CascadiaSettings settings0{ settingsJson0, {} };
        VERIFY_IS_NOT_NULL(settings0);

        const auto guid1 = Microsoft::Console::Utils::GuidFromString(L"{6239a42c-1111-49a3-80bd-e8fdd045185c}");
        const auto guid2 = Microsoft::Console::Utils::GuidFromString(L"{6239a42c-2222-49a3-80bd-e8fdd045185c}");

        // This is super wacky, but we can't just initialize the
        // com_ptr<impl::TerminalPage> in the lambda and assign it back out of
        // the lambda. We'll crash trying to get a weak_ref to the TerminalPage
        // during TerminalPage::Create() below.
        //
        // Instead, create the winrt object, then get a com_ptr to the
        // implementation _from_ the winrt object. This seems to work, even if
        // it's weird.
        winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage> page{ nullptr };
        _initializeTerminalPage(page, settings0);

        auto result = RunOnUIThread([&page]() {
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());
        });
        VERIFY_SUCCEEDED(result);

        return page;
    }

    void TabTests::TryZoomPane()
    {
        BEGIN_TEST_METHOD_PROPERTIES()
            TEST_METHOD_PROPERTY(L"IsolationLevel", L"Method")
        END_TEST_METHOD_PROPERTIES()

        auto page = _commonSetup();

        Log::Comment(L"Create a second pane");
        auto result = RunOnUIThread([&page]() {
            SplitPaneArgs args{ SplitType::Duplicate };
            ActionEventArgs eventArgs{ args };
            page->_HandleSplitPane(nullptr, eventArgs);
            auto firstTab = page->_GetTabImpl(page->_tabs.GetAt(0));

            VERIFY_ARE_EQUAL(2, firstTab->GetLeafPaneCount());
            VERIFY_IS_FALSE(firstTab->IsZoomed());
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(L"Zoom in on the pane");
        result = RunOnUIThread([&page]() {
            ActionEventArgs eventArgs{};
            page->_HandleTogglePaneZoom(nullptr, eventArgs);
            auto firstTab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(2, firstTab->GetLeafPaneCount());
            VERIFY_IS_TRUE(firstTab->IsZoomed());
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(L"Zoom out of the pane");
        result = RunOnUIThread([&page]() {
            ActionEventArgs eventArgs{};
            page->_HandleTogglePaneZoom(nullptr, eventArgs);
            auto firstTab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(2, firstTab->GetLeafPaneCount());
            VERIFY_IS_FALSE(firstTab->IsZoomed());
        });
        VERIFY_SUCCEEDED(result);
    }

    void TabTests::MoveFocusFromZoomedPane()
    {
        auto page = _commonSetup();

        Log::Comment(L"Create a second pane");
        auto result = RunOnUIThread([&page]() {
            // Set up action
            SplitPaneArgs args{ SplitType::Duplicate };
            ActionEventArgs eventArgs{ args };
            page->_HandleSplitPane(nullptr, eventArgs);
            auto firstTab = page->_GetTabImpl(page->_tabs.GetAt(0));

            VERIFY_ARE_EQUAL(2, firstTab->GetLeafPaneCount());
            VERIFY_IS_FALSE(firstTab->IsZoomed());
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(L"Zoom in on the pane");
        result = RunOnUIThread([&page]() {
            // Set up action
            ActionEventArgs eventArgs{};

            page->_HandleTogglePaneZoom(nullptr, eventArgs);

            auto firstTab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(2, firstTab->GetLeafPaneCount());
            VERIFY_IS_TRUE(firstTab->IsZoomed());
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(L"Move focus. We should still be zoomed.");
        result = RunOnUIThread([&page]() {
            // Set up action
            MoveFocusArgs args{ FocusDirection::Left };
            ActionEventArgs eventArgs{ args };

            page->_HandleMoveFocus(nullptr, eventArgs);

            auto firstTab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(2, firstTab->GetLeafPaneCount());
            VERIFY_IS_TRUE(firstTab->IsZoomed());
        });
        VERIFY_SUCCEEDED(result);
    }

    void TabTests::CloseZoomedPane()
    {
        auto page = _commonSetup();

        Log::Comment(L"Create a second pane");
        auto result = RunOnUIThread([&page]() {
            // Set up action
            SplitPaneArgs args{ SplitType::Duplicate };
            ActionEventArgs eventArgs{ args };
            page->_HandleSplitPane(nullptr, eventArgs);
            auto firstTab = page->_GetTabImpl(page->_tabs.GetAt(0));

            VERIFY_ARE_EQUAL(2, firstTab->GetLeafPaneCount());
            VERIFY_IS_FALSE(firstTab->IsZoomed());
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(L"Zoom in on the pane");
        result = RunOnUIThread([&page]() {
            // Set up action
            ActionEventArgs eventArgs{};

            page->_HandleTogglePaneZoom(nullptr, eventArgs);

            auto firstTab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(2, firstTab->GetLeafPaneCount());
            VERIFY_IS_TRUE(firstTab->IsZoomed());
        });
        VERIFY_SUCCEEDED(result);

        Log::Comment(L"Close Pane. This should cause us to un-zoom, and remove the second pane from the tree");
        result = RunOnUIThread([&page]() {
            // Set up action
            ActionEventArgs eventArgs{};

            page->_HandleClosePane(nullptr, eventArgs);

            auto firstTab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_IS_FALSE(firstTab->IsZoomed());
        });
        VERIFY_SUCCEEDED(result);

        // Introduce a slight delay to let the events finish propagating
        Sleep(250);

        Log::Comment(L"Check to ensure there's only one pane left.");

        result = RunOnUIThread([&page]() {
            auto firstTab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(1, firstTab->GetLeafPaneCount());
            VERIFY_IS_FALSE(firstTab->IsZoomed());
        });
        VERIFY_SUCCEEDED(result);
    }

    void TabTests::SwapPanes()
    {
        auto page = _commonSetup();

        Log::Comment(L"Setup 4 panes.");
        // Create the following layout
        // -------------------
        // |   1    |   2    |
        // |        |        |
        // -------------------
        // |   3    |   4    |
        // |        |        |
        // -------------------
        uint32_t firstId = 0, secondId = 0, thirdId = 0, fourthId = 0;
        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            firstId = tab->_activePane->Id().value();
            // We start with 1 tab, split vertically to get
            // -------------------
            // |   1    |   2    |
            // |        |        |
            // -------------------
            page->_SplitPane(nullptr, SplitDirection::Right, 0.5f, page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr));
            secondId = tab->_activePane->Id().value();
        });
        Sleep(250);
        TestOnUIThread([&]() {
            // After this the `2` pane is focused, go back to `1` being focused
            page->_MoveFocus(FocusDirection::Left);
        });
        Sleep(250);
        TestOnUIThread([&]() {
            // Split again to make the 3rd tab
            // -------------------
            // |   1    |        |
            // |        |        |
            // ---------|   2    |
            // |   3    |        |
            // |        |        |
            // -------------------
            page->_SplitPane(nullptr, SplitDirection::Down, 0.5f, page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr));
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            // Split again to make the 3rd tab
            thirdId = tab->_activePane->Id().value();
        });
        Sleep(250);
        TestOnUIThread([&]() {
            // After this the `3` pane is focused, go back to `2` being focused
            page->_MoveFocus(FocusDirection::Right);
        });
        Sleep(250);
        TestOnUIThread([&]() {
            // Split to create the final pane
            // -------------------
            // |   1    |   2    |
            // |        |        |
            // -------------------
            // |   3    |   4    |
            // |        |        |
            // -------------------
            page->_SplitPane(nullptr, SplitDirection::Down, 0.5f, page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr));
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            fourthId = tab->_activePane->Id().value();
        });

        Sleep(250);
        TestOnUIThread([&]() {
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(4, tab->GetLeafPaneCount());
            // just to be complete, make sure we actually have 4 different ids
            VERIFY_ARE_NOT_EQUAL(firstId, fourthId);
            VERIFY_ARE_NOT_EQUAL(secondId, fourthId);
            VERIFY_ARE_NOT_EQUAL(thirdId, fourthId);
            VERIFY_ARE_NOT_EQUAL(firstId, thirdId);
            VERIFY_ARE_NOT_EQUAL(secondId, thirdId);
            VERIFY_ARE_NOT_EQUAL(firstId, secondId);
        });

        // Gratuitous use of sleep to make sure that the UI has updated properly
        // after each operation.
        Sleep(250);
        // Now try to move the pane through the tree
        Log::Comment(L"Move pane to the left. This should swap panes 3 and 4");
        // -------------------
        // |   1    |   2    |
        // |        |        |
        // -------------------
        // |   4    |   3    |
        // |        |        |
        // -------------------
        TestOnUIThread([&]() {
            // Set up action
            SwapPaneArgs args{ FocusDirection::Left };
            ActionEventArgs eventArgs{ args };

            page->_HandleSwapPane(nullptr, eventArgs);
        });

        Sleep(250);

        TestOnUIThread([&]() {
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(4, tab->GetLeafPaneCount());
            // Our currently focused pane should be `4`
            VERIFY_ARE_EQUAL(fourthId, tab->_activePane->Id().value());

            // Inspect the tree to make sure we swapped
            VERIFY_ARE_EQUAL(fourthId, tab->_rootPane->_firstChild->_secondChild->Id().value());
            VERIFY_ARE_EQUAL(thirdId, tab->_rootPane->_secondChild->_secondChild->Id().value());
        });

        Sleep(250);

        Log::Comment(L"Move pane to up. This should swap panes 1 and 4");
        // -------------------
        // |   4    |   2    |
        // |        |        |
        // -------------------
        // |   1    |   3    |
        // |        |        |
        // -------------------
        TestOnUIThread([&]() {
            // Set up action
            SwapPaneArgs args{ FocusDirection::Up };
            ActionEventArgs eventArgs{ args };

            page->_HandleSwapPane(nullptr, eventArgs);
        });

        Sleep(250);

        TestOnUIThread([&]() {
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(4, tab->GetLeafPaneCount());
            // Our currently focused pane should be `4`
            VERIFY_ARE_EQUAL(fourthId, tab->_activePane->Id().value());

            // Inspect the tree to make sure we swapped
            VERIFY_ARE_EQUAL(fourthId, tab->_rootPane->_firstChild->_firstChild->Id().value());
            VERIFY_ARE_EQUAL(firstId, tab->_rootPane->_firstChild->_secondChild->Id().value());
        });

        Sleep(250);

        Log::Comment(L"Move pane to the right. This should swap panes 2 and 4");
        // -------------------
        // |   2    |   4    |
        // |        |        |
        // -------------------
        // |   1    |   3    |
        // |        |        |
        // -------------------
        TestOnUIThread([&]() {
            // Set up action
            SwapPaneArgs args{ FocusDirection::Right };
            ActionEventArgs eventArgs{ args };

            page->_HandleSwapPane(nullptr, eventArgs);
        });

        Sleep(250);

        TestOnUIThread([&]() {
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(4, tab->GetLeafPaneCount());
            // Our currently focused pane should be `4`
            VERIFY_ARE_EQUAL(fourthId, tab->_activePane->Id().value());

            // Inspect the tree to make sure we swapped
            VERIFY_ARE_EQUAL(fourthId, tab->_rootPane->_secondChild->_firstChild->Id().value());
            VERIFY_ARE_EQUAL(secondId, tab->_rootPane->_firstChild->_firstChild->Id().value());
        });

        Sleep(250);

        Log::Comment(L"Move pane down. This should swap panes 3 and 4");
        // -------------------
        // |   2    |   3    |
        // |        |        |
        // -------------------
        // |   1    |   4    |
        // |        |        |
        // -------------------
        TestOnUIThread([&]() {
            // Set up action
            SwapPaneArgs args{ FocusDirection::Down };
            ActionEventArgs eventArgs{ args };

            page->_HandleSwapPane(nullptr, eventArgs);
        });

        Sleep(250);

        TestOnUIThread([&]() {
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(4, tab->GetLeafPaneCount());
            // Our currently focused pane should be `4`
            VERIFY_ARE_EQUAL(fourthId, tab->_activePane->Id().value());

            // Inspect the tree to make sure we swapped
            VERIFY_ARE_EQUAL(fourthId, tab->_rootPane->_secondChild->_secondChild->Id().value());
            VERIFY_ARE_EQUAL(thirdId, tab->_rootPane->_secondChild->_firstChild->Id().value());
        });
    }

    void TabTests::NextMRUTab()
    {
        // This is a test for GH#8025 - we want to make sure that MRU tab
        // ordering works correctly and that in-order/disabled switching works.
        //
        // Note: We test MRU ordering directly rather than going through the
        // command palette tab switcher, because the palette's anchor key
        // handling auto-dismisses when no modifier keys are held (which we
        // can't simulate in the test environment).

        auto page = _commonSetup();

        Log::Comment(L"Create Tab[1]");
        TestOnUIThread([&page]() {
            NewTerminalArgs newTerminalArgs{ 1 };
            page->_OpenNewTab(newTerminalArgs);
        });
        VERIFY_ARE_EQUAL(2u, page->_tabs.Size());

        Log::Comment(L"Create Tab[2]");
        TestOnUIThread([&page]() {
            NewTerminalArgs newTerminalArgs{ 2 };
            page->_OpenNewTab(newTerminalArgs);
        });
        VERIFY_ARE_EQUAL(3u, page->_tabs.Size());

        Log::Comment(L"Create Tab[3]");
        TestOnUIThread([&page]() {
            NewTerminalArgs newTerminalArgs{ 3 };
            page->_OpenNewTab(newTerminalArgs);
        });
        VERIFY_ARE_EQUAL(4u, page->_tabs.Size());

        TestOnUIThread([&page]() {
            auto focusedIndex = page->_GetFocusedTabIndex().value_or(-1);
            VERIFY_ARE_EQUAL(3u, focusedIndex, L"Verify Tab[3] is focused");
        });

        Log::Comment(L"Select Tab[1]");
        TestOnUIThread([&page]() {
            page->_SelectTab(1);
        });

        TestOnUIThread([&page]() {
            auto focusedIndex = page->_GetFocusedTabIndex().value_or(-1);
            VERIFY_ARE_EQUAL(1u, focusedIndex, L"Verify Tab[1] is focused");
        });

        // MRU order should now be: Tab[1], Tab[3], Tab[2], Tab[0]
        // Verify the MRU list directly.
        Log::Comment(L"Verify MRU order: MRU[0]=Tab[1], MRU[1]=Tab[3]");
        TestOnUIThread([&page]() {
            VERIFY_ARE_EQUAL(4u, page->_mruTabs.Size());
            uint32_t mruIdx;
            page->_tabs.IndexOf(page->_mruTabs.GetAt(0), mruIdx);
            VERIFY_ARE_EQUAL(1u, mruIdx, L"MRU[0] should be Tab[1] (most recent)");
            page->_tabs.IndexOf(page->_mruTabs.GetAt(1), mruIdx);
            VERIFY_ARE_EQUAL(3u, mruIdx, L"MRU[1] should be Tab[3] (last tab added)");
        });

        Log::Comment(L"Select MRU[1]=Tab[3] directly");
        TestOnUIThread([&page]() {
            // The next MRU tab after Tab[1] is Tab[3]
            uint32_t nextMruIdx;
            page->_tabs.IndexOf(page->_mruTabs.GetAt(1), nextMruIdx);
            page->_SelectTab(nextMruIdx);
        });

        TestOnUIThread([&page]() {
            auto focusedIndex = page->_GetFocusedTabIndex().value_or(-1);
            VERIFY_ARE_EQUAL(3u, focusedIndex, L"Verify Tab[3] is focused");
        });

        Log::Comment(L"Select MRU[1]=Tab[1] directly");
        TestOnUIThread([&page]() {
            uint32_t nextMruIdx;
            page->_tabs.IndexOf(page->_mruTabs.GetAt(1), nextMruIdx);
            page->_SelectTab(nextMruIdx);
        });

        TestOnUIThread([&page]() {
            auto focusedIndex = page->_GetFocusedTabIndex().value_or(-1);
            VERIFY_ARE_EQUAL(1u, focusedIndex, L"Verify Tab[1] is focused");
        });

        // The Disabled tab switcher mode uses direct index-based switching
        // without the command palette, so it works in the test environment.
        Log::Comment(L"Change the tab switch order to not use the tab switcher (which is in-order always)");
        page->_settings.WindowSettingsDefaults().TabSwitcherMode(TabSwitcherMode::Disabled);

        Log::Comment(L"Switch to the next in-order tab: Tab[2]");
        TestOnUIThread([&page]() {
            page->_SelectNextTab(true, nullptr);
        });
        TestOnUIThread([&page]() {
            auto focusedIndex = page->_GetFocusedTabIndex().value_or(-1);
            VERIFY_ARE_EQUAL(2u, focusedIndex, L"Verify Tab[2] is focused");
        });

        Log::Comment(L"Switch to the next in-order tab: Tab[3]");
        TestOnUIThread([&page]() {
            page->_SelectNextTab(true, nullptr);
        });
        TestOnUIThread([&page]() {
            auto focusedIndex = page->_GetFocusedTabIndex().value_or(-1);
            VERIFY_ARE_EQUAL(3u, focusedIndex, L"Verify Tab[3] is focused");
        });
    }

    void TabTests::VerifyCommandPaletteTabSwitcherOrder()
    {
        // This is a test for GH#8188 - we want to make sure that the MRU
        // ordering is correctly maintained as tabs are selected.
        //
        // Note: We verify MRU ordering directly rather than going through
        // the command palette tab switcher, because the palette's anchor key
        // handling auto-dismisses when no modifier keys are held (which we
        // can't simulate in the test environment).

        auto page = _commonSetup();

        Log::Comment(L"Create 3 additional tabs");
        RunOnUIThread([&page]() {
            NewTerminalArgs newTerminalArgs{ 1 };
            page->_OpenNewTab(newTerminalArgs);
            page->_OpenNewTab(newTerminalArgs);
            page->_OpenNewTab(newTerminalArgs);
        });
        VERIFY_ARE_EQUAL(4u, page->_mruTabs.Size());

        Log::Comment(L"give alphabetical names to all tabs");
        TestOnUIThread([&page]() {
            page->_GetTabImpl(page->_tabs.GetAt(0))->Title(L"a");
        });
        TestOnUIThread([&page]() {
            page->_GetTabImpl(page->_tabs.GetAt(1))->Title(L"b");
        });
        TestOnUIThread([&page]() {
            page->_GetTabImpl(page->_tabs.GetAt(2))->Title(L"c");
        });
        TestOnUIThread([&page]() {
            page->_GetTabImpl(page->_tabs.GetAt(3))->Title(L"d");
        });

        TestOnUIThread([&page]() {
            Log::Comment(L"Sanity check the titles of our tabs are what we set them to.");

            VERIFY_ARE_EQUAL(L"a", page->_tabs.GetAt(0).Title());
            VERIFY_ARE_EQUAL(L"b", page->_tabs.GetAt(1).Title());
            VERIFY_ARE_EQUAL(L"c", page->_tabs.GetAt(2).Title());
            VERIFY_ARE_EQUAL(L"d", page->_tabs.GetAt(3).Title());

            // MRU order after creating Tab[0]-Tab[3]: MRU[0]=Tab[3], MRU[3]=Tab[0]
            VERIFY_ARE_EQUAL(L"d", page->_mruTabs.GetAt(0).Title());
            VERIFY_ARE_EQUAL(L"c", page->_mruTabs.GetAt(1).Title());
            VERIFY_ARE_EQUAL(L"b", page->_mruTabs.GetAt(2).Title());
            VERIFY_ARE_EQUAL(L"a", page->_mruTabs.GetAt(3).Title());
        });

        Log::Comment(L"Select Tab[0] through Tab[3] to establish MRU order");
        RunOnUIThread([&page]() {
            page->_UpdatedSelectedTab(page->_tabs.GetAt(0));
            page->_UpdatedSelectedTab(page->_tabs.GetAt(1));
            page->_UpdatedSelectedTab(page->_tabs.GetAt(2));
            page->_UpdatedSelectedTab(page->_tabs.GetAt(3));
        });

        Log::Comment(L"Verify MRU order: MRU[0]='d', MRU[1]='c', MRU[2]='b', MRU[3]='a'");
        VERIFY_ARE_EQUAL(4u, page->_mruTabs.Size());
        VERIFY_ARE_EQUAL(L"d", page->_mruTabs.GetAt(0).Title());
        VERIFY_ARE_EQUAL(L"c", page->_mruTabs.GetAt(1).Title());
        VERIFY_ARE_EQUAL(L"b", page->_mruTabs.GetAt(2).Title());
        VERIFY_ARE_EQUAL(L"a", page->_mruTabs.GetAt(3).Title());

        Log::Comment(L"Select Tab[2]='c' (MRU[1] after 'd')");
        TestOnUIThread([&page]() {
            page->_SelectTab(2);
        });

        Log::Comment(L"Verify MRU order updated: MRU[0]='c', MRU[1]='d', MRU[2]='b', MRU[3]='a'");
        TestOnUIThread([&page]() {
            VERIFY_ARE_EQUAL(L"c", page->_mruTabs.GetAt(0).Title());
            VERIFY_ARE_EQUAL(L"d", page->_mruTabs.GetAt(1).Title());
            VERIFY_ARE_EQUAL(L"b", page->_mruTabs.GetAt(2).Title());
            VERIFY_ARE_EQUAL(L"a", page->_mruTabs.GetAt(3).Title());
        });
    }

    void TabTests::TestWindowRenameSuccessful()
    {
        BEGIN_TEST_METHOD_PROPERTIES()
            TEST_METHOD_PROPERTY(L"IsolationLevel", L"Method")
        END_TEST_METHOD_PROPERTIES()

        auto page = _commonSetup();
        page->RenameWindowRequested([&page, this](auto&&, const winrt::TerminalApp::RenameWindowRequestedArgs args) {
            // In the real terminal, this would bounce up to the monarch and
            // come back down. Instead, immediately call back and set the name.
            //
            // This replicates how TerminalWindow works
            _windowProperties->WindowName(args.ProposedName());
        });

        auto windowNameChanged = false;
        _windowProperties->PropertyChanged([&page, &windowNameChanged](auto&&, const winrt::WUX::Data::PropertyChangedEventArgs& args) mutable {
            if (args.PropertyName() == L"WindowNameForDisplay")
            {
                windowNameChanged = true;
            }
        });

        TestOnUIThread([&page]() {
            page->_RequestWindowRename(winrt::hstring{ L"Foo" });
        });
        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(L"Foo", page->WindowProperties().WindowName());
            VERIFY_IS_TRUE(windowNameChanged,
                           L"The window name should have changed, and we should have raised a notification that WindowNameForDisplay changed");
        });
    }
    void TabTests::TestWindowRenameFailure()
    {
        BEGIN_TEST_METHOD_PROPERTIES()
            TEST_METHOD_PROPERTY(L"IsolationLevel", L"Method")
        END_TEST_METHOD_PROPERTIES()

        auto page = _commonSetup();
        auto windowNameChanged = false;

        page->PropertyChanged([&page, &windowNameChanged](auto&&, const winrt::WUX::Data::PropertyChangedEventArgs& args) mutable {
            if (args.PropertyName() == L"WindowNameForDisplay")
            {
                windowNameChanged = true;
            }
        });

        TestOnUIThread([&page]() {
            page->_RequestWindowRename(winrt::hstring{ L"Foo" });
        });
        TestOnUIThread([&]() {
            VERIFY_IS_FALSE(windowNameChanged,
                            L"The window name should not have changed, we should have rejected the change.");
        });
    }

    static til::color _getControlBackgroundColor(winrt::TerminalApp::implementation::ContentManager* contentManager,
                                                 const winrt::Microsoft::Terminal::Control::TermControl& c)
    {
        auto interactivity{ contentManager->TryLookupCore(c.ContentId()) };
        VERIFY_IS_NOT_NULL(interactivity);
        const auto core{ interactivity.Core() };
        return til::color{ core.BackgroundColor() };
    }

    void TabTests::TestPreviewCommitScheme()
    {
        Log::Comment(L"Preview a color scheme. Make sure it's applied, then committed accordingly");

        auto page = _commonSetup();
        VERIFY_IS_NOT_NULL(page);

        TestOnUIThread([&page, this]() {
            const auto& activeControl{ page->_GetActiveControl() };
            VERIFY_IS_NOT_NULL(activeControl);

            const auto backgroundColor{ _getControlBackgroundColor(_contentManager.get(), activeControl) };
            VERIFY_ARE_EQUAL(til::color{ 0xff0c0c0c }, backgroundColor);
        });

        TestOnUIThread([&page]() {
            Log::Comment(L"Emulate previewing the SetColorScheme action");
            SetColorSchemeArgs args{ L"Vintage" };
            ActionAndArgs actionAndArgs{ ShortcutAction::SetColorScheme, args };
            page->_PreviewAction(actionAndArgs);
        });

        TestOnUIThread([&page, this]() {
            const auto& activeControl{ page->_GetActiveControl() };
            VERIFY_IS_NOT_NULL(activeControl);

            Log::Comment(L"Color should be changed to the preview");
            const auto backgroundColor{ _getControlBackgroundColor(_contentManager.get(), activeControl) };
            VERIFY_ARE_EQUAL(til::color{ 0xff000000 }, backgroundColor);

            // And we should have stored a function to revert the change.
            VERIFY_ARE_EQUAL(1u, page->_restorePreviewFuncs.size());
        });

        TestOnUIThread([&page]() {
            Log::Comment(L"Emulate committing the SetColorScheme action");

            SetColorSchemeArgs args{ L"Vintage" };
            page->_EndPreview();
            page->_HandleSetColorScheme(nullptr, ActionEventArgs{ args });
        });

        TestOnUIThread([&page, this]() {
            const auto& activeControl{ page->_GetActiveControl() };
            VERIFY_IS_NOT_NULL(activeControl);

            Log::Comment(L"Color should be changed");
            const auto backgroundColor{ _getControlBackgroundColor(_contentManager.get(), activeControl) };
            VERIFY_ARE_EQUAL(til::color{ 0xff000000 }, backgroundColor);

            // After preview there should be no more restore functions to execute.
            VERIFY_ARE_EQUAL(0u, page->_restorePreviewFuncs.size());
        });

        Log::Comment(L"Sleep to let events propagate");
        // If you don't do this, we will _sometimes_ crash as we're tearing down
        // the control from this test as we start the next one. We crash
        // somewhere in the CursorPositionChanged handler. It's annoying, but
        // this works.
        Sleep(250);
    }

    void TabTests::TestPreviewDismissScheme()
    {
        Log::Comment(L"Preview a color scheme. Make sure it's applied, then dismissed accordingly");

        auto page = _commonSetup();
        VERIFY_IS_NOT_NULL(page);

        TestOnUIThread([&page, this]() {
            const auto& activeControl{ page->_GetActiveControl() };
            VERIFY_IS_NOT_NULL(activeControl);

            const auto backgroundColor{ _getControlBackgroundColor(_contentManager.get(), activeControl) };
            VERIFY_ARE_EQUAL(til::color{ 0xff0c0c0c }, backgroundColor);
        });

        TestOnUIThread([&page]() {
            Log::Comment(L"Emulate previewing the SetColorScheme action");
            SetColorSchemeArgs args{ L"Vintage" };
            ActionAndArgs actionAndArgs{ ShortcutAction::SetColorScheme, args };
            page->_PreviewAction(actionAndArgs);
        });

        TestOnUIThread([&page, this]() {
            const auto& activeControl{ page->_GetActiveControl() };
            VERIFY_IS_NOT_NULL(activeControl);

            Log::Comment(L"Color should be changed to the preview");
            const auto backgroundColor{ _getControlBackgroundColor(_contentManager.get(), activeControl) };
            VERIFY_ARE_EQUAL(til::color{ 0xff000000 }, backgroundColor);
        });

        TestOnUIThread([&page]() {
            Log::Comment(L"Emulate dismissing the SetColorScheme action");
            page->_EndPreview();
        });

        TestOnUIThread([&page, this]() {
            const auto& activeControl{ page->_GetActiveControl() };
            VERIFY_IS_NOT_NULL(activeControl);

            Log::Comment(L"Color should be the same as it originally was");
            const auto backgroundColor{ _getControlBackgroundColor(_contentManager.get(), activeControl) };
            VERIFY_ARE_EQUAL(til::color{ 0xff0c0c0c }, backgroundColor);
        });
        Log::Comment(L"Sleep to let events propagate");
        Sleep(250);
    }

    void TabTests::TestPreviewSchemeWhilePreviewing()
    {
        Log::Comment(L"Preview a color scheme, then preview another scheme. ");

        Log::Comment(L"Preview a color scheme. Make sure it's applied, then committed accordingly");

        auto page = _commonSetup();
        VERIFY_IS_NOT_NULL(page);

        TestOnUIThread([&page, this]() {
            const auto& activeControl{ page->_GetActiveControl() };
            VERIFY_IS_NOT_NULL(activeControl);

            const auto backgroundColor{ _getControlBackgroundColor(_contentManager.get(), activeControl) };
            VERIFY_ARE_EQUAL(til::color{ 0xff0c0c0c }, backgroundColor);
        });

        TestOnUIThread([&page]() {
            Log::Comment(L"Emulate previewing the SetColorScheme action");
            SetColorSchemeArgs args{ L"Vintage" };
            page->_PreviewColorScheme(args);
        });

        TestOnUIThread([&page, this]() {
            const auto& activeControl{ page->_GetActiveControl() };
            VERIFY_IS_NOT_NULL(activeControl);

            Log::Comment(L"Color should be changed to the preview");
            const auto backgroundColor{ _getControlBackgroundColor(_contentManager.get(), activeControl) };
            VERIFY_ARE_EQUAL(til::color{ 0xff000000 }, backgroundColor);
        });

        TestOnUIThread([&page]() {
            Log::Comment(L"Now, preview another scheme");
            SetColorSchemeArgs args{ L"One Half Light" };
            page->_PreviewColorScheme(args);
        });

        TestOnUIThread([&page, this]() {
            const auto& activeControl{ page->_GetActiveControl() };
            VERIFY_IS_NOT_NULL(activeControl);

            Log::Comment(L"Color should be changed to the preview");
            const auto backgroundColor{ _getControlBackgroundColor(_contentManager.get(), activeControl) };
            VERIFY_ARE_EQUAL(til::color{ 0xffFAFAFA }, backgroundColor);
        });

        TestOnUIThread([&page]() {
            Log::Comment(L"Emulate committing the SetColorScheme action");

            SetColorSchemeArgs args{ L"One Half Light" };
            page->_EndPreview();
            page->_HandleSetColorScheme(nullptr, ActionEventArgs{ args });
        });

        TestOnUIThread([&page, this]() {
            const auto& activeControl{ page->_GetActiveControl() };
            VERIFY_IS_NOT_NULL(activeControl);

            Log::Comment(L"Color should be changed");
            const auto backgroundColor{ _getControlBackgroundColor(_contentManager.get(), activeControl) };
            VERIFY_ARE_EQUAL(til::color{ 0xffFAFAFA }, backgroundColor);
        });
        Log::Comment(L"Sleep to let events propagate");
        Sleep(250);
    }

    void TabTests::TestClampSwitchToTab()
    {
        Log::Comment(L"Test that switching to a tab index higher than the number of tabs just clamps to the last tab.");

        auto page = _commonSetup();
        VERIFY_IS_NOT_NULL(page);

        Log::Comment(L"Create a second tab");
        TestOnUIThread([&page]() {
            NewTerminalArgs newTerminalArgs{ 1 };
            page->_OpenNewTab(newTerminalArgs);
        });
        VERIFY_ARE_EQUAL(2u, page->_tabs.Size());

        Log::Comment(L"Create a third tab");
        TestOnUIThread([&page]() {
            NewTerminalArgs newTerminalArgs{ 2 };
            page->_OpenNewTab(newTerminalArgs);
        });
        VERIFY_ARE_EQUAL(3u, page->_tabs.Size());

        TestOnUIThread([&page]() {
            auto focusedTabIndexOpt{ page->_GetFocusedTabIndex() };
            VERIFY_IS_TRUE(focusedTabIndexOpt.has_value());
            VERIFY_ARE_EQUAL(2u, focusedTabIndexOpt.value());
        });

        TestOnUIThread([&page]() {
            Log::Comment(L"Switch to the first tab");
            page->_SelectTab(0);
        });

        TestOnUIThread([&page]() {
            auto focusedTabIndexOpt{ page->_GetFocusedTabIndex() };

            VERIFY_IS_TRUE(focusedTabIndexOpt.has_value());
            VERIFY_ARE_EQUAL(0u, focusedTabIndexOpt.value());
        });

        TestOnUIThread([&page]() {
            Log::Comment(L"Switch to the tab 6, which is greater than number of tabs. This should switch to the third tab");
            page->_SelectTab(6);
        });

        TestOnUIThread([&page]() {
            auto focusedTabIndexOpt{ page->_GetFocusedTabIndex() };
            VERIFY_IS_TRUE(focusedTabIndexOpt.has_value());
            VERIFY_ARE_EQUAL(2u, focusedTabIndexOpt.value());
        });
    }

    // Verify the preflight that a pane drop needs: splitting an _explicit_ pane
    // of a tab, with a source pane tree that has a minimum size of its own.
    void TabTests::PreCalculateCanSplitForPaneDrop()
    {
        auto page = _commonSetup();

        Log::Comment(L"Set up a tab with two panes side by side.");
        uint32_t firstId = 0, secondId = 0;
        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            firstId = tab->_activePane->Id().value();
            page->_SplitPane(nullptr, SplitDirection::Right, 0.5f, page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr));
            secondId = tab->_activePane->Id().value();
        });
        Sleep(250);

        TestOnUIThread([&]() {
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(2, tab->GetLeafPaneCount());
            VERIFY_ARE_NOT_EQUAL(firstId, secondId);
            VERIFY_ARE_EQUAL(secondId, tab->_activePane->Id().value());

            const auto firstPane = tab->_rootPane->FindPane(firstId);
            VERIFY_IS_NOT_NULL(firstPane);

            Log::Comment(L"The tab's minimum size covers the whole tree, not just one pane.");
            const auto treeMinSize = tab->GetMinSize();
            const auto leafMinSize = firstPane->GetMinSize();
            VERIFY_IS_TRUE(treeMinSize.Width > leafMinSize.Width);
            VERIFY_ARE_EQUAL(treeMinSize.Height, leafMinSize.Height);

            const winrt::Windows::Foundation::Size availableSpace{ 2000, 2000 };

            Log::Comment(L"Existing callers still target the active pane, and still resolve Automatic splits.");
            const auto automaticSplit = tab->PreCalculateCanSplit(SplitDirection::Automatic, 0.5f, { 2000, 500 });
            VERIFY_IS_TRUE(automaticSplit.has_value());
            VERIFY_ARE_EQUAL(static_cast<int32_t>(SplitDirection::Right), static_cast<int32_t>(automaticSplit.value()));
            VERIFY_IS_FALSE(tab->PreCalculateCanSplit(SplitDirection::Right, 0.5f, { 10, 10 }).has_value());

            Log::Comment(L"Targeting the active pane explicitly gives the same answer as the old overload.");
            const auto viaOldOverload = tab->PreCalculateCanSplit(SplitDirection::Right, 0.5f, availableSpace);
            const auto viaNewOverload = tab->PreCalculateCanSplit(tab->_activePane, SplitDirection::Right, 0.5f, availableSpace, std::nullopt);
            VERIFY_ARE_EQUAL(viaOldOverload.has_value(), viaNewOverload.has_value());
            VERIFY_IS_TRUE(viaNewOverload.has_value());
            VERIFY_ARE_EQUAL(static_cast<int32_t>(viaOldOverload.value()), static_cast<int32_t>(viaNewOverload.value()));

            Log::Comment(L"We can preflight a split of a pane that isn't the active one.");
            const auto explicitTarget = tab->PreCalculateCanSplit(firstPane, SplitDirection::Right, 0.5f, availableSpace, std::nullopt);
            VERIFY_IS_TRUE(explicitTarget.has_value());
            VERIFY_ARE_EQUAL(static_cast<int32_t>(SplitDirection::Right), static_cast<int32_t>(explicitTarget.value()));

            Log::Comment(L"A pane that isn't in this tab is never a valid target.");
            VERIFY_IS_FALSE(tab->PreCalculateCanSplit(nullptr, SplitDirection::Right, 0.5f, availableSpace, std::nullopt).has_value());

            Log::Comment(L"A small source tree fits into either axis.");
            VERIFY_IS_TRUE(tab->PreCalculateCanSplit(firstPane, SplitDirection::Right, 0.5f, availableSpace, winrt::Windows::Foundation::Size{ 10, 10 }).has_value());
            VERIFY_IS_TRUE(tab->PreCalculateCanSplit(firstPane, SplitDirection::Down, 0.5f, availableSpace, winrt::Windows::Foundation::Size{ 10, 10 }).has_value());

            Log::Comment(L"A source tree that's too big for its half of the split axis is rejected.");
            VERIFY_IS_FALSE(tab->PreCalculateCanSplit(firstPane, SplitDirection::Right, 0.5f, availableSpace, winrt::Windows::Foundation::Size{ 10000, 10 }).has_value());
            VERIFY_IS_FALSE(tab->PreCalculateCanSplit(firstPane, SplitDirection::Down, 0.5f, availableSpace, winrt::Windows::Foundation::Size{ 10, 10000 }).has_value());

            Log::Comment(L"A source tree that fits the split axis but not the cross axis is rejected too.");
            VERIFY_IS_FALSE(tab->PreCalculateCanSplit(firstPane, SplitDirection::Right, 0.5f, availableSpace, winrt::Windows::Foundation::Size{ 10, 10000 }).has_value());
            VERIFY_IS_FALSE(tab->PreCalculateCanSplit(firstPane, SplitDirection::Down, 0.5f, availableSpace, winrt::Windows::Foundation::Size{ 10000, 10 }).has_value());
        });
    }

    // Verify the mutation half of a pane drop: attaching a whole incoming pane
    // tree to an _exact_ pane of a tab, rather than to whichever pane is active.
    void TabTests::AttachPaneTreeToExactTarget()
    {
        auto page = _commonSetup();

        Log::Comment(L"Set up a tab with two panes side by side. The second one is active.");
        uint32_t firstId = 0, secondId = 0;
        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            firstId = tab->_activePane->Id().value();
            page->_SplitPane(nullptr, SplitDirection::Right, 0.5f, page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr));
            secondId = tab->_activePane->Id().value();
        });
        Sleep(250);

        TestOnUIThread([&]() {
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(2, tab->GetLeafPaneCount());
            VERIFY_ARE_NOT_EQUAL(firstId, secondId);
            VERIFY_ARE_EQUAL(secondId, tab->_activePane->Id().value());

            Log::Comment(L"Build a detached two-leaf tree, the shape a dragged tab's root has.");
            auto incomingFirst = page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr);
            auto incomingSecond = page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr);
            VERIFY_IS_NOT_NULL(incomingFirst);
            VERIFY_IS_NOT_NULL(incomingSecond);
            incomingFirst->SetActive();
            auto incoming = std::make_shared<Pane>(incomingFirst, incomingSecond, ::SplitState::Vertical, 0.5f);

            auto target = tab->_rootPane->FindPane(firstId);
            VERIFY_IS_NOT_NULL(target);
            VERIFY_IS_TRUE(target != tab->_activePane, L"We're deliberately targeting the pane that isn't active");

            Log::Comment(L"Bad arguments never mutate the tab.");
            VERIFY_IS_FALSE(tab->AttachPane(nullptr, target, SplitDirection::Down, 0.5f));
            VERIFY_IS_FALSE(tab->AttachPane(incoming, nullptr, SplitDirection::Down, 0.5f));
            VERIFY_IS_FALSE(tab->AttachPane(incoming, target, SplitDirection::Automatic, 0.5f));
            VERIFY_ARE_EQUAL(2, tab->GetLeafPaneCount());

            Log::Comment(L"A pane that isn't in this tab is not a target either.");
            auto stray = page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr);
            VERIFY_IS_NOT_NULL(stray);
            stray->Id(firstId);
            VERIFY_IS_FALSE(tab->AttachPane(incoming, stray, SplitDirection::Down, 0.5f));
            VERIFY_ARE_EQUAL(2, tab->GetLeafPaneCount());

            Log::Comment(L"Attach the whole tree below the non-active pane.");
            VERIFY_IS_TRUE(tab->AttachPane(incoming, target, SplitDirection::Down, 0.5f));

            Log::Comment(L"Every leaf of both trees survived.");
            VERIFY_ARE_EQUAL(4, tab->GetLeafPaneCount());

            Log::Comment(L"The target handed its ID to the half that kept its content.");
            const auto targetAfter = tab->_rootPane->FindPane(firstId);
            VERIFY_IS_NOT_NULL(targetAfter);
            VERIFY_IS_TRUE(targetAfter != target, L"The old leaf became the parent of the split");
            VERIFY_IS_TRUE(targetAfter->GetContent() != nullptr);
            VERIFY_IS_TRUE(target->GetContent() == nullptr);

            Log::Comment(L"The pane we didn't target was left completely alone.");
            VERIFY_IS_NOT_NULL(tab->_rootPane->FindPane(secondId));

            Log::Comment(L"The incoming leaves were renumbered into this tab's ID space.");
            VERIFY_IS_TRUE(incomingFirst->Id().has_value());
            VERIFY_IS_TRUE(incomingSecond->Id().has_value());
            VERIFY_ARE_NOT_EQUAL(firstId, incomingFirst->Id().value());
            VERIFY_ARE_NOT_EQUAL(secondId, incomingFirst->Id().value());
            VERIFY_ARE_NOT_EQUAL(incomingFirst->Id().value(), incomingSecond->Id().value());

            Log::Comment(L"Focus followed the content the user dragged.");
            VERIFY_IS_NOT_NULL(tab->_activePane);
            VERIFY_IS_TRUE(tab->_activePane == incomingFirst || tab->_activePane == incomingSecond);
        });
    }

    // The drag metadata is the only thing that tells a content drop target
    // whether a drag is a pane drop at all. A Settings tab has to stay draggable
    // as a tab while never advertising itself as a pane.
    void TabTests::PaneDragMetadataOmitsSettingsTab()
    {
        using namespace winrt::TerminalApp::implementation;

        auto page = _commonSetup();
        _splitFocusedTab(page, SplitDirection::Right);

        TestOnUIThread([&]() {
            NewTerminalArgs newTerminalArgs{ 0 };
            page->_OpenNewTab(newTerminalArgs);
        });
        Sleep(250);

        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(2u, page->_tabs.Size());
            const auto terminalTab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(2, terminalTab->GetLeafPaneCount());

            Log::Comment(L"A terminal tab advertises a drag ID and its whole tree's minimum size.");
            DataPackage terminalPackage{};
            const auto dragId = page->_describeTabDrag(terminalPackage, terminalTab);
            VERIFY_ARE_NOT_EQUAL(0ull, dragId);

            const auto source = page->_paneDragSourceFromDataView(terminalPackage.GetView());
            VERIFY_IS_TRUE(source.has_value());
            VERIFY_ARE_EQUAL(dragId, source->dragId);
            VERIFY_ARE_EQUAL(page->_WindowProperties.WindowId(), source->windowId);

            const auto treeMinSize = terminalTab->GetMinSize();
            VERIFY_ARE_EQUAL(treeMinSize.Width, source->minSize.Width);
            VERIFY_ARE_EQUAL(treeMinSize.Height, source->minSize.Height);

            Log::Comment(L"Every drag gets its own ID, so a target can tell them apart.");
            DataPackage secondPackage{};
            VERIFY_ARE_NOT_EQUAL(dragId, page->_describeTabDrag(secondPackage, terminalTab));

            Log::Comment(L"The Settings tab still identifies itself, but never as a pane source.");
            const auto settingsTab = page->_tabs.GetAt(1);
            page->_settingsTab = settingsTab;

            DataPackage settingsPackage{};
            VERIFY_ARE_EQUAL(0ull, page->_describeTabDrag(settingsPackage, page->_GetTabImpl(settingsTab)));
            VERIFY_IS_TRUE(settingsPackage.Properties().HasKey(winrt::hstring{ TabDragWindowIdKey }));
            VERIFY_IS_TRUE(settingsPackage.Properties().HasKey(winrt::hstring{ TabDragPidKey }));
            VERIFY_IS_FALSE(settingsPackage.Properties().HasKey(winrt::hstring{ TabDragIdKey }));
            VERIFY_IS_FALSE(page->_paneDragSourceFromDataView(settingsPackage.GetView()).has_value());

            Log::Comment(L"Somebody else's package is never a pane source either.");
            DataPackage foreign{};
            foreign.SetText(L"hello");
            VERIFY_IS_FALSE(page->_paneDragSourceFromDataView(foreign.GetView()).has_value());
        });
    }

    // The pure geometry the drag preview and the tab-strip hover both depend on.
    void TabTests::PaneDropPreviewGeometry()
    {
        using TerminalPage = winrt::TerminalApp::implementation::TerminalPage;

        constexpr winrt::Windows::Foundation::Rect bounds{ 100.0f, 50.0f, 400.0f, 200.0f };

        Log::Comment(L"The preview is exactly the half of the pane the new tree would take.");
        const auto left = TerminalPage::_paneDropPreviewBounds(bounds, SplitDirection::Left);
        VERIFY_ARE_EQUAL(100.0f, left.X);
        VERIFY_ARE_EQUAL(50.0f, left.Y);
        VERIFY_ARE_EQUAL(200.0f, left.Width);
        VERIFY_ARE_EQUAL(200.0f, left.Height);

        const auto right = TerminalPage::_paneDropPreviewBounds(bounds, SplitDirection::Right);
        VERIFY_ARE_EQUAL(300.0f, right.X);
        VERIFY_ARE_EQUAL(50.0f, right.Y);
        VERIFY_ARE_EQUAL(200.0f, right.Width);
        VERIFY_ARE_EQUAL(200.0f, right.Height);

        const auto up = TerminalPage::_paneDropPreviewBounds(bounds, SplitDirection::Up);
        VERIFY_ARE_EQUAL(100.0f, up.X);
        VERIFY_ARE_EQUAL(50.0f, up.Y);
        VERIFY_ARE_EQUAL(400.0f, up.Width);
        VERIFY_ARE_EQUAL(100.0f, up.Height);

        const auto down = TerminalPage::_paneDropPreviewBounds(bounds, SplitDirection::Down);
        VERIFY_ARE_EQUAL(100.0f, down.X);
        VERIFY_ARE_EQUAL(150.0f, down.Y);
        VERIFY_ARE_EQUAL(400.0f, down.Width);
        VERIFY_ARE_EQUAL(100.0f, down.Height);

        Log::Comment(L"The tab-strip hit test is half-open: the origin is in, the far edge is out.");
        VERIFY_IS_TRUE(TerminalPage::_pointWithinSize({ 0.0f, 0.0f }, 100.0, 30.0));
        VERIFY_IS_TRUE(TerminalPage::_pointWithinSize({ 99.0f, 29.0f }, 100.0, 30.0));
        VERIFY_IS_FALSE(TerminalPage::_pointWithinSize({ 100.0f, 15.0f }, 100.0, 30.0));
        VERIFY_IS_FALSE(TerminalPage::_pointWithinSize({ 50.0f, 30.0f }, 100.0, 30.0));

        Log::Comment(L"A point before the element, or an element with no size, is never inside.");
        VERIFY_IS_FALSE(TerminalPage::_pointWithinSize({ -1.0f, 15.0f }, 100.0, 30.0));
        VERIFY_IS_FALSE(TerminalPage::_pointWithinSize({ 50.0f, -1.0f }, 100.0, 30.0));
        VERIFY_IS_FALSE(TerminalPage::_pointWithinSize({ 0.0f, 0.0f }, 0.0, 0.0));
    }

    // Verify the destination-local bookkeeping a pane drop needs: stashing a
    // pending target, revalidating it right before mutation, and picking out a
    // newly created tab by identity rather than by index.
    void TabTests::PendingPaneDropStateAndIdentity()
    {
        auto page = _commonSetup();

        uint32_t firstId = 0;
        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());
            auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            firstId = tab->_activePane->Id().value();
            page->_SplitPane(nullptr, SplitDirection::Right, 0.5f, page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr));
        });
        Sleep(250);

        winrt::TerminalApp::implementation::TerminalPage::PaneDropTarget dropTarget{};
        winrt::TerminalApp::implementation::TerminalPage::PaneDragSource dragSource{};
        dragSource.windowId = 1;
        dragSource.dragId = 42;
        dragSource.minSize = { 10, 10 };

        const winrt::Windows::Foundation::Size availableSpace{ 2000, 2000 };

        TestOnUIThread([&]() {
            const auto projectedTab = page->_tabs.GetAt(0);
            const auto targetPane = page->_GetTabImpl(projectedTab)->_rootPane->FindPane(firstId);
            VERIFY_IS_NOT_NULL(targetPane);
            dropTarget.tab = winrt::make_weak(projectedTab);
            dropTarget.pane = targetPane;
            // Staging must trust the captured identities, not a tab index that
            // may have shifted after the last DragOver.
            dropTarget.tabIndex = std::numeric_limits<uint32_t>::max();
            dropTarget.paneId = firstId;
            dropTarget.direction = SplitDirection::Right;

            Log::Comment(L"A validated drop target becomes an identity-based pending target.");
            const auto pending = page->_makePendingPaneDropTarget(dropTarget);
            VERIFY_IS_TRUE(pending.has_value());
            VERIFY_ARE_EQUAL(firstId, pending->paneId);
            VERIFY_IS_TRUE(pending->tab.get() != nullptr);

            Log::Comment(L"It resolves back to the exact pane we pointed at.");
            const auto resolved = page->_resolvePendingPaneDrop(*pending, dragSource.minSize, availableSpace);
            VERIFY_IS_TRUE(resolved.has_value());
            VERIFY_IS_NOT_NULL(resolved->pane);
            VERIFY_ARE_EQUAL(firstId, resolved->pane->Id().value());
            VERIFY_ARE_EQUAL(static_cast<int32_t>(SplitDirection::Right), static_cast<int32_t>(resolved->direction));

            Log::Comment(L"An incoming tree that no longer fits is rejected.");
            VERIFY_IS_FALSE(page->_resolvePendingPaneDrop(*pending, winrt::Windows::Foundation::Size{ 10000, 10 }, availableSpace).has_value());

            Log::Comment(L"So is a destination that has since become too small.");
            VERIFY_IS_FALSE(page->_resolvePendingPaneDrop(*pending, dragSource.minSize, winrt::Windows::Foundation::Size{ 10, 10 }).has_value());

            Log::Comment(L"Neither is a pane ID that no longer names that pane.");
            auto stale{ *pending };
            stale.paneId = 0xf00d;
            VERIFY_IS_FALSE(page->_resolvePendingPaneDrop(stale, dragSource.minSize, availableSpace).has_value());

            Log::Comment(L"Nor is a tab that has gone away.");
            auto deadTab{ *pending };
            deadTab.tab = {};
            VERIFY_IS_FALSE(page->_resolvePendingPaneDrop(deadTab, dragSource.minSize, availableSpace).has_value());

            Log::Comment(L"Nor is a pane that has been detached from the tree.");
            auto strayPane = page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr);
            VERIFY_IS_NOT_NULL(strayPane);
            auto detached{ *pending };
            detached.pane = strayPane;
            VERIFY_IS_FALSE(page->_resolvePendingPaneDrop(detached, dragSource.minSize, availableSpace).has_value());
        });

        TestOnUIThread([&]() {
            Log::Comment(L"Stashed state is one-shot: the second consumer gets nothing.");
            VERIFY_IS_TRUE(page->_stashPendingRemotePaneMove(dropTarget));
            const auto taken = page->_takePendingRemotePaneMove();
            VERIFY_IS_TRUE(taken.has_value());
            VERIFY_ARE_EQUAL(page->_tabs.Size(), static_cast<uint32_t>(taken->preexistingTabs.size()));
            VERIFY_IS_FALSE(page->_takePendingRemotePaneMove().has_value());

            Log::Comment(L"Cleanup is idempotent, and clears both flavours.");
            VERIFY_IS_TRUE(page->_stashPendingLocalPaneMove(dropTarget, page->_GetTabImpl(page->_tabs.GetAt(0))));
            VERIFY_IS_FALSE(page->_takePendingRemotePaneMove().has_value());
            page->_clearPendingPaneMoves();
            page->_clearPendingPaneMoves();
            VERIFY_IS_FALSE(page->_takePendingLocalPaneMove().has_value());

            Log::Comment(L"A local move needs a source tab.");
            VERIFY_IS_FALSE(page->_stashPendingLocalPaneMove(dropTarget, nullptr));
        });

        std::vector<winrt::TerminalApp::Tab> snapshot;
        TestOnUIThread([&]() {
            snapshot = page->_snapshotTabIdentities();
            VERIFY_ARE_EQUAL(1u, static_cast<uint32_t>(snapshot.size()));
            VERIFY_IS_TRUE(page->_tabAddedSinceSnapshot(snapshot) == nullptr);
        });

        TestOnUIThread([&]() {
            NewTerminalArgs newTerminalArgs{ 1 };
            page->_OpenNewTab(newTerminalArgs);
        });
        Sleep(250);

        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(2u, page->_tabs.Size());

            Log::Comment(L"Exactly one tab is new, and we find it by identity.");
            const auto added = page->_tabAddedSinceSnapshot(snapshot);
            VERIFY_IS_TRUE(added != nullptr);
            VERIFY_IS_TRUE(added != snapshot.at(0));

            uint32_t index{};
            VERIFY_IS_TRUE(page->_tabs.IndexOf(added, index));
        });

        TestOnUIThread([&]() {
            NewTerminalArgs newTerminalArgs{ 1 };
            page->_OpenNewTab(newTerminalArgs);
        });
        Sleep(250);

        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(3u, page->_tabs.Size());

            Log::Comment(L"Two new tabs is ambiguous, so we refuse to guess.");
            VERIFY_IS_TRUE(page->_tabAddedSinceSnapshot(snapshot) == nullptr);
        });
    }

    // Helper: give the currently focused tab a second pane.
    void TabTests::_splitFocusedTab(winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage>& page,
                                    const SplitDirection direction)
    {
        TestOnUIThread([&]() {
            page->_SplitPane(nullptr, direction, 0.5f, page->_MakePane(nullptr, page->_GetFocusedTab(), nullptr));
        });
        Sleep(250);
    }

    // Helper: build the pending-drop input for a given tab/pane, the way an
    // accepted content-area drop would have.
    void TabTests::_makeDropTarget(winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage>& page,
                                   const uint32_t tabIndex,
                                   const uint32_t paneId,
                                   const SplitDirection direction,
                                   const winrt::Windows::Foundation::Size& sourceMinSize,
                                   winrt::TerminalApp::implementation::TerminalPage::PaneDropTarget& dropTarget,
                                   winrt::TerminalApp::implementation::TerminalPage::PaneDragSource& dragSource)
    {
        const auto projectedTab = page->_tabs.GetAt(tabIndex);
        const auto pane = page->_GetTabImpl(projectedTab)->_rootPane->FindPane(paneId);
        VERIFY_IS_NOT_NULL(pane);

        dragSource.windowId = 0;
        dragSource.dragId = 99;
        dragSource.minSize = sourceMinSize;

        dropTarget.tab = winrt::make_weak(projectedTab);
        dropTarget.pane = pane;
        dropTarget.tabIndex = tabIndex;
        dropTarget.paneId = paneId;
        dropTarget.direction = direction;
    }

    // The same-window commit: a whole multi-pane source tree lands on an exact,
    // non-active pane of another tab, and the emptied source tab goes away.
    void TabTests::CommitLocalPaneMoveIntoExactTarget()
    {
        auto page = _commonSetup();

        uint32_t destPaneId = 0;
        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());
            destPaneId = page->_GetTabImpl(page->_tabs.GetAt(0))->_activePane->Id().value();
        });

        Log::Comment(L"Destination tab gets two panes; the drop target is the one that isn't active.");
        _splitFocusedTab(page, SplitDirection::Right);

        TestOnUIThread([&]() {
            NewTerminalArgs newTerminalArgs{ 0 };
            page->_OpenNewTab(newTerminalArgs);
        });
        Sleep(250);

        Log::Comment(L"Source tab gets two panes as well, so we're moving a whole tree.");
        _splitFocusedTab(page, SplitDirection::Down);

        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(2u, page->_tabs.Size());
            const auto destTab = page->_GetTabImpl(page->_tabs.GetAt(0));
            const auto sourceTab = page->_GetTabImpl(page->_tabs.GetAt(1));
            VERIFY_ARE_EQUAL(2, destTab->GetLeafPaneCount());
            VERIFY_ARE_EQUAL(2, sourceTab->GetLeafPaneCount());

            const auto sourceRoot = sourceTab->GetRootPane();
            VERIFY_IS_NOT_NULL(sourceRoot);

            winrt::TerminalApp::implementation::TerminalPage::PaneDropTarget dropTarget{};
            winrt::TerminalApp::implementation::TerminalPage::PaneDragSource dragSource{};
            _makeDropTarget(page, 0, destPaneId, SplitDirection::Down, sourceTab->GetMinSize(), dropTarget, dragSource);

            VERIFY_IS_TRUE(page->_stashPendingLocalPaneMove(dropTarget, sourceTab));
            VERIFY_IS_TRUE(page->_commitPendingLocalPaneMove());

            Log::Comment(L"The emptied source tab was removed through the normal lifecycle.");
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());

            const auto merged = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_IS_TRUE(merged.get() == destTab.get());

            Log::Comment(L"Every leaf of both trees survived, and the source tree kept its shape.");
            VERIFY_ARE_EQUAL(4, merged->GetLeafPaneCount());
            VERIFY_IS_NOT_NULL(merged->_rootPane->FindPane(destPaneId));

            Log::Comment(L"The destination stays selected.");
            VERIFY_IS_TRUE(page->_GetFocusedTab() == page->_tabs.GetAt(0));

            Log::Comment(L"The state was one-shot: a second commit does nothing.");
            VERIFY_IS_FALSE(page->_commitPendingLocalPaneMove());
        });
    }

    // A local drop that fails validation before anything is detached must leave
    // the source tab, and its panes, completely alone.
    void TabTests::LocalPaneMoveValidationFailureLeavesSourceAlone()
    {
        auto page = _commonSetup();

        uint32_t destPaneId = 0;
        TestOnUIThread([&]() {
            destPaneId = page->_GetTabImpl(page->_tabs.GetAt(0))->_activePane->Id().value();
        });
        _splitFocusedTab(page, SplitDirection::Right);

        TestOnUIThread([&]() {
            NewTerminalArgs newTerminalArgs{ 0 };
            page->_OpenNewTab(newTerminalArgs);
        });
        Sleep(250);

        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(2u, page->_tabs.Size());
            const auto destination = page->_tabs.GetAt(0);
            const auto source = page->_tabs.GetAt(1);
            const auto sourceTab = page->_GetTabImpl(source);

            winrt::TerminalApp::implementation::TerminalPage::PaneDropTarget dropTarget{};
            winrt::TerminalApp::implementation::TerminalPage::PaneDragSource dragSource{};
            _makeDropTarget(page, 0, destPaneId, SplitDirection::Down, sourceTab->GetMinSize(), dropTarget, dragSource);

            page->_tabHoverSwitch.restoreTab = source;
            page->_tabHoverSwitch.switchedTab = destination;
            page->_selectTabForDrag(destination, false);
            page->_UpdateMRUTab(destination);
            VERIFY_IS_TRUE(page->_mruTabs.GetAt(0) == destination);

            Log::Comment(L"A pane ID that no longer names the target pane is rejected...");
            auto stale{ dropTarget };
            VERIFY_IS_TRUE(page->_stashPendingLocalPaneMove(stale, sourceTab));
            page->_pendingLocalPaneMove->target.paneId = 0xf00d;
            VERIFY_IS_FALSE(page->_commitPendingLocalPaneMove());
            VERIFY_IS_TRUE(page->_GetFocusedTab() == source);
            VERIFY_ARE_EQUAL(winrt::Windows::UI::Xaml::FocusState::Programmatic, sourceTab->_focusState);
            VERIFY_IS_TRUE(page->_mruTabs.GetAt(0) == source);

            Log::Comment(L"...and so is a destination tab that has gone away.");
            VERIFY_IS_TRUE(page->_stashPendingLocalPaneMove(dropTarget, sourceTab));
            page->_pendingLocalPaneMove->target.tab = {};
            VERIFY_IS_FALSE(page->_commitPendingLocalPaneMove());

            Log::Comment(L"Nothing was detached: both tabs and all their panes are intact.");
            VERIFY_ARE_EQUAL(2u, page->_tabs.Size());
            VERIFY_ARE_EQUAL(2, page->_GetTabImpl(page->_tabs.GetAt(0))->GetLeafPaneCount());
            VERIFY_ARE_EQUAL(1, page->_GetTabImpl(page->_tabs.GetAt(1))->GetLeafPaneCount());
            VERIFY_IS_NOT_NULL(page->_GetTabImpl(page->_tabs.GetAt(1))->GetRootPane());
        });
    }

    // Build the Content actions for a tab the way the cross-window move path
    // does, including the newTab substitution TerminalWindow performs when the
    // transfer isn't aimed at a specific tab index. The tab is detached and
    // removed, exactly as the source window would.
    IVector<ActionAndArgs> TabTests::_takeTabContentForTransfer(
        winrt::com_ptr<winrt::TerminalApp::implementation::TerminalPage>& page,
        const winrt::com_ptr<winrt::TerminalApp::implementation::Tab>& tab)
    {
        auto built = tab->BuildStartupActions(BuildStartupKind::Content);
        auto actions = winrt::single_threaded_vector<ActionAndArgs>(std::move(built));
        VERIFY_IS_TRUE(actions.Size() > 0);

        const auto& first = actions.GetAt(0);
        if (first.Action() == ShortcutAction::SplitPane)
        {
            const auto splitArgs = first.Args() ? first.Args().try_as<SplitPaneArgs>() : nullptr;
            ActionAndArgs newAction{ ShortcutAction::NewTab,
                                     NewTabArgs(splitArgs ? splitArgs.ContentArgs() : nullptr) };
            actions.SetAt(0, newAction);
        }

        // This is what the source window does: hand the live content off, then
        // let go of the tab.
        page->_DetachTabFromWindow(tab);
        page->_RemoveTab(*tab);
        return actions;
    }

    // The cross-window commit, without a second AppHost: transferred content
    // arrives as a temporary tab and is merged into the exact target pane.
    void TabTests::AttachContentMergesRemoteTabIntoTarget()
    {
        auto page = _commonSetup();

        uint32_t destPaneId = 0;
        TestOnUIThread([&]() {
            destPaneId = page->_GetTabImpl(page->_tabs.GetAt(0))->_activePane->Id().value();
        });
        _splitFocusedTab(page, SplitDirection::Right);

        TestOnUIThread([&]() {
            NewTerminalArgs newTerminalArgs{ 0 };
            page->_OpenNewTab(newTerminalArgs);
        });
        Sleep(250);
        _splitFocusedTab(page, SplitDirection::Down);

        IVector<ActionAndArgs> actions{ nullptr };
        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(2u, page->_tabs.Size());
            const auto remoteTab = page->_GetTabImpl(page->_tabs.GetAt(1));
            VERIFY_ARE_EQUAL(2, remoteTab->GetLeafPaneCount());

            winrt::TerminalApp::implementation::TerminalPage::PaneDropTarget dropTarget{};
            winrt::TerminalApp::implementation::TerminalPage::PaneDragSource dragSource{};
            _makeDropTarget(page, 0, destPaneId, SplitDirection::Down, remoteTab->GetMinSize(), dropTarget, dragSource);

            actions = _takeTabContentForTransfer(page, remoteTab);
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size(), L"The 'remote' tab is gone, exactly as it would be");

            // Snapshot happens after the source is gone, just like a real drop.
            VERIFY_IS_TRUE(page->_stashPendingRemotePaneMove(dropTarget));
        });
        Sleep(250);

        TestOnUIThread([&]() {
            page->AttachContent(actions, UINT32_MAX);
        });
        Sleep(500);

        TestOnUIThread([&]() {
            Log::Comment(L"The temporary tab was consumed, not left behind.");
            VERIFY_ARE_EQUAL(1u, page->_tabs.Size());

            const auto merged = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(4, merged->GetLeafPaneCount());
            VERIFY_IS_NOT_NULL(merged->_rootPane->FindPane(destPaneId));

            Log::Comment(L"And the pending state is gone.");
            VERIFY_IS_FALSE(page->_takePendingRemotePaneMove().has_value());
        });
    }

    // If the destination is no longer valid by the time the transferred content
    // arrives, it stays a normal tab. It must never be dropped on the floor.
    void TabTests::RemoteLateFailureLeavesContentAsNormalTab()
    {
        auto page = _commonSetup();

        uint32_t destPaneId = 0;
        TestOnUIThread([&]() {
            destPaneId = page->_GetTabImpl(page->_tabs.GetAt(0))->_activePane->Id().value();
        });
        _splitFocusedTab(page, SplitDirection::Right);

        TestOnUIThread([&]() {
            NewTerminalArgs newTerminalArgs{ 0 };
            page->_OpenNewTab(newTerminalArgs);
        });
        Sleep(250);

        IVector<ActionAndArgs> actions{ nullptr };
        TestOnUIThread([&]() {
            const auto remoteTab = page->_GetTabImpl(page->_tabs.GetAt(1));

            winrt::TerminalApp::implementation::TerminalPage::PaneDropTarget dropTarget{};
            winrt::TerminalApp::implementation::TerminalPage::PaneDragSource dragSource{};
            _makeDropTarget(page, 0, destPaneId, SplitDirection::Down, remoteTab->GetMinSize(), dropTarget, dragSource);

            actions = _takeTabContentForTransfer(page, remoteTab);
            VERIFY_IS_TRUE(page->_stashPendingRemotePaneMove(dropTarget));

            // The destination pane goes away between the drop and the commit.
            page->_pendingRemotePaneMove->target.paneId = 0xf00d;
        });
        Sleep(250);

        TestOnUIThread([&]() {
            page->AttachContent(actions, UINT32_MAX);
        });
        Sleep(500);

        TestOnUIThread([&]() {
            Log::Comment(L"The content is still here, as a standalone tab.");
            VERIFY_ARE_EQUAL(2u, page->_tabs.Size());
            VERIFY_ARE_EQUAL(2, page->_GetTabImpl(page->_tabs.GetAt(0))->GetLeafPaneCount());
            VERIFY_ARE_EQUAL(1, page->_GetTabImpl(page->_tabs.GetAt(1))->GetLeafPaneCount());
            VERIFY_IS_FALSE(page->_takePendingRemotePaneMove().has_value());
        });
    }

    // A transferred tab that unexpectedly resolves to Settings is left alone.
    void TabTests::SettingsTabRejectedAsPaneDropSourceAtCommit()
    {
        auto page = _commonSetup();

        uint32_t destPaneId = 0;
        TestOnUIThread([&]() {
            const auto destination = page->_GetTabImpl(page->_tabs.GetAt(0));
            destPaneId = destination->_activePane->Id().value();
            VERIFY_IS_TRUE(page->_tabSupportsPaneDrop(destination));
        });
        _splitFocusedTab(page, SplitDirection::Right);

        TestOnUIThread([&]() {
            winrt::TerminalApp::implementation::TerminalPage::PaneDropTarget dropTarget{};
            winrt::TerminalApp::implementation::TerminalPage::PaneDragSource dragSource{};
            _makeDropTarget(page, 0, destPaneId, SplitDirection::Down, { 1, 1 }, dropTarget, dragSource);
            VERIFY_IS_TRUE(page->_stashPendingRemotePaneMove(dropTarget));
        });

        TestOnUIThread([&]() {
            NewTerminalArgs newTerminalArgs{ 0 };
            page->_OpenNewTab(newTerminalArgs);
        });
        Sleep(250);

        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(2u, page->_tabs.Size());

            const auto settingsTab = page->_tabs.GetAt(1);
            page->_settingsTab = settingsTab;
            const auto settingsImpl = page->_GetTabImpl(settingsTab);
            VERIFY_IS_FALSE(page->_tabSupportsPaneDrop(settingsImpl));

            auto pending = page->_takePendingRemotePaneMove();
            VERIFY_IS_TRUE(pending.has_value());
            VERIFY_IS_FALSE(page->_commitPendingRemotePaneMove(*pending));

            Log::Comment(L"The defensive remote check leaves Settings as the tracked standalone tab.");
            VERIFY_ARE_EQUAL(2u, page->_tabs.Size());
            VERIFY_IS_TRUE(page->_settingsTab == settingsTab);
            VERIFY_IS_NOT_NULL(settingsImpl->GetRootPane());
        });
    }

    // A target that becomes the Settings tab after drop acceptance is rejected.
    void TabTests::SettingsTabRejectedAsPaneDropDestinationAtCommit()
    {
        auto page = _commonSetup();

        uint32_t destPaneId = 0;
        TestOnUIThread([&]() {
            destPaneId = page->_GetTabImpl(page->_tabs.GetAt(0))->_activePane->Id().value();
        });
        _splitFocusedTab(page, SplitDirection::Right);

        TestOnUIThread([&]() {
            const auto destination = page->_tabs.GetAt(0);
            const auto destinationImpl = page->_GetTabImpl(destination);

            winrt::TerminalApp::implementation::TerminalPage::PaneDropTarget dropTarget{};
            winrt::TerminalApp::implementation::TerminalPage::PaneDragSource dragSource{};
            _makeDropTarget(page, 0, destPaneId, SplitDirection::Down, { 1, 1 }, dropTarget, dragSource);
            VERIFY_IS_TRUE(page->_stashPendingRemotePaneMove(dropTarget));

            page->_settingsTab = destination;
            VERIFY_IS_FALSE(page->_tabSupportsPaneDrop(destinationImpl));
        });

        TestOnUIThread([&]() {
            NewTerminalArgs newTerminalArgs{ 0 };
            page->_OpenNewTab(newTerminalArgs);
        });
        Sleep(250);

        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(2u, page->_tabs.Size());

            auto pending = page->_takePendingRemotePaneMove();
            VERIFY_IS_TRUE(pending.has_value());
            VERIFY_IS_FALSE(page->_commitPendingRemotePaneMove(*pending));

            const auto destination = page->_GetTabImpl(page->_tabs.GetAt(0));
            const auto transferred = page->_GetTabImpl(page->_tabs.GetAt(1));
            VERIFY_ARE_EQUAL(2, destination->GetLeafPaneCount());
            VERIFY_ARE_EQUAL(1, transferred->GetLeafPaneCount());
            VERIFY_IS_TRUE(page->_settingsTab == page->_tabs.GetAt(0));
        });
    }

    // The hover-preview state machine: what a drag that ends without a drop puts
    // back, and what it must leave alone.
    void TabTests::TabHoverSwitchRestoreSemantics()
    {
        auto page = _commonSetup();

        TestOnUIThread([&]() {
            NewTerminalArgs newTerminalArgs{ 0 };
            page->_OpenNewTab(newTerminalArgs);
        });
        Sleep(250);

        TestOnUIThread([&]() {
            VERIFY_ARE_EQUAL(2u, page->_tabs.Size());
            const auto first = page->_tabs.GetAt(0);
            const auto second = page->_tabs.GetAt(1);
            VERIFY_IS_TRUE(page->_GetFocusedTab() == second, L"The tab we just opened is the selected one");

            Log::Comment(L"Previewing a tab shows it...");
            page->_tabHoverSwitch.restoreTab = second;
            page->_tabHoverSwitch.switchedTab = first;
            page->_selectTabForDrag(first, false);
            VERIFY_IS_TRUE(page->_GetFocusedTab() == first);

            Log::Comment(L"...and ending the drag puts the pre-hover tab back.");
            page->_endPaneDrag(true, false);
            VERIFY_IS_TRUE(page->_GetFocusedTab() == second);
            VERIFY_IS_TRUE(page->_tabHoverSwitch.switchedTab == nullptr);
            VERIFY_IS_TRUE(page->_tabHoverSwitch.restoreTab == nullptr);
            VERIFY_IS_FALSE(page->_paneDropTarget.has_value());
        });

        TestOnUIThread([&]() {
            const auto first = page->_tabs.GetAt(0);
            const auto second = page->_tabs.GetAt(1);

            Log::Comment(L"A drop that committed against the preview is never rolled back.");
            page->_selectTabForDrag(first, false);
            page->_tabHoverSwitch.restoreTab = second;
            page->_tabHoverSwitch.switchedTab = first;
            page->_markTabHoverDropCommitted();
            page->_endPaneDrag(true, false);
            VERIFY_IS_TRUE(page->_GetFocusedTab() == first);

            Log::Comment(L"A drag that ends with restoreSelection false leaves the preview in place.");
            page->_selectTabForDrag(second, false);
            page->_tabHoverSwitch.restoreTab = first;
            page->_tabHoverSwitch.switchedTab = second;
            page->_endPaneDrag(false);
            VERIFY_IS_TRUE(page->_GetFocusedTab() == second);

            Log::Comment(L"Forgetting the tab we'd restore drops the restore entirely.");
            page->_selectTabForDrag(first, false);
            page->_tabHoverSwitch.restoreTab = second;
            page->_tabHoverSwitch.switchedTab = first;
            page->_forgetTabInPaneDragState(second);
            VERIFY_IS_TRUE(page->_tabHoverSwitch.restoreTab == nullptr);
            page->_endPaneDrag(true, false);
            VERIFY_IS_TRUE(page->_GetFocusedTab() == first);
        });
    }

    // The leak guard is the only backstop a *target* window has for a drag that
    // simply stops existing. The source window gets TabDragCompleted, so it must
    // not arm one that could expire mid-drag.
    void TabTests::TabDragLeakGuardArming()
    {
        auto page = _commonSetup();

        TestOnUIThread([&]() {
            page->_stashed.dragId = 7;
            page->_tabHoverSwitch.dragId = 7;
            page->_tabHoverSwitch.sourceWindowId = page->_WindowProperties.WindowId();

            Log::Comment(L"A drag that started here never arms the guard.");
            page->_refreshTabDragLeakGuard();
            VERIFY_IS_FALSE(page->_tabDragLeakGuardTimer.IsEnabled());

            Log::Comment(L"A drag from another window does, and stays armed across refreshes.");
            page->_tabHoverSwitch.sourceWindowId = page->_WindowProperties.WindowId() + 1;
            page->_refreshTabDragLeakGuard();
            VERIFY_IS_TRUE(page->_tabDragLeakGuardTimer.IsEnabled());
            page->_refreshTabDragLeakGuard();
            VERIFY_IS_TRUE(page->_tabDragLeakGuardTimer.IsEnabled());

            Log::Comment(L"A committed drop disarms it, because the drag is over.");
            page->_markTabHoverDropCommitted();
            VERIFY_IS_FALSE(page->_tabDragLeakGuardTimer.IsEnabled());

            Log::Comment(L"So does ending the drag.");
            page->_tabHoverSwitch.sourceWindowId = page->_WindowProperties.WindowId() + 1;
            page->_refreshTabDragLeakGuard();
            VERIFY_IS_TRUE(page->_tabDragLeakGuardTimer.IsEnabled());
            page->_endPaneDrag(false);
            VERIFY_IS_FALSE(page->_tabDragLeakGuardTimer.IsEnabled());
        });
    }

    // Detaching a whole multi-pane tree raises Detached for the parent panes
    // too, and those have no pane ID. That must not throw.
    void TabTests::DetachRootOfNestedTreeDoesNotThrow()
    {
        auto page = _commonSetup();

        _splitFocusedTab(page, SplitDirection::Right);
        _splitFocusedTab(page, SplitDirection::Down);
        _splitFocusedTab(page, SplitDirection::Right);

        TestOnUIThread([&]() {
            const auto tab = page->_GetTabImpl(page->_tabs.GetAt(0));
            VERIFY_ARE_EQUAL(4, tab->GetLeafPaneCount());
            VERIFY_IS_TRUE(tab->_rootPane != nullptr && !tab->_rootPane->_IsLeaf());

            const auto root = tab->DetachRoot();
            VERIFY_IS_NOT_NULL(root);

            auto leaves = 0;
            root->WalkTree([&](const auto& p) {
                if (p->_IsLeaf())
                {
                    leaves++;
                }
            });
            VERIFY_ARE_EQUAL(4, leaves, L"Every leaf survived the detach");
        });
    }

}
