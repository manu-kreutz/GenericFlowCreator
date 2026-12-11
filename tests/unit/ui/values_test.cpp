#include "contract_violation.hpp"

#include <gtest/gtest.h>

import std;
import gfc.ui;

namespace {

using gfc::ui::ChromeMetrics;
using gfc::ui::ChromeQuery;
using gfc::ui::ChromeRegion;
using gfc::ui::Color;
using gfc::ui::Rect;
using gfc::ui::Vec2;

/// Size of the window in the chrome tests.
constexpr Vec2 WINDOW{ .x = 800.0F, .y = 600.0F };

/// @brief The chrome region under a cursor in a normal (not maximised) window with default metrics.
/// @param[in] cursor  the cursor position relative to the window.
/// @return the region.
[[nodiscard]] ChromeRegion regionAt(Vec2 cursor)
{
    return gfc::ui::hitTest({ .window_size = WINDOW, .cursor = cursor, .over_interactive = false, .maximized = false }, {});
}

// --- Window chrome --------------------------------------------------------------------------------

TEST(Chrome, FindsCornersBordersCaptionAndClient)
{
    EXPECT_EQ(regionAt({ .x = 1.0F, .y = 1.0F }), ChromeRegion::TOP_LEFT);
    EXPECT_EQ(regionAt({ .x = 400.0F, .y = 1.0F }), ChromeRegion::TOP);
    EXPECT_EQ(regionAt({ .x = 799.0F, .y = 1.0F }), ChromeRegion::TOP_RIGHT);
    EXPECT_EQ(regionAt({ .x = 1.0F, .y = 300.0F }), ChromeRegion::LEFT);
    EXPECT_EQ(regionAt({ .x = 799.0F, .y = 300.0F }), ChromeRegion::RIGHT);
    EXPECT_EQ(regionAt({ .x = 1.0F, .y = 599.0F }), ChromeRegion::BOTTOM_LEFT);
    EXPECT_EQ(regionAt({ .x = 400.0F, .y = 599.0F }), ChromeRegion::BOTTOM);
    EXPECT_EQ(regionAt({ .x = 799.0F, .y = 599.0F }), ChromeRegion::BOTTOM_RIGHT);
    EXPECT_EQ(regionAt({ .x = 400.0F, .y = 20.0F }), ChromeRegion::CAPTION);
    EXPECT_EQ(regionAt({ .x = 400.0F, .y = 300.0F }), ChromeRegion::CLIENT);
    EXPECT_EQ(regionAt({ .x = -5.0F, .y = 300.0F }), ChromeRegion::CLIENT); // outside the window
}

TEST(Chrome, LeavesTitleBarControlsAndMaximisedBordersToTheClient)
{
    const ChromeQuery over_menu{ .window_size = WINDOW,
                                 .cursor = { .x = 400.0F, .y = 20.0F },
                                 .over_interactive = true,
                                 .maximized = false };
    EXPECT_EQ(gfc::ui::hitTest(over_menu, {}), ChromeRegion::CLIENT);

    const ChromeQuery maximized_corner{ .window_size = WINDOW,
                                        .cursor = { .x = 1.0F, .y = 1.0F },
                                        .over_interactive = false,
                                        .maximized = true };
    EXPECT_EQ(gfc::ui::hitTest(maximized_corner, {}), ChromeRegion::CAPTION);

    const ChromeQuery maximized_bottom{ .window_size = WINDOW,
                                        .cursor = { .x = 400.0F, .y = 599.0F },
                                        .over_interactive = false,
                                        .maximized = true };
    EXPECT_EQ(gfc::ui::hitTest(maximized_bottom, {}), ChromeRegion::CLIENT);

    const ChromeQuery negative_width{ .window_size = { .x = -1.0F, .y = 1.0F },
                                      .cursor = {},
                                      .over_interactive = false,
                                      .maximized = false };
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::ui::hitTest(negative_width, ChromeMetrics{})));
    const ChromeQuery negative_height{ .window_size = { .x = 1.0F, .y = -1.0F },
                                       .cursor = {},
                                       .over_interactive = false,
                                       .maximized = false };
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::ui::hitTest(negative_height, ChromeMetrics{})));
}

TEST(Chrome, KnowsWhichRegionsResize)
{
    EXPECT_FALSE(gfc::ui::isResize(ChromeRegion::CLIENT));
    EXPECT_FALSE(gfc::ui::isResize(ChromeRegion::CAPTION));
    EXPECT_TRUE(gfc::ui::isResize(ChromeRegion::BOTTOM_RIGHT));
    EXPECT_EQ(gfc::ui::edgesOf(ChromeRegion::TOP_LEFT), (gfc::ui::Edges{ .left = true, .right = false, .top = true, .bottom = false }));
}

TEST(Chrome, MovesTheEdgesOfItsBordersAndCorners)
{
    using gfc::ui::Edges;
    const std::array<std::pair<ChromeRegion, Edges>, 10> expected{ {
        { ChromeRegion::CLIENT, Edges{} },
        { ChromeRegion::CAPTION, Edges{} },
        { ChromeRegion::LEFT, Edges{ .left = true, .right = false, .top = false, .bottom = false } },
        { ChromeRegion::RIGHT, Edges{ .left = false, .right = true, .top = false, .bottom = false } },
        { ChromeRegion::TOP, Edges{ .left = false, .right = false, .top = true, .bottom = false } },
        { ChromeRegion::BOTTOM, Edges{ .left = false, .right = false, .top = false, .bottom = true } },
        { ChromeRegion::TOP_LEFT, Edges{ .left = true, .right = false, .top = true, .bottom = false } },
        { ChromeRegion::TOP_RIGHT, Edges{ .left = false, .right = true, .top = true, .bottom = false } },
        { ChromeRegion::BOTTOM_LEFT, Edges{ .left = true, .right = false, .top = false, .bottom = true } },
        { ChromeRegion::BOTTOM_RIGHT, Edges{ .left = false, .right = true, .top = false, .bottom = true } },
    } };

    for (const auto & [region, edges] : expected)
    {
        EXPECT_EQ(gfc::ui::edgesOf(region), edges) << static_cast<int>(region);
    }
}

TEST(Chrome, MovesAndResizesTheWindowButNotBelowTheMinimum)
{
    const Rect start = Rect::fromCorners({ .x = 100.0F, .y = 100.0F }, { .x = 500.0F, .y = 400.0F });
    const Vec2 min_size{ .x = 200.0F, .y = 150.0F };
    const Vec2 delta{ .x = 50.0F, .y = 30.0F };

    EXPECT_EQ(gfc::ui::dragWindow(start, ChromeRegion::CLIENT, delta, min_size), start);
    EXPECT_EQ(gfc::ui::dragWindow(start, ChromeRegion::CAPTION, delta, min_size), start.translated(delta));
    EXPECT_EQ(gfc::ui::dragWindow(start, ChromeRegion::BOTTOM_RIGHT, delta, min_size),
              Rect::fromCorners({ .x = 100.0F, .y = 100.0F }, { .x = 550.0F, .y = 430.0F }));
    EXPECT_EQ(gfc::ui::dragWindow(start, ChromeRegion::TOP_LEFT, delta, min_size),
              Rect::fromCorners({ .x = 150.0F, .y = 130.0F }, { .x = 500.0F, .y = 400.0F }));

    const Vec2 far{ .x = 1000.0F, .y = 1000.0F };
    EXPECT_EQ(gfc::ui::dragWindow(start, ChromeRegion::TOP_LEFT, far, min_size).size(), min_size);
    EXPECT_EQ(gfc::ui::dragWindow(start, ChromeRegion::BOTTOM_RIGHT, far * -1.0F, min_size).size(), min_size);
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::ui::dragWindow(start, ChromeRegion::LEFT, delta, { .x = 1000.0F, .y = 0.0F })));
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::ui::dragWindow(start, ChromeRegion::TOP, delta, { .x = 0.0F, .y = 1000.0F })));
}

// --- Colours, geometry, drawing -------------------------------------------------------------------

TEST(Color, MixesAndChangesOpacity)
{
    const Color black{ .r = 0, .g = 0, .b = 0, .a = 255 };
    const Color white{ .r = 255, .g = 255, .b = 255, .a = 255 };

    EXPECT_EQ(gfc::ui::mix(black, white, 0.5F), (Color{ .r = 128, .g = 128, .b = 128, .a = 255 }));
    EXPECT_EQ(gfc::ui::mix(black, white, 2.0F), white);
    EXPECT_EQ(white.withAlpha(0.0F).a, 0);
    EXPECT_EQ(white.withAlpha(-1.0F).a, 0);
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::ui::mix(black, white, std::numeric_limits<float>::quiet_NaN())));
}

TEST(Color, ParsesHexColours)
{
    EXPECT_EQ(gfc::ui::parseColor("#0d1117"), (Color{ .r = 0x0d, .g = 0x11, .b = 0x17, .a = 255 }));
    EXPECT_EQ(gfc::ui::parseColor("#FFFFFF80"), (Color{ .r = 255, .g = 255, .b = 255, .a = 0x80 }));
    EXPECT_EQ(gfc::ui::parseColor("0d1117"), std::nullopt);
    EXPECT_EQ(gfc::ui::parseColor("#0d11zz"), std::nullopt);
    EXPECT_EQ(gfc::ui::parseColor("#123"), std::nullopt);
    EXPECT_EQ(gfc::ui::parseColor("#0a0B0c"), (Color{ .r = 0x0a, .g = 0x0b, .b = 0x0c, .a = 255 }));
    EXPECT_EQ(gfc::ui::parseColor("#0d110z"), std::nullopt); // a bad second digit
    EXPECT_EQ(gfc::ui::parseColor("#0d11G0"), std::nullopt); // past 'F'
    EXPECT_EQ(gfc::ui::parseColor("#0d11/0"), std::nullopt); // before '0'
}

TEST(Theme, HasTwoDistinctPalettes)
{
    EXPECT_NE(gfc::ui::palette(gfc::ui::ThemeKind::DARK), gfc::ui::palette(gfc::ui::ThemeKind::LIGHT));
    EXPECT_EQ(gfc::ui::toString(gfc::ui::ThemeKind::DARK), "Dark");
    EXPECT_EQ(gfc::ui::toString(gfc::ui::ThemeKind::LIGHT), "Light");
}

TEST(Geometry, KnowsWhenAnExtentHasNothingToDraw)
{
    using gfc::ui::Extent;
    EXPECT_FALSE((Extent{ .width = 800, .height = 600 }.empty()));
    EXPECT_TRUE((Extent{ .width = 0, .height = 600 }.empty())); // e.g. a minimised window
    EXPECT_TRUE((Extent{ .width = 800, .height = 0 }.empty()));
    EXPECT_TRUE((Extent{ .width = -1, .height = -1 }.empty()));
}

TEST(Geometry, ComputesVectorsAndRectangles)
{
    const Vec2 vector{ .x = 3.0F, .y = 4.0F };
    EXPECT_FLOAT_EQ(gfc::ui::length(vector), 5.0F);
    EXPECT_FLOAT_EQ(gfc::ui::lengthSquared(vector), 25.0F);
    EXPECT_EQ(vector / 2.0F, (Vec2{ .x = 1.5F, .y = 2.0F }));
    EXPECT_EQ(gfc::ui::lerp({}, vector, 0.5F), (Vec2{ .x = 1.5F, .y = 2.0F }));
    EXPECT_FALSE(gfc::ui::isFinite(Vec2{ .x = std::numeric_limits<float>::infinity(), .y = 0.0F }));
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(vector / 0.0F));

    EXPECT_FALSE(gfc::ui::isFinite(Vec2{ .x = 0.0F, .y = std::numeric_limits<float>::quiet_NaN() }));

    const Rect rect = Rect::fromCorners({ .x = 10.0F, .y = 10.0F }, { .x = 0.0F, .y = 0.0F }); // corners in any order
    EXPECT_EQ(rect.min, Vec2{});
    EXPECT_TRUE(gfc::ui::isFinite(rect));
    EXPECT_FALSE(gfc::ui::isFinite(Rect::fromCorners({}, { .x = 0.0F, .y = std::numeric_limits<float>::infinity() })));
    EXPECT_FALSE(gfc::ui::isFinite(Rect{ .min = { .x = std::numeric_limits<float>::quiet_NaN(), .y = 0.0F }, .max = {} }));
    EXPECT_TRUE(rect.contains({ .x = 10.0F, .y = 10.0F }));
    // A point just outside each side, and a rectangle beyond each side.
    for (const Vec2 outside :
         { Vec2{ .x = -0.1F, .y = 5.0F }, Vec2{ .x = 10.1F, .y = 5.0F }, Vec2{ .x = 5.0F, .y = -0.1F }, Vec2{ .x = 5.0F, .y = 10.1F } })
    {
        EXPECT_FALSE(rect.contains(outside)) << outside.x << ", " << outside.y;
        EXPECT_FALSE(rect.overlaps(Rect::fromSize(outside + ((outside - rect.center()) * 0.5F), { .x = 0.5F, .y = 0.5F })))
            << outside.x << ", " << outside.y;
    }
    EXPECT_TRUE(rect.overlaps(Rect::fromCorners({ .x = 5.0F, .y = 5.0F }, { .x = 20.0F, .y = 20.0F })));
    EXPECT_EQ(rect.expanded(1.0F), Rect::fromCorners({ .x = -1.0F, .y = -1.0F }, { .x = 11.0F, .y = 11.0F }));
    EXPECT_EQ(gfc::ui::unite(rect, Rect::fromCorners({ .x = 20.0F, .y = 20.0F }, { .x = 30.0F, .y = 30.0F })),
              Rect::fromCorners({}, { .x = 30.0F, .y = 30.0F }));
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(Rect::fromSize({}, { .x = -1.0F, .y = 0.0F })));
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(Rect::fromSize({}, { .x = 0.0F, .y = -1.0F })));
}

TEST(DrawList, RecordsCommandsAndBalancedClips)
{
    gfc::ui::DrawList list;
    const Rect area = Rect::fromSize({}, { .x = 10.0F, .y = 10.0F });

    list.pushClip(area);
    list.line({}, { .x = 1.0F, .y = 1.0F }, { .color = {}, .thickness = 1.0F });
    EXPECT_EQ(list.clipDepth(), 1U);
    list.popClip();

    EXPECT_EQ(list.commands().size(), 3U);
    EXPECT_EQ(list.clipDepth(), 0U);
    EXPECT_CONTRACT_VIOLATION(list.popClip());
    EXPECT_CONTRACT_VIOLATION(list.line({}, {}, { .color = {}, .thickness = 0.0F }));

    list.clear();
    EXPECT_TRUE(list.commands().empty());
}

TEST(Event, NamesEveryEvent)
{
    EXPECT_EQ(gfc::ui::eventName(gfc::ui::FilesDropped{}), "FilesDropped");
    EXPECT_EQ(gfc::ui::eventName(gfc::ui::WindowCloseRequested{}), "WindowCloseRequested");
}

} // namespace
