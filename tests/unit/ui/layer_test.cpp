#include "contract_violation.hpp"

#include <gtest/gtest.h>

import std;
import gfc.ui;

namespace {

using gfc::ui::AnyLayer;
using gfc::ui::AppContext;
using gfc::ui::Application;
using gfc::ui::ChromeRegion;
using gfc::ui::Event;
using gfc::ui::LayerId;
using gfc::ui::LayerStack;
using gfc::ui::ThemeKind;
using gfc::ui::Timestep;
using gfc::ui::WindowRef;

/// The hook calls of all layers of a test, in order, e.g. "base:ui".
using Journal = std::vector<std::string>;

/// A window that records the calls it receives.
struct FakeWindow
{
    bool maximized_state{};          ///< Answer of maximized().
    int minimized{};                 ///< Calls of minimize().
    std::vector<ChromeRegion> drags; ///< Regions passed to beginDrag().
    std::string title;               ///< Last title passed to setTitle().

    /// @brief The fake always draws its own title bar.
    /// @return true.
    [[nodiscard]] static bool customTitleBar() noexcept
    {
        return true;
    }

    /// @brief Reports the maximised state.
    /// @return maximized_state.
    [[nodiscard]] bool maximized() const noexcept
    {
        return maximized_state;
    }

    /// @brief Counts the call.
    void minimize() noexcept
    {
        ++minimized;
    }

    /// @brief Flips the maximised state.
    void toggleMaximize() noexcept
    {
        maximized_state = !maximized_state;
    }

    /// @brief Records the region.
    /// @param[in] region  the dragged region.
    void beginDrag(ChromeRegion region)
    {
        drags.push_back(region);
    }

    /// @brief Records the title.
    /// @param[in] text  the title.
    void setTitle(std::string_view text)
    {
        title = text;
    }
};

static_assert(gfc::ui::WindowControls<FakeWindow>);

/// A layer that offers every hook and writes each call into a journal.
class RecordingLayer
{
public:
    /// @brief Creates the layer.
    /// @param[in]     name     its name, used as prefix in the journal.
    /// @param[in,out] journal  the journal; must outlive the layer.
    /// @param[in]     handles  whether onEvent reports events as handled.
    RecordingLayer(std::string name, Journal & journal, bool handles = false) :
        _name(std::move(name)),
        _journal(journal),
        _handles(handles)
    {}

    /// @brief Records the call.
    /// @param[in,out] context  the application services (unused).
    void onAttach([[maybe_unused]] AppContext & context)
    {
        record("attach");
    }

    /// @brief Records the call.
    void onDetach()
    {
        record("detach");
    }

    /// @brief Records the call.
    /// @param[in]     event    the event (unused).
    /// @param[in,out] context  the application services (unused).
    /// @return whether this layer handles events.
    [[nodiscard]] bool onEvent([[maybe_unused]] const Event & event, [[maybe_unused]] AppContext & context)
    {
        record("event");
        return _handles;
    }

    /// @brief Records the call.
    /// @param[in] step  the time since the previous frame (unused).
    void onUpdate([[maybe_unused]] Timestep step)
    {
        record("update");
    }

    /// @brief Records the call.
    /// @param[in,out] context  the application services (unused).
    void onUi([[maybe_unused]] AppContext & context)
    {
        record("ui");
    }

    /// @brief The layer's name.
    /// @return the name given at construction.
    [[nodiscard]] std::string_view name() const noexcept
    {
        return _name;
    }

private:
    /// @brief Appends "<name>:<hook>" to the journal.
    /// @param[in] hook  the called hook.
    void record(std::string_view hook)
    {
        _journal.get().push_back(std::format("{}:{}", _name, hook));
    }

    std::string _name;                        ///< Name and journal prefix.
    std::reference_wrapper<Journal> _journal; ///< The journal.
    bool _handles;                            ///< Result of onEvent.
};

static_assert(gfc::ui::Layer<RecordingLayer>);
static_assert(gfc::ui::HandlesEvents<RecordingLayer> && gfc::ui::DrawsUi<RecordingLayer>);

/// A layer that only draws, and counts how often.
struct UiOnlyLayer
{
    int drawn{}; ///< Calls of onUi.

    /// @brief Counts the call.
    /// @param[in,out] context  the application services (unused).
    void onUi([[maybe_unused]] AppContext & context) noexcept
    {
        ++drawn;
    }

    /// @brief The layer's name.
    /// @return "ui only".
    [[nodiscard]] static std::string_view name() noexcept
    {
        return "ui only";
    }
};

static_assert(gfc::ui::Layer<UiOnlyLayer>);
static_assert(!gfc::ui::HandlesEvents<UiOnlyLayer> && !gfc::ui::Updates<UiOnlyLayer>);

/// A type with a name but no hook is no layer.
struct NoHooks
{
    /// @brief A name.
    /// @return "none".
    [[nodiscard]] static std::string_view name() noexcept
    {
        return "none";
    }
};

static_assert(!gfc::ui::Layer<NoHooks>);
static_assert(!gfc::ui::Layer<RecordingLayer &>, "a layer is an object type, not a reference");

/// A backend that delivers scripted events and records frames and themes.
class FakeBackend
{
public:
    std::vector<Event> events;     ///< Events of the next pollEvents call.
    bool drawable{ true };         ///< Result of beginFrame.
    int frames{};                  ///< Completed frames (endFrame calls).
    std::vector<ThemeKind> themes; ///< Themes passed to applyTheme.
    FakeWindow window;             ///< The window.

    /// @brief Hands out the scripted events once.
    /// @return the events.
    [[nodiscard]] std::vector<Event> pollEvents()
    {
        return std::exchange(events, {});
    }

    /// @brief Starts a frame.
    /// @return drawable.
    [[nodiscard]] bool beginFrame() const noexcept
    {
        return drawable;
    }

    /// @brief Counts a completed frame.
    /// @param[in] clear  the background colour (unused).
    void endFrame([[maybe_unused]] gfc::ui::Color clear) noexcept
    {
        ++frames;
    }

    /// @brief Records the theme.
    /// @param[in] theme  the theme.
    void applyTheme(ThemeKind theme)
    {
        themes.push_back(theme);
    }

    /// @brief The window.
    /// @return the fake window.
    [[nodiscard]] FakeWindow & controls() noexcept
    {
        return window;
    }

    /// @brief A clock that advances 20 ms per call, so every frame lasts 20 ms.
    /// @return the next time point.
    [[nodiscard]] std::chrono::steady_clock::time_point clock() const noexcept
    {
        _now += std::chrono::milliseconds{ 20 };
        return _now;
    }

private:
    mutable std::chrono::steady_clock::time_point _now; ///< The fake time.
};

static_assert(gfc::ui::Backend<FakeBackend>);

// --- WindowRef ------------------------------------------------------------------------------------

TEST(WindowRef, ForwardsAllCallsToTheWindow)
{
    FakeWindow window;
    WindowRef handle{ window };
    handle.minimize();
    handle.toggleMaximize();
    handle.beginDrag(ChromeRegion::CAPTION);
    handle.setTitle("flow");
    EXPECT_TRUE(handle.customTitleBar());
    EXPECT_TRUE(handle.maximized());
    EXPECT_EQ(window.minimized, 1);
    EXPECT_EQ(window.drags, std::vector{ ChromeRegion::CAPTION });
    EXPECT_EQ(window.title, "flow");
}

TEST(WindowRef, CopiesReferToTheSameWindow)
{
    FakeWindow window;
    const WindowRef first{ window };
    WindowRef copy = first;
    copy.toggleMaximize();
    EXPECT_TRUE(first.maximized());
}

// --- AppContext and FrameTimer --------------------------------------------------------------------

TEST(AppContext, AppliesAThemeSwitchOnlyWhenTaken)
{
    FakeWindow window;
    AppContext context{ WindowRef{ window }, ThemeKind::DARK };
    EXPECT_FALSE(context.takeThemeChange().has_value());
    context.setTheme(ThemeKind::LIGHT);
    EXPECT_EQ(context.theme(), ThemeKind::LIGHT) << "the requested theme is reported at once";
    EXPECT_EQ(context.takeThemeChange(), ThemeKind::LIGHT);
    EXPECT_FALSE(context.takeThemeChange().has_value());
    EXPECT_EQ(context.theme(), ThemeKind::LIGHT);
}

TEST(AppContext, RemembersACloseRequest)
{
    FakeWindow window;
    AppContext context{ WindowRef{ window }, ThemeKind::DARK };
    EXPECT_FALSE(context.closeRequested());
    context.requestClose();
    EXPECT_TRUE(context.closeRequested());
}

TEST(FrameTimer, StartsWithTheFirstFrameAndSmoothsTheNext)
{
    gfc::ui::FrameTimer timer;
    EXPECT_FLOAT_EQ(timer.framesPerSecond(), 0.0F);
    timer.tick(Timestep{ 0.0F });
    EXPECT_FLOAT_EQ(timer.framesPerSecond(), 0.0F) << "frames without duration are ignored";
    timer.tick(Timestep{ 0.01F });
    EXPECT_FLOAT_EQ(timer.framesPerSecond(), 100.0F);
    timer.tick(Timestep{ 0.02F });
    // (1 − 0.05) · 100 + 0.05 · 50
    EXPECT_FLOAT_EQ(timer.framesPerSecond(), 97.5F);
}

// --- AnyLayer -------------------------------------------------------------------------------------

TEST(AnyLayer, CallsOnlyTheHooksTheLayerOffers)
{
    FakeWindow window;
    AppContext context{ WindowRef{ window }, ThemeKind::DARK };
    AnyLayer layer{ UiOnlyLayer{} };
    layer.attach(context);
    layer.update(Timestep{ 0.1F });
    layer.detach();
    EXPECT_FALSE(layer.handle(gfc::ui::WindowCloseRequested{}, context)) << "no onEvent means not handled";
    layer.drawUi(context);
    EXPECT_EQ(layer.get<UiOnlyLayer>().drawn, 1);
    EXPECT_EQ(layer.name(), "ui only");
}

TEST(AnyLayer, KnowsTheTypeOfItsLayer)
{
    Journal journal;
    AnyLayer layer{ std::in_place_type<RecordingLayer>, "a", journal };
    EXPECT_TRUE(layer.holds<RecordingLayer>());
    EXPECT_FALSE(layer.holds<UiOnlyLayer>());
    EXPECT_EQ(layer.get<RecordingLayer>().name(), "a");
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(layer.get<UiOnlyLayer>()));
}

TEST(AnyLayer, KeepsTheLayerInPlaceWhenMoved)
{
    AnyLayer first{ UiOnlyLayer{} };
    const UiOnlyLayer * const address = &first.get<UiOnlyLayer>();
    AnyLayer second = std::move(first);
    EXPECT_EQ(&second.get<UiOnlyLayer>(), address);
    EXPECT_FALSE(first.hasValue());            // NOLINT(bugprone-use-after-move,hicpp-invalid-access-moved): tested on purpose
    EXPECT_CONTRACT_VIOLATION(first.detach()); // NOLINT(bugprone-use-after-move,hicpp-invalid-access-moved)
}

// --- LayerStack -----------------------------------------------------------------------------------

/// @brief Lists the names of a stack's layers from the bottom up.
/// @param[in,out] stack  the stack.
/// @return the names in drawing order.
std::vector<std::string> names(LayerStack & stack)
{
    return stack.bottomUp()
           | std::views::transform(
               [](const AnyLayer & layer)
               {
                   return std::string{ layer.name() };
               })
           | std::ranges::to<std::vector>();
}

TEST(LayerStack, KeepsOverlaysAboveLayers)
{
    Journal journal;
    LayerStack stack;
    static_cast<void>(stack.pushOverlay(AnyLayer{ std::in_place_type<RecordingLayer>, "overlay", journal }));
    static_cast<void>(stack.pushLayer(AnyLayer{ std::in_place_type<RecordingLayer>, "first", journal }));
    static_cast<void>(stack.pushLayer(AnyLayer{ std::in_place_type<RecordingLayer>, "second", journal }));
    EXPECT_EQ(names(stack), (std::vector<std::string>{ "first", "second", "overlay" }));
    EXPECT_EQ(stack.size(), 3U);
    EXPECT_EQ(stack.layerCount(), 2U);
}

TEST(LayerStack, DispatchesFromTheTopUntilALayerHandles)
{
    Journal journal;
    FakeWindow window;
    AppContext context{ WindowRef{ window }, ThemeKind::DARK };
    LayerStack stack;
    static_cast<void>(stack.pushLayer(AnyLayer{ std::in_place_type<RecordingLayer>, "bottom", journal }));
    static_cast<void>(stack.pushLayer(AnyLayer{ std::in_place_type<RecordingLayer>, "handler", journal, true }));
    static_cast<void>(stack.pushOverlay(AnyLayer{ std::in_place_type<RecordingLayer>, "top", journal }));
    EXPECT_TRUE(stack.dispatch(gfc::ui::WindowFocusChanged{}, context));
    EXPECT_EQ(journal, (Journal{ "top:event", "handler:event" }));
}

TEST(LayerStack, RemovesLayersByIdAndNeverReusesIds)
{
    Journal journal;
    LayerStack stack;
    const LayerId layer = stack.pushLayer(AnyLayer{ std::in_place_type<RecordingLayer>, "layer", journal });
    const LayerId overlay = stack.pushOverlay(AnyLayer{ std::in_place_type<RecordingLayer>, "overlay", journal });
    const std::optional<AnyLayer> removed = stack.remove(layer);
    ASSERT_TRUE(removed.has_value());
    EXPECT_EQ(removed->name(), "layer");
    EXPECT_FALSE(stack.contains(layer));
    EXPECT_EQ(stack.layerCount(), 0U) << "the overlay stays an overlay";
    EXPECT_FALSE(stack.remove(layer).has_value());
    const LayerId next = stack.pushLayer(AnyLayer{ std::in_place_type<RecordingLayer>, "next", journal });
    EXPECT_NE(next, layer);
    EXPECT_NE(next, overlay);
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(stack.at(layer)));
}

TEST(LayerStack, PopsFromTheTop)
{
    Journal journal;
    LayerStack stack;
    static_cast<void>(stack.pushLayer(AnyLayer{ std::in_place_type<RecordingLayer>, "layer", journal }));
    static_cast<void>(stack.pushOverlay(AnyLayer{ std::in_place_type<RecordingLayer>, "overlay", journal }));
    EXPECT_EQ(stack.popTop()->name(), "overlay");
    EXPECT_EQ(stack.layerCount(), 1U);
    EXPECT_EQ(stack.popTop()->name(), "layer");
    EXPECT_EQ(stack.layerCount(), 0U);
    EXPECT_FALSE(stack.popTop().has_value());
}

TEST(LayerStack, RejectsAnEmptyLayer)
{
    LayerStack stack;
    AnyLayer layer{ UiOnlyLayer{} };
    AnyLayer taken = std::move(layer);
    // NOLINTNEXTLINE(bugprone-use-after-move,hicpp-invalid-access-moved): an empty layer is tested on purpose
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(stack.pushLayer(std::move(layer))));
}

// --- Application ----------------------------------------------------------------------------------

TEST(Application, AttachesUpdatesAndDrawsLayersBottomUp)
{
    Journal journal;
    FakeBackend backend;
    {
        Application application{ backend };
        static_cast<void>(application.emplaceOverlay<RecordingLayer>("top", journal));
        static_cast<void>(application.emplaceLayer<RecordingLayer>("base", journal));
        EXPECT_TRUE(application.frame());
    }
    const Journal expected{ "top:attach", "base:attach", "base:update", "top:update", "base:ui", "top:ui", "top:detach", "base:detach" };
    EXPECT_EQ(journal, expected);
    EXPECT_EQ(backend.frames, 1);
}

TEST(Application, RejectsAnEmptyLayer)
{
    FakeBackend backend;
    Application application{ backend };
    AnyLayer layer{ UiOnlyLayer{} };
    AnyLayer taken = std::move(layer);
    // NOLINTNEXTLINE(bugprone-use-after-move,hicpp-invalid-access-moved): an empty layer is tested on purpose
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(application.pushLayer(std::move(layer))));
    EXPECT_EQ(application.layers().size(), 0U);
}

TEST(Application, EndsOnAnUnhandledCloseRequest)
{
    FakeBackend backend;
    Application application{ backend };
    static_cast<void>(application.emplaceLayer<UiOnlyLayer>());
    backend.events.emplace_back(gfc::ui::WindowCloseRequested{});
    EXPECT_FALSE(application.frame());
}

TEST(Application, KeepsRunningWhenALayerHandlesTheCloseRequest)
{
    Journal journal;
    FakeBackend backend;
    Application application{ backend };
    static_cast<void>(application.emplaceLayer<RecordingLayer>("guard", journal, true));
    backend.events.emplace_back(gfc::ui::WindowCloseRequested{});
    EXPECT_TRUE(application.frame());
}

TEST(Application, SkipsDrawingWhileTheWindowCannotBeDrawn)
{
    FakeBackend backend;
    Application application{ backend };
    const UiOnlyLayer & layer = application.emplaceLayer<UiOnlyLayer>();
    backend.drawable = false;
    EXPECT_TRUE(application.frame());
    EXPECT_EQ(layer.drawn, 0);
    EXPECT_EQ(backend.frames, 0);
}

TEST(Application, SwitchesTheThemeAfterTheFrame)
{
    FakeBackend backend;
    Application application{ backend, ThemeKind::DARK };
    application.context().setTheme(ThemeKind::LIGHT);
    EXPECT_TRUE(application.frame());
    EXPECT_EQ(backend.themes, (std::vector{ ThemeKind::DARK, ThemeKind::LIGHT }));
}

TEST(Application, MeasuresTheFrameRate)
{
    FakeBackend backend;
    Application application{ backend };
    static_cast<void>(application.frame());
    static_cast<void>(application.frame());
    // The fake clock advances 20 ms per frame: 1 / 0.02 s = 50 frames per second.
    EXPECT_NEAR(application.context().framesPerSecond(), 50.0F, 0.01F);
}

TEST(Application, ExposesItsWindowToLayers)
{
    FakeBackend backend;
    Application application{ backend };
    application.context().window().setTitle("flow");
    EXPECT_EQ(backend.window.title, "flow");
}

} // namespace
