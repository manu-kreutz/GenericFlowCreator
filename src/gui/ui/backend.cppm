/// What a backend must offer, as concepts (ARC-004, ARC-005). A backend is chosen at compile time by
/// the composition root (main.cpp); the concepts check it there, with no virtual call per frame or per
/// draw command. Platform (window, input), renderer (GPU) and UI toolkit are separate parts, so each
/// one can be replaced on its own.
export module gfc.ui:backend;

import std;
import :color;
import :event;
import :geometry;
import :layer;
import :theme;

export namespace gfc::ui {

/// A window system: creates the window, reports its events and its framebuffer size (e.g. GLFW, SDL).
template<typename P>
concept PlatformBackend = requires(P & platform, const P & const_platform) {
    { platform.pollEvents() } -> std::same_as<std::vector<Event>>;
    { platform.waitEvents() } -> std::same_as<void>;
    { const_platform.framebufferSize() } -> std::same_as<Extent>;
    { const_platform.contentScale() } -> std::same_as<float>;
    { platform.controls() } -> std::same_as<WindowControls &>;
};

/// A GPU renderer that presents frames to the platform's window (e.g. Vulkan, Metal, OpenGL).
template<typename R>
concept RenderBackend = requires(R & renderer, Color clear, Extent size) {
    { renderer.beginFrame(size, clear) } -> std::same_as<bool>;
    { renderer.endFrame() } -> std::same_as<void>;
    { renderer.waitIdle() } -> std::same_as<void>;
};

/// The complete backend the application runs on: platform, renderer and UI toolkit wired together.
template<typename B>
concept Backend = requires(B & backend, const B & const_backend, Color clear, ThemeKind theme) {
    { backend.pollEvents() } -> std::same_as<std::vector<Event>>;
    { backend.beginFrame() } -> std::same_as<bool>;
    { backend.endFrame(clear) } -> std::same_as<void>;
    { backend.applyTheme(theme) } -> std::same_as<void>;
    { backend.controls() } -> std::same_as<WindowControls &>;
    { const_backend.clock() } -> std::same_as<std::chrono::steady_clock::time_point>;
};

} // namespace gfc::ui
