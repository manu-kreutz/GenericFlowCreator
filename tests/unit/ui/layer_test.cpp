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
using gfc::ui::FrameClock;
using gfc::ui::FrameScheduler;
using gfc::ui::FrameWait;
using gfc::ui::GraphicsRecovery;
using gfc::ui::LayerId;
using gfc::ui::LayerStack;
using gfc::ui::ThemeKind;
using gfc::ui::Timestep;
using gfc::ui::Window;
using gfc::ui::WindowState;

/// The hook calls of all layers of a test, in order, e.g. "base:ui".
using Journal = std::vector<std::string>;

/// A journal shared by a test and its layers; the test reads it after the layers are destroyed.
using SharedJournal = std::shared_ptr<Journal>;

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
    /// @param[in]     journal  the journal, shared with the test.
    /// @param[in]     handles  whether onEvent reports events as handled.
    RecordingLayer(std::string name, SharedJournal journal, bool handles = false) :
        _name(std::move(name)),
        _journal(std::move(journal)),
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
        _journal->push_back(std::format("{}:{}", _name, hook));
    }

    std::string _name;      ///< Name and journal prefix.
    SharedJournal _journal; ///< The journal.
    bool _handles;          ///< Result of onEvent.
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

/// A layer that closes the application after a number of frames and may ask for redraws.
struct ClosingLayer
{
    int frames_left{}; ///< Frames to draw before closing.
    bool redraw{};     ///< Whether every frame asks for another one.

    /// @brief Counts down, asks for a redraw if wanted and closes after the last frame.
    /// @param[in,out] context  the application services.
    void onUi(AppContext & context) noexcept
    {
        if (redraw)
        {
            context.requestRedraw();
        }
        if (--frames_left <= 0)
        {
            context.requestClose();
        }
    }

    /// @brief The layer's name.
    /// @return "closing".
    [[nodiscard]] static std::string_view name() noexcept
    {
        return "closing";
    }
};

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
    bool input{};                  ///< Result of the next takeInput call.
    FrameWait toolkit;             ///< Result of nextFrameIn: when the UI toolkit needs a frame.
    std::vector<FrameWait> waits;  ///< Waits passed to waitEvents, in order.
    bool drawable{ true };         ///< Result of beginFrame.
    int frames{};                  ///< Completed frames (endFrame calls).
    std::vector<ThemeKind> themes; ///< Themes passed to applyTheme.
    FakeWindow window;             ///< The window.
    int losses{};                  ///< How many of the next frames lose the graphics device.
    int refusals{};                ///< How many of the next attempts to replace the device fail.
    int attempts{};                ///< Calls of restoreGraphics.
    bool lost{};                   ///< Result of graphicsLost.

    /// @brief Hands out the scripted events once.
    /// @return the events.
    [[nodiscard]] std::vector<Event> pollEvents()
    {
        return std::exchange(events, {});
    }

    /// @brief Records the wait instead of sleeping.
    /// @param[in] wait  how long the main loop would sleep.
    void waitEvents(FrameWait wait)
    {
        waits.push_back(wait);
    }

    /// @brief Hands out the scripted input flag once.
    /// @return input.
    [[nodiscard]] bool takeInput() noexcept
    {
        return std::exchange(input, false);
    }

    /// @brief When the UI toolkit needs the next frame.
    /// @return toolkit.
    [[nodiscard]] FrameWait nextFrameIn() const noexcept
    {
        return toolkit;
    }

    /// @brief Starts a frame.
    /// @return drawable.
    [[nodiscard]] bool beginFrame() const noexcept
    {
        return drawable;
    }

    /// @brief Counts a completed frame, or loses the graphics device.
    /// @param[in] clear  the background colour (unused).
    void endFrame([[maybe_unused]] gfc::ui::Color clear) noexcept
    {
        if (losses > 0)
        {
            --losses;
            lost = true;
            return;
        }
        ++frames;
    }

    /// @brief Tells whether the graphics device is lost.
    /// @return lost.
    [[nodiscard]] bool graphicsLost() const noexcept
    {
        return lost;
    }

    /// @brief Replaces the graphics device unless the attempt is to fail.
    /// @return an empty value, or "no device".
    [[nodiscard]] std::expected<void, std::string> restoreGraphics()
    {
        ++attempts;
        if (refusals > 0)
        {
            --refusals;
            return std::unexpected{ std::string{ "no device" } };
        }
        lost = false;
        return {};
    }

    /// @brief Moves the clock, as if time passed without a frame.
    /// @param[in] time  how far.
    void pass(FrameClock::duration time) noexcept
    {
        _now += time;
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

// --- Window ---------------------------------------------------------------------------------------

TEST(Window, RecordsRequestsInOrderUntilTheyAreTaken)
{
    Window window{ WindowState{ .custom_title_bar = true, .maximized = false } };
    window.minimize();
    window.toggleMaximize();
    window.beginDrag(ChromeRegion::CAPTION);
    window.setTitle("flow");
    const std::vector<gfc::ui::WindowRequest> expected{
        gfc::ui::MinimizeWindow{},
        gfc::ui::ToggleMaximizeWindow{},
        gfc::ui::BeginWindowDrag{ .region = ChromeRegion::CAPTION },
        gfc::ui::SetWindowTitle{ .title = "flow" },
    };
    EXPECT_EQ(window.takeRequests(), expected);
    EXPECT_TRUE(window.takeRequests().empty()) << "taken requests are gone";
}

TEST(Window, ReportsTheObservedState)
{
    Window window{ WindowState{ .custom_title_bar = true, .maximized = false } };
    EXPECT_TRUE(window.customTitleBar());
    EXPECT_FALSE(window.maximized());
    window.observe(WindowState{ .custom_title_bar = false, .maximized = true });
    EXPECT_FALSE(window.customTitleBar());
    EXPECT_TRUE(window.maximized());
}

TEST(Window, AppliesEveryRequestToARealWindow)
{
    FakeWindow window;
    gfc::ui::applyWindowRequest(window, gfc::ui::MinimizeWindow{});
    gfc::ui::applyWindowRequest(window, gfc::ui::ToggleMaximizeWindow{});
    gfc::ui::applyWindowRequest(window, gfc::ui::BeginWindowDrag{ .region = ChromeRegion::CAPTION });
    gfc::ui::applyWindowRequest(window, gfc::ui::SetWindowTitle{ .title = "flow" });
    EXPECT_EQ(window.minimized, 1);
    EXPECT_TRUE(window.maximized());
    EXPECT_EQ(window.drags, std::vector{ ChromeRegion::CAPTION });
    EXPECT_EQ(window.title, "flow");
    EXPECT_EQ(gfc::ui::stateOf(window), (WindowState{ .custom_title_bar = true, .maximized = true }));
}

// --- AppContext and FrameTimer --------------------------------------------------------------------

TEST(AppContext, AppliesAThemeSwitchOnlyWhenTaken)
{
    AppContext context{ WindowState{}, ThemeKind::DARK };
    EXPECT_FALSE(context.takeThemeChange().has_value());
    context.setTheme(ThemeKind::LIGHT);
    EXPECT_EQ(context.theme(), ThemeKind::LIGHT) << "the requested theme is reported at once";
    EXPECT_EQ(context.takeThemeChange(), ThemeKind::LIGHT);
    EXPECT_FALSE(context.takeThemeChange().has_value());
    EXPECT_EQ(context.theme(), ThemeKind::LIGHT);
}

TEST(AppContext, RemembersACloseRequest)
{
    AppContext context{ WindowState{}, ThemeKind::DARK };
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
    AppContext context{ WindowState{}, ThemeKind::DARK };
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
    const auto journal = std::make_shared<Journal>();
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
    EXPECT_FALSE(first.holds<UiOnlyLayer>());  // NOLINT(bugprone-use-after-move,hicpp-invalid-access-moved)
    EXPECT_CONTRACT_VIOLATION(first.detach()); // NOLINT(bugprone-use-after-move,hicpp-invalid-access-moved)
}

// --- LayerStack -----------------------------------------------------------------------------------

/// @brief Lists the names of a stack's layers from the bottom up.
/// @param[in,out] stack  the stack.
/// @return the names in drawing order.
std::vector<std::string> names(LayerStack & stack)
{
    const auto name_of = [](const AnyLayer & layer)
    {
        return std::string{ layer.name() };
    };
    return stack.bottomUp() | std::views::transform(name_of) | std::ranges::to<std::vector>();
}

TEST(LayerStack, KeepsOverlaysAboveLayers)
{
    const auto journal = std::make_shared<Journal>();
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
    const auto journal = std::make_shared<Journal>();
    AppContext context{ WindowState{}, ThemeKind::DARK };
    LayerStack stack;
    static_cast<void>(stack.pushLayer(AnyLayer{ std::in_place_type<RecordingLayer>, "bottom", journal }));
    static_cast<void>(stack.pushLayer(AnyLayer{ std::in_place_type<RecordingLayer>, "handler", journal, true }));
    static_cast<void>(stack.pushOverlay(AnyLayer{ std::in_place_type<RecordingLayer>, "top", journal }));
    EXPECT_TRUE(stack.dispatch(gfc::ui::WindowFocusChanged{}, context));
    EXPECT_EQ(*journal, (Journal{ "top:event", "handler:event" }));
}

TEST(LayerStack, RemovesLayersByIdAndNeverReusesIds)
{
    const auto journal = std::make_shared<Journal>();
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

    ASSERT_TRUE(stack.remove(overlay).has_value());
    EXPECT_EQ(stack.layerCount(), 1U) << "removing an overlay keeps the layers";
}

TEST(LayerStack, PopsFromTheTop)
{
    const auto journal = std::make_shared<Journal>();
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
    const auto journal = std::make_shared<Journal>();
    FakeBackend backend;
    {
        Application application{ backend };
        static_cast<void>(application.emplaceOverlay<RecordingLayer>("top", journal));
        static_cast<void>(application.emplaceLayer<RecordingLayer>("base", journal));
        EXPECT_TRUE(application.frame(backend));
    }
    const Journal expected{ "top:attach", "base:attach", "base:update", "top:update", "base:ui", "top:ui", "top:detach", "base:detach" };
    EXPECT_EQ(*journal, expected);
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
    EXPECT_FALSE(application.frame(backend));
}

TEST(Application, KeepsRunningWhenALayerHandlesTheCloseRequest)
{
    const auto journal = std::make_shared<Journal>();
    FakeBackend backend;
    Application application{ backend };
    static_cast<void>(application.emplaceLayer<RecordingLayer>("guard", journal, true));
    backend.events.emplace_back(gfc::ui::WindowCloseRequested{});
    EXPECT_TRUE(application.frame(backend));
}

TEST(Application, SkipsDrawingWhileTheWindowCannotBeDrawn)
{
    FakeBackend backend;
    Application application{ backend };
    const UiOnlyLayer & layer = application.emplaceLayer<UiOnlyLayer>();
    backend.drawable = false;
    EXPECT_TRUE(application.frame(backend));
    EXPECT_EQ(layer.drawn, 0);
    EXPECT_EQ(backend.frames, 0);
}

TEST(Application, SwitchesTheThemeAfterTheFrame)
{
    FakeBackend backend;
    Application application{ backend, ThemeKind::DARK };
    application.context().setTheme(ThemeKind::LIGHT);
    EXPECT_TRUE(application.frame(backend));
    EXPECT_EQ(backend.themes, (std::vector{ ThemeKind::DARK, ThemeKind::LIGHT }));
}

TEST(Application, MeasuresTheFrameRate)
{
    FakeBackend backend;
    Application application{ backend };
    static_cast<void>(application.frame(backend));
    static_cast<void>(application.frame(backend));
    // The fake clock advances 20 ms per frame: 1 / 0.02 s = 50 frames per second.
    EXPECT_NEAR(application.context().framesPerSecond(), 50.0F, 0.01F);
}

// --- FrameScheduler (GUI-009) ---------------------------------------------------------------------

/// A fixed time for the scheduler tests.
constexpr FrameClock::time_point START{ std::chrono::seconds{ 100 } };

/// Zero: the next frame is due at once.
constexpr FrameWait AT_ONCE{ FrameClock::duration::zero() };

/// @brief Draws frames until the scheduler would wait, at a fixed time.
/// @param[in,out] frames  the scheduler.
/// @param[in]     now     the time of the frames.
/// @return the number of frames drawn at once.
int drawDueFrames(FrameScheduler & frames, FrameClock::time_point now)
{
    int drawn = 0;
    while (frames.wait(now) == AT_ONCE && drawn < 100) // the limit stops a scheduler that never waits
    {
        frames.frameDrawn(now);
        ++drawn;
    }
    return drawn;
}

TEST(FrameScheduler, SettlesTheFirstFramesThenWaitsForInput)
{
    FrameScheduler frames;
    EXPECT_EQ(drawDueFrames(frames, START), FrameScheduler::SETTLE_FRAMES);
    EXPECT_EQ(frames.wait(START), std::nullopt);
}

TEST(FrameScheduler, DrawsTheSettleFramesAfterInput)
{
    FrameScheduler frames;
    static_cast<void>(drawDueFrames(frames, START));
    frames.inputArrived();
    EXPECT_EQ(drawDueFrames(frames, START), FrameScheduler::SETTLE_FRAMES);
    EXPECT_EQ(frames.wait(START), std::nullopt);
}

TEST(FrameScheduler, DrawsOneMoreFramePerRequest)
{
    FrameScheduler frames;
    static_cast<void>(drawDueFrames(frames, START));
    frames.requestFrame();
    EXPECT_EQ(frames.wait(START), std::nullopt) << "a request counts for the frames after the current one";
    frames.frameDrawn(START);
    EXPECT_EQ(drawDueFrames(frames, START), 1);
}

TEST(FrameScheduler, DrawsContinuouslyWhileEveryFrameRequestsOne)
{
    FrameScheduler frames;
    for (int frame = 0; frame < 10; ++frame)
    {
        frames.requestFrame();
        frames.frameDrawn(START);
        EXPECT_EQ(frames.wait(START), AT_ONCE);
    }
}

TEST(FrameScheduler, WaitsUntilTheEarliestRequestedDelay)
{
    using std::chrono::milliseconds;
    FrameScheduler frames;
    static_cast<void>(drawDueFrames(frames, START));
    frames.requestFrameIn(milliseconds{ 500 });
    frames.requestFrameIn(milliseconds{ 200 });
    frames.frameDrawn(START);
    EXPECT_EQ(frames.wait(START), FrameWait{ milliseconds{ 200 } });
    EXPECT_EQ(frames.wait(START + milliseconds{ 150 }), FrameWait{ milliseconds{ 50 } });
    EXPECT_EQ(frames.wait(START + milliseconds{ 300 }), AT_ONCE) << "an overdue frame is drawn at once";
    frames.frameDrawn(START + milliseconds{ 300 });
    EXPECT_EQ(frames.wait(START + milliseconds{ 300 }), std::nullopt) << "the delayed frame was drawn";
}

TEST(FrameScheduler, KeepsAnEarlierDeadlineWhenALaterOneIsRequested)
{
    using std::chrono::milliseconds;
    FrameScheduler frames;
    static_cast<void>(drawDueFrames(frames, START));
    frames.requestFrameIn(milliseconds{ 100 });
    frames.frameDrawn(START);
    frames.inputArrived();
    frames.requestFrameIn(milliseconds{ 900 });
    frames.frameDrawn(START + milliseconds{ 10 });
    static_cast<void>(drawDueFrames(frames, START + milliseconds{ 10 }));
    EXPECT_EQ(frames.wait(START + milliseconds{ 10 }), FrameWait{ milliseconds{ 90 } });
}

TEST(FrameScheduler, TreatsANonPositiveDelayAsARequestForTheNextFrame)
{
    FrameScheduler frames;
    static_cast<void>(drawDueFrames(frames, START));
    frames.requestFrameIn(FrameClock::duration::zero());
    frames.frameDrawn(START);
    EXPECT_EQ(frames.wait(START), AT_ONCE);
}

TEST(Application, WaitsForInputOnceTheFirstFramesHaveSettled)
{
    FakeBackend backend;
    Application application{ backend };
    static_cast<void>(application.emplaceLayer<ClosingLayer>(5));
    application.run(backend);
    // Five frames; between them the loop waits zero after the first two (settling), then for input.
    const std::vector<FrameWait> expected{ AT_ONCE, AT_ONCE, std::nullopt, std::nullopt };
    EXPECT_EQ(backend.waits, expected);
}

TEST(Application, DrawsContinuouslyWhileALayerAsksForRedraws)
{
    FakeBackend backend;
    Application application{ backend };
    static_cast<void>(application.emplaceLayer<ClosingLayer>(6, true));
    application.run(backend);
    EXPECT_EQ(backend.waits, std::vector<FrameWait>(5, AT_ONCE));
}

TEST(Application, SettlesAgainAfterInput)
{
    FakeBackend backend;
    Application application{ backend };
    for (int frame = 0; frame < FrameScheduler::SETTLE_FRAMES; ++frame)
    {
        EXPECT_TRUE(application.frame(backend));
    }
    EXPECT_EQ(application.context().frames().wait(backend.clock()), std::nullopt);
    backend.input = true;
    EXPECT_TRUE(application.frame(backend));
    EXPECT_EQ(application.context().frames().wait(backend.clock()), AT_ONCE);
}

TEST(Application, DrawsTheFramesTheToolkitAsksFor)
{
    FakeBackend backend;
    Application application{ backend };
    for (int frame = 0; frame < FrameScheduler::SETTLE_FRAMES; ++frame)
    {
        EXPECT_TRUE(application.frame(backend));
    }
    backend.toolkit = std::chrono::seconds{ 1 };
    EXPECT_TRUE(application.frame(backend));
    const FrameWait wait = application.context().frames().wait(backend.clock());
    ASSERT_TRUE(wait.has_value());
    EXPECT_GT(*wait, FrameClock::duration::zero());
    EXPECT_LE(*wait, std::chrono::seconds{ 1 });
}

TEST(Application, RedrawsAfterAThemeSwitch)
{
    FakeBackend backend;
    Application application{ backend };
    for (int frame = 0; frame < FrameScheduler::SETTLE_FRAMES; ++frame)
    {
        EXPECT_TRUE(application.frame(backend));
    }
    application.context().setTheme(ThemeKind::LIGHT);
    EXPECT_TRUE(application.frame(backend));
    EXPECT_EQ(application.context().frames().wait(backend.clock()), AT_ONCE);
}

TEST(Application, ExposesItsWindowToLayers)
{
    FakeBackend backend;
    Application application{ backend };
    application.context().window().setTitle("flow");
    EXPECT_TRUE(backend.window.title.empty()) << "requests are carried out after the frame";
    EXPECT_TRUE(application.frame(backend));
    EXPECT_EQ(backend.window.title, "flow");
}

// --- Lost graphics device -------------------------------------------------------------------------

TEST(GraphicsRecovery, RetriesOncePerSecondUntilTheTimeIsOver)
{
    GraphicsRecovery recovery;
    FrameClock::time_point now{ std::chrono::hours{ 1 } };
    EXPECT_FALSE(recovery.active());
    EXPECT_TRUE(recovery.lost(now));
    EXPECT_TRUE(recovery.active());
    EXPECT_EQ(recovery.attemptIn(now), FrameClock::duration::zero()); // the first attempt is due at once

    int attempts = 1;
    while (recovery.failed(now))
    {
        EXPECT_EQ(recovery.attemptIn(now), GraphicsRecovery::RETRY_DELAY);
        now += GraphicsRecovery::RETRY_DELAY;
        EXPECT_EQ(recovery.attemptIn(now + GraphicsRecovery::RETRY_DELAY), FrameClock::duration::zero());
        ++attempts;
    }
    EXPECT_EQ(attempts, 31); // at 0 s, 1 s, ... 30 s
}

TEST(GraphicsRecovery, GivesUpAtTheThirdLossWithinAMinute)
{
    GraphicsRecovery recovery;
    FrameClock::time_point now{ std::chrono::hours{ 1 } };
    const auto lose_after = [&](std::chrono::seconds time)
    {
        now += time;
        const bool going_on = recovery.lost(now);
        recovery.restored();
        return going_on;
    };
    EXPECT_TRUE(lose_after(std::chrono::seconds{ 0 }));
    EXPECT_TRUE(lose_after(std::chrono::seconds{ 30 }));
    EXPECT_TRUE(lose_after(std::chrono::seconds{ 31 })); // the first one is more than a minute ago
    EXPECT_FALSE(lose_after(std::chrono::seconds{ 20 }));
}

TEST(GraphicsRecovery, ChecksTheOrderOfItsCalls)
{
    GraphicsRecovery recovery;
    const FrameClock::time_point now{};
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(recovery.attemptIn(now)));
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(recovery.failed(now)));
    EXPECT_CONTRACT_VIOLATION(recovery.restored());
    EXPECT_TRUE(recovery.lost(now));
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(recovery.lost(now)));
}

TEST(Application, ReplacesALostGraphicsDevice)
{
    FakeBackend backend;
    Application application{ backend };
    const auto journal = std::make_shared<Journal>();
    application.emplaceLayer<RecordingLayer>("base", journal);
    application.emplaceOverlay<RecordingLayer>("overlay", journal, true); // handles every event
    journal->clear();
    backend.losses = 1;
    backend.refusals = 1;

    EXPECT_TRUE(application.frame(backend));
    const Journal lost{ "base:update", "overlay:update", "base:ui", "overlay:ui", "base:event", "overlay:event" };
    EXPECT_EQ(*journal, lost) << "every layer learns of the loss before an attempt";
    EXPECT_EQ(backend.attempts, 0);

    EXPECT_TRUE(application.frame(backend)); // the first attempt fails
    EXPECT_TRUE(application.frame(backend)); // too early for the next one, e.g. because of input
    EXPECT_EQ(backend.attempts, 1);
    EXPECT_FALSE(std::ranges::contains(*journal | std::views::drop(lost.size()), std::string{ "base:ui" })) << "nothing is drawn meanwhile";

    backend.pass(GraphicsRecovery::RETRY_DELAY);
    journal->clear();
    EXPECT_TRUE(application.frame(backend));
    EXPECT_EQ(backend.attempts, 2);
    const Journal restored{ "base:update", "overlay:update", "base:event", "overlay:event" };
    EXPECT_EQ(*journal, restored);
    EXPECT_EQ(backend.frames, 0);

    EXPECT_TRUE(application.frame(backend));
    EXPECT_EQ(backend.frames, 1);
}

TEST(Application, SleepsBetweenTheAttemptsToReplaceTheDevice)
{
    FakeBackend backend;
    Application application{ backend };
    backend.toolkit = FrameClock::duration::zero(); // e.g. a mouse button is held
    backend.losses = 1;
    backend.refusals = 1;
    for (int frame = 0; frame < FrameScheduler::SETTLE_FRAMES + 1; ++frame)
    {
        EXPECT_TRUE(application.frame(backend));
    }
    const FrameWait wait = application.context().frames().wait(backend.clock());
    ASSERT_TRUE(wait.has_value());
    EXPECT_GT(*wait, FrameClock::duration::zero());
    EXPECT_LE(*wait, GraphicsRecovery::RETRY_DELAY);
}

TEST(Application, CanBeClosedWhileTheDeviceIsLost)
{
    FakeBackend backend;
    Application application{ backend };
    backend.losses = 1;
    backend.refusals = 1;
    EXPECT_TRUE(application.frame(backend));
    backend.events = { gfc::ui::WindowCloseRequested{} };
    EXPECT_FALSE(application.frame(backend));
}

/// @brief Runs an application until it fails; time passes between its frames.
/// @param[in,out] backend  the backend.
/// @param[in]     between  the time between two frames.
/// @return the message of the error.
[[nodiscard]] std::string messageAtTheEnd(FakeBackend & backend, FrameClock::duration between)
{
    constexpr int MANY_FRAMES = 1000;
    Application application{ backend };
    try
    {
        for (int frame = 0; frame < MANY_FRAMES; ++frame)
        {
            EXPECT_TRUE(application.frame(backend));
            backend.pass(between);
        }
    }
    catch (const std::runtime_error & error)
    {
        return error.what();
    }
    return "no error";
}

TEST(Application, EndsIfTheDeviceCannotBeReplaced)
{
    FakeBackend backend;
    backend.losses = 1;
    backend.refusals = 1000;
    EXPECT_EQ(messageAtTheEnd(backend, GraphicsRecovery::RETRY_DELAY), "The graphics driver failed and could not be restarted: no device");
    EXPECT_GT(backend.attempts, 25);
    EXPECT_LE(backend.attempts, 31);
}

TEST(Application, EndsIfTheDeviceIsLostAgainAndAgain)
{
    FakeBackend backend;
    backend.losses = 1000;
    EXPECT_EQ(messageAtTheEnd(backend, {}), "The graphics driver failed 3 times within 60 seconds.");
    EXPECT_EQ(backend.attempts, 2);
}

} // namespace
