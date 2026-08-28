// Copyright (c) Microsoft Corporation.
// Licensed under the MIT license.

#include "precomp.h"

#include <winrt/Microsoft.Terminal.Settings.Model.h>

#include "../TerminalApp/PaneDropZone.h"

using namespace WEX::Logging;
using namespace WEX::TestExecution;
using namespace WEX::Common;
using namespace winrt::Windows::Foundation;
using namespace winrt::Microsoft::Terminal::Settings::Model;

namespace TerminalAppUnitTests
{
    class PaneDropZoneTests
    {
        BEGIN_TEST_CLASS(PaneDropZoneTests)
        END_TEST_CLASS()

        TEST_METHOD(EdgeZones);
        TEST_METHOD(CenterDeadZone);
        TEST_METHOD(Corners);
        TEST_METHOD(ZoneBoundaries);
        TEST_METHOD(OutsideAndDegenerateBounds);

    private:
        // A 400x200 pane at (100, 50). Its edge zones are 100 wide and 50 tall:
        //   left:   x < 200      right:  x > 400
        //   top:    y < 100      bottom: y > 200
        static constexpr Rect _bounds{ 100.0f, 50.0f, 400.0f, 200.0f };

        static void _verifyZone(const Rect& bounds,
                                const float x,
                                const float y,
                                const std::optional<SplitDirection> expected)
        {
            const auto actual = ::TerminalApp::PaneDropZoneForPoint(bounds, Point{ x, y });
            NoThrowString message;
            message.Format(L"at (%f, %f)", x, y);
            VERIFY_ARE_EQUAL(expected.has_value(), actual.has_value(), message);
            if (expected.has_value() && actual.has_value())
            {
                VERIFY_ARE_EQUAL(static_cast<int32_t>(expected.value()), static_cast<int32_t>(actual.value()), message);
            }
        }
    };

    void PaneDropZoneTests::EdgeZones()
    {
        Log::Comment(L"The outer quarter of each edge maps to that edge's direction");
        _verifyZone(_bounds, 150.0f, 150.0f, SplitDirection::Left);
        _verifyZone(_bounds, 450.0f, 150.0f, SplitDirection::Right);
        _verifyZone(_bounds, 300.0f, 70.0f, SplitDirection::Up);
        _verifyZone(_bounds, 300.0f, 230.0f, SplitDirection::Down);

        Log::Comment(L"The very edges of the pane are still in their zone");
        _verifyZone(_bounds, 100.0f, 150.0f, SplitDirection::Left);
        _verifyZone(_bounds, 500.0f, 150.0f, SplitDirection::Right);
        _verifyZone(_bounds, 300.0f, 50.0f, SplitDirection::Up);
        _verifyZone(_bounds, 300.0f, 250.0f, SplitDirection::Down);
    }

    void PaneDropZoneTests::CenterDeadZone()
    {
        Log::Comment(L"The center half of the pane, in both axes, is a dead zone");
        _verifyZone(_bounds, 300.0f, 150.0f, std::nullopt);
        _verifyZone(_bounds, 250.0f, 120.0f, std::nullopt);
        _verifyZone(_bounds, 350.0f, 180.0f, std::nullopt);
    }

    void PaneDropZoneTests::Corners()
    {
        Log::Comment(L"At a corner, the nearest edge wins");
        // 10px from the left is 2.5% of the width; 10px from the top is 5% of
        // the height, so the left edge is the nearer one.
        _verifyZone(_bounds, 110.0f, 60.0f, SplitDirection::Left);
        // 90px from the left is 22.5% of the width, 5px from the top is 2.5% of
        // the height, so now the top edge is nearer.
        _verifyZone(_bounds, 190.0f, 55.0f, SplitDirection::Up);

        Log::Comment(L"The other three corners behave the same way");
        _verifyZone(_bounds, 490.0f, 60.0f, SplitDirection::Right);
        _verifyZone(_bounds, 410.0f, 55.0f, SplitDirection::Up);
        _verifyZone(_bounds, 110.0f, 240.0f, SplitDirection::Left);
        _verifyZone(_bounds, 190.0f, 245.0f, SplitDirection::Down);
        _verifyZone(_bounds, 490.0f, 240.0f, SplitDirection::Right);
        _verifyZone(_bounds, 410.0f, 245.0f, SplitDirection::Down);

        Log::Comment(L"An exact diagonal tie resolves to the horizontal direction");
        // 10% of the way in from both the left (40px) and the top (20px).
        _verifyZone(_bounds, 140.0f, 70.0f, SplitDirection::Left);

        Log::Comment(L"Distance is relative to the pane, so a wide pane's corners still split evenly");
        constexpr Rect wide{ 0.0f, 0.0f, 1000.0f, 200.0f };
        // 10% in from the left, 22.5% down from the top.
        _verifyZone(wide, 100.0f, 45.0f, SplitDirection::Left);
        // 22.5% in from the left, 10% down from the top.
        _verifyZone(wide, 225.0f, 20.0f, SplitDirection::Up);
    }

    void PaneDropZoneTests::ZoneBoundaries()
    {
        Log::Comment(L"The inner boundary of an edge zone is exclusive");
        _verifyZone(_bounds, 199.0f, 150.0f, SplitDirection::Left);
        _verifyZone(_bounds, 200.0f, 150.0f, std::nullopt);
        _verifyZone(_bounds, 401.0f, 150.0f, SplitDirection::Right);
        _verifyZone(_bounds, 400.0f, 150.0f, std::nullopt);
        _verifyZone(_bounds, 300.0f, 99.0f, SplitDirection::Up);
        _verifyZone(_bounds, 300.0f, 100.0f, std::nullopt);
        _verifyZone(_bounds, 300.0f, 201.0f, SplitDirection::Down);
        _verifyZone(_bounds, 300.0f, 200.0f, std::nullopt);

        Log::Comment(L"The corner of the dead zone is also dead");
        _verifyZone(_bounds, 200.0f, 100.0f, std::nullopt);
        _verifyZone(_bounds, 400.0f, 200.0f, std::nullopt);
    }

    void PaneDropZoneTests::OutsideAndDegenerateBounds()
    {
        Log::Comment(L"Points outside of the pane don't have a zone");
        _verifyZone(_bounds, 99.0f, 150.0f, std::nullopt);
        _verifyZone(_bounds, 501.0f, 150.0f, std::nullopt);
        _verifyZone(_bounds, 300.0f, 49.0f, std::nullopt);
        _verifyZone(_bounds, 300.0f, 251.0f, std::nullopt);

        Log::Comment(L"A pane without any area doesn't have a zone");
        _verifyZone(Rect{ 100.0f, 50.0f, 0.0f, 200.0f }, 100.0f, 150.0f, std::nullopt);
        _verifyZone(Rect{ 100.0f, 50.0f, 400.0f, 0.0f }, 150.0f, 50.0f, std::nullopt);
    }
}
