// Application-level events that a platform backend reports to the layers.
//
// Pointer and keyboard input inside panels is read by the UI toolkit itself (immediate mode); these
// events cover what concerns the application as a whole, such as the window and dropped files.
export module gfc.ui:event;

import std;
import :geometry;

export namespace gfc::ui {

/// The user asked to close the window (close button, Alt+F4, window manager).
struct WindowCloseRequested
{
    /// @brief All close requests are equal.
    /// @return true.
    [[nodiscard]] bool operator==(const WindowCloseRequested &) const = default;
};

/// The framebuffer size changed.
struct WindowResized
{
    Extent size; ///< New framebuffer size in pixels.

    /// @brief Compares the sizes.
    /// @return true if both events are equal.
    [[nodiscard]] bool operator==(const WindowResized &) const = default;
};

/// The window gained or lost the keyboard focus.
struct WindowFocusChanged
{
    bool focused{}; ///< Whether the window has the focus now.

    /// @brief Compares the focus state.
    /// @return true if both events are equal.
    [[nodiscard]] bool operator==(const WindowFocusChanged &) const = default;
};

/// The display scale changed (e.g. the window moved to a monitor with another DPI).
struct ContentScaleChanged
{
    float scale{ 1.0F }; ///< New scale factor (1 = 96 DPI).

    /// @brief Compares the scale.
    /// @return true if both events are equal.
    [[nodiscard]] bool operator==(const ContentScaleChanged &) const = default;
};

/// Files or directories were dropped onto the window. The paths are untrusted input (GUI-006).
struct FilesDropped
{
    std::vector<std::filesystem::path> paths; ///< The dropped paths.

    /// @brief Compares the paths.
    /// @return true if both events are equal.
    [[nodiscard]] bool operator==(const FilesDropped &) const = default;
};

/// The graphics device was lost, e.g. because its driver was updated or crashed (GUI-013). Nothing can be drawn
/// until it is replaced, and the application may have to end: this is the time to store the user's work.
struct GraphicsLost
{
    /// @brief All losses are equal.
    /// @return true.
    [[nodiscard]] bool operator==(const GraphicsLost &) const = default;
};

/// The lost graphics device was replaced, and the next frame is drawn again.
struct GraphicsRestored
{
    /// @brief All replacements are equal.
    /// @return true.
    [[nodiscard]] bool operator==(const GraphicsRestored &) const = default;
};

/// Any event. GraphicsLost and GraphicsRestored come from the application, not from the window system, and reach
/// every layer, also if a layer above handled them.
using Event = std::
    variant<WindowCloseRequested, WindowResized, WindowFocusChanged, ContentScaleChanged, FilesDropped, GraphicsLost, GraphicsRestored>;

/// @brief Names the kind of an event for logs.
/// @param[in] event  the event.
/// @return a short name, e.g. "FilesDropped".
[[nodiscard]] std::string_view eventName(const Event & event) noexcept
{
    static constexpr std::array<std::string_view, std::variant_size_v<Event>> NAMES{
        "WindowCloseRequested", "WindowResized", "WindowFocusChanged", "ContentScaleChanged",
        "FilesDropped",         "GraphicsLost",  "GraphicsRestored",
    };
    return NAMES.at(event.index());
}

} // namespace gfc::ui
