// What a backend must offer, as concepts (ARC-004, ARC-005). A backend is chosen at compile time by
// the composition root (main.cpp); the concepts check it there, with no virtual call per frame or per
// draw command. Platform (window, input), renderer (GPU) and UI toolkit are separate parts, so each
// one can be replaced on its own.
export module gfc.ui:backend;

import std;
import :color;
import :event;
import :frames;
import :geometry;
import :theme;
import :window;

export namespace gfc::ui {

/// A window system: creates the window, reports its events and its framebuffer size (e.g. GLFW, SDL).
template<typename P>
concept PlatformBackend = requires(P & platform, const P & const_platform, FrameWait wait) {
    { platform.pollEvents() } -> std::same_as<std::vector<Event>>;
    { platform.waitEvents(wait) } -> std::same_as<void>;
    { platform.takeInput() } -> std::same_as<bool>;
    { const_platform.framebufferSize() } -> std::same_as<Extent>;
    { const_platform.contentScale() } -> std::same_as<float>;
    { platform.controls() } -> WindowReference;
};

/// A GPU renderer that presents frames to the platform's window (e.g. Vulkan, Metal, OpenGL). An error of the
/// driver while drawing is not thrown: from then on `lost` is true, nothing is drawn, and only `restore` helps, which
/// creates everything anew or tells why it cannot.
template<typename R>
concept RenderBackend = requires(R & renderer, Color clear, Extent size) {
    { renderer.beginFrame(size, clear) } -> std::same_as<bool>;
    { renderer.endFrame() } -> std::same_as<void>;
    { renderer.waitIdle() } -> std::same_as<void>;
    { std::as_const(renderer).lost() } -> std::same_as<bool>;
    { renderer.restore(size) } -> std::same_as<std::expected<void, std::string>>;
};

/// The complete backend the application runs on: platform, renderer and UI toolkit wired together.
/// Between frames the main loop sleeps in `waitEvents` for as long as gfc::ui::FrameScheduler says
/// (GUI-009); `takeInput` tells whether input arrived since the last call, and `nextFrameIn` when the
/// UI toolkit itself needs the next frame (zero: at once, e.g. while a button is held; a delay, e.g. for
/// a tooltip or the text cursor; std::nullopt: not without input).
/// While `graphicsLost` is true, no frame may be begun; `restoreGraphics` replaces the lost graphics device or tells
/// why it cannot (GUI-013). It drops the input that arrived meanwhile, because the user could not see what it hit.
template<typename B>
concept Backend = requires(B & backend, const B & const_backend, Color clear, ThemeKind theme, FrameWait wait) {
    { backend.pollEvents() } -> std::same_as<std::vector<Event>>;
    { backend.waitEvents(wait) } -> std::same_as<void>;
    { backend.takeInput() } -> std::same_as<bool>;
    { const_backend.nextFrameIn() } -> std::same_as<FrameWait>;
    { backend.beginFrame() } -> std::same_as<bool>;
    { backend.endFrame(clear) } -> std::same_as<void>;
    { backend.applyTheme(theme) } -> std::same_as<void>;
    { backend.controls() } -> WindowReference;
    { const_backend.graphicsLost() } -> std::same_as<bool>;
    { backend.restoreGraphics() } -> std::same_as<std::expected<void, std::string>>;
    { const_backend.clock() } -> std::same_as<std::chrono::steady_clock::time_point>;
};

} // namespace gfc::ui
