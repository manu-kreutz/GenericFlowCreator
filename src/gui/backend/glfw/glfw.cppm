module;

#define GLFW_INCLUDE_VULKAN
#include "native_drag.hpp"

#include <GLFW/glfw3.h>

/// The GLFW platform backend (GUI-007): the window, its events, the custom window chrome and the Vulkan
/// surface. Satisfies gfc::ui::PlatformBackend.
export module gfc.ui.glfw;

import std;
import gfc.core;
import gfc.ui;

export namespace gfc::ui::glfw {

/// Initial window size in screen coordinates: room for the canvas and the side panels on a full HD screen.
inline constexpr Extent DEFAULT_WINDOW_SIZE{ .width = 1600, .height = 960 };

/// Smallest window size in screen coordinates: the title bar, the menus and a usable canvas still fit.
inline constexpr Extent MIN_WINDOW_SIZE{ .width = 800, .height = 500 };

/// What to do if the computer has no Vulkan loader.
#ifdef _WIN32
inline constexpr const char * NO_VULKAN_LOADER =
    "Vulkan is not installed: the Vulkan loader was not found; it comes with a current driver of the graphics card";
#elifdef __APPLE__
inline constexpr const char * NO_VULKAN_LOADER =
    "Vulkan was not found: the library lib/libvulkan.1.dylib of GenericFlowCreator is missing or macOS blocks it; unpack the "
    "whole archive again and allow it as its instructions say";
#else
inline constexpr const char * NO_VULKAN_LOADER =
    "Vulkan is not installed: the Vulkan loader was not found (on Debian and Ubuntu the package libvulkan1)";
#endif

/// What to do if no graphics driver offers Vulkan.
#ifdef _WIN32
inline constexpr const char * NO_VULKAN_DRIVER = "no Vulkan driver found: install a current driver of the graphics card";
#elifdef __APPLE__
inline constexpr const char * NO_VULKAN_DRIVER = "no graphics device with Metal found, which the editor needs on macOS";
#else
inline constexpr const char * NO_VULKAN_DRIVER =
    "no Vulkan driver found: install the driver of the graphics card (on Debian and Ubuntu the package "
    "mesa-vulkan-drivers, for NVIDIA cards the driver of NVIDIA)";
#endif

/// How the window is created.
struct WindowSpec
{
    std::string title{ "GenericFlowCreator" };          ///< Title.
    std::string application_id{ "GenericFlowCreator" }; ///< Name of the desktop entry, without ".desktop".
    Extent size{ DEFAULT_WINDOW_SIZE };                 ///< Initial size in screen coordinates.
    Extent min_size{ MIN_WINDOW_SIZE };                 ///< Smallest size.
    bool custom_title_bar{ true };                      ///< Draw the title bar in the UI where the platform allows it.
    ChromeMetrics chrome;                               ///< Sizes of the custom title bar and the resize border.
};

/// Initialises GLFW for the lifetime of the object.
class Library
{
public:
    /// @brief Initialises GLFW. Prefers X11 over Wayland where both exist, because only X11 lets an
    /// application start window moves (custom title bar); `GFC_GUI_PLATFORM=wayland` overrides this.
    /// @throws std::runtime_error if there is no display or no Vulkan loader; the text says what is missing.
    Library()
    {
        // GLFW passes the description as a C string; the callback is a C function pointer (no captures).
        const auto report_error = [](int code, const char * description)
        {
            log::error("GLFW error {}: {}", code, description != nullptr ? description : "?");
        };
        glfwSetErrorCallback(report_error);
        const core::EnvVarName platform_variable{ "GFC_GUI_PLATFORM" };
        const core::EnvVarName display_variable{ "DISPLAY" };
        const auto requested = core::getEnvVariable(platform_variable);
        const bool x11_available =
            glfwPlatformSupported(GLFW_PLATFORM_X11) == GLFW_TRUE && core::getEnvVariable(display_variable).has_value();
        if (requested != "wayland" && x11_available)
        {
            glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
        }
        if (glfwInit() != GLFW_TRUE)
        {
            throw std::runtime_error{ std::format("no display found: the editor needs a graphical desktop with X11 or Wayland ({})",
                                                  lastError()) };
        }
        if (glfwVulkanSupported() != GLFW_TRUE)
        {
            glfwTerminate();
            throw std::runtime_error{ NO_VULKAN_LOADER };
        }
    }

    Library(const Library &) = delete ("GLFW is initialised once");
    Library(Library &&) = delete ("GLFW is initialised once");
    Library & operator=(const Library &) = delete ("GLFW is initialised once");
    Library & operator=(Library &&) = delete ("GLFW is initialised once");

    /// @brief Terminates GLFW.
    ~Library()
    {
        glfwTerminate();
    }

private:
    /// @brief Reads and clears GLFW's last error.
    /// @return its description; "unknown reason" if GLFW reported none.
    [[nodiscard]] static std::string lastError()
    {
        const char * description = nullptr;
        glfwGetError(&description);
        return description != nullptr ? description : "unknown reason";
    }
};

/// The application window on GLFW, with its own title bar and resize border where possible.
class Platform final
{
public:
    /// @brief Creates the window.
    /// @param[in] spec  how to create it.
    /// @throws std::runtime_error if the window cannot be created.
    explicit Platform(WindowSpec spec) :
        _spec(std::move(spec)),
        _custom_title_bar(_spec.custom_title_bar && !managedBySystem())
    {
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API); // Vulkan renders, so no OpenGL context
        glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
        // The desktop finds the menu entry and the icon of a window by this name (GenericFlowCreator.desktop).
        glfwWindowHintString(GLFW_X11_CLASS_NAME, _spec.application_id.c_str());
        glfwWindowHintString(GLFW_X11_INSTANCE_NAME, _spec.application_id.c_str());
        glfwWindowHintString(GLFW_WAYLAND_APP_ID, _spec.application_id.c_str());
        glfwWindowHint(GLFW_DECORATED, _custom_title_bar ? GLFW_FALSE : GLFW_TRUE);
        _window.reset(glfwCreateWindow(_spec.size.width, _spec.size.height, _spec.title.c_str(), nullptr, nullptr));
        if (_window == nullptr)
        {
            throw std::runtime_error{ "cannot create the window" };
        }
        glfwSetWindowSizeLimits(_window.get(), _spec.min_size.width, _spec.min_size.height, GLFW_DONT_CARE, GLFW_DONT_CARE);
        glfwSetWindowUserPointer(_window.get(), this);
        installCallbacks();
        _native_drag = native::supportsWindowDrag();
        log::info("window created ({} platform, {} title bar)", platformName(), _custom_title_bar ? "custom" : "system");
    }

    Platform(const Platform &) = delete ("the platform owns the window");
    Platform(Platform &&) = delete ("callbacks refer to the platform and need a fixed address");
    Platform & operator=(const Platform &) = delete ("the platform owns the window");
    Platform & operator=(Platform &&) = delete ("callbacks refer to the platform and need a fixed address");
    /// @brief Destroys the window.
    ~Platform() = default;

    // --- PlatformBackend ----------------------------------------------------------------------

    /// @brief Processes pending window system events without waiting.
    /// @return the application events since the last call.
    [[nodiscard]] std::vector<Event> pollEvents()
    {
        glfwPollEvents();
        updateManualDrag();
        return std::exchange(_events, {});
    }

    /// @brief Sleeps until the window system reports an event or the wait ends (GUI-009).
    /// @param[in] wait  zero: return at once; a duration: wait at most that long; std::nullopt: wait for an event.
    static void waitEvents(FrameWait wait)
    {
        if (!wait.has_value())
        {
            glfwWaitEvents();
            return;
        }
        if (*wait > FrameWait::value_type::zero())
        {
            glfwWaitEventsTimeout(std::chrono::duration<double>{ *wait }.count());
        }
    }

    /// @brief Tells once whether the window system reported input or a window change since the last call.
    /// @return true if any GLFW callback ran.
    [[nodiscard]] bool takeInput() noexcept
    {
        return std::exchange(_input, false);
    }

    /// @brief The size of the framebuffer.
    /// @return the size in pixels.
    [[nodiscard]] Extent framebufferSize() const
    {
        Extent size;
        glfwGetFramebufferSize(_window.get(), &size.width, &size.height);
        return size;
    }

    /// @brief How much larger the UI has to draw because of the display.
    /// @return the horizontal content scale (1 = 96 DPI); 1 where the window system enlarges the window itself.
    [[nodiscard]] float contentScale() const
    {
        float x_scale = 1.0F;
        float y_scale = 1.0F;
        glfwGetWindowContentScale(_window.get(), &x_scale, &y_scale);
        return drawingScale(x_scale);
    }

    /// @brief The window controls for layers.
    /// @return this platform.
    [[nodiscard]] Platform & controls() noexcept
    {
        return *this;
    }

    // --- WindowControls -----------------------------------------------------------------------

    /// @brief Tells whether the UI draws the title bar.
    /// @return true if the window has no system decoration.
    [[nodiscard]] bool customTitleBar() const noexcept
    {
        return _custom_title_bar;
    }

    /// @brief Tells whether the window is maximised.
    /// @return true if maximised.
    [[nodiscard]] bool maximized() const noexcept
    {
        return glfwGetWindowAttrib(_window.get(), GLFW_MAXIMIZED) == GLFW_TRUE;
    }

    /// @brief Minimises the window.
    void minimize()
    {
        glfwIconifyWindow(_window.get());
    }

    /// @brief Maximises or restores the window.
    void toggleMaximize()
    {
        if (maximized())
        {
            glfwRestoreWindow(_window.get());
        }
        else
        {
            glfwMaximizeWindow(_window.get());
        }
    }

    /// @brief Starts moving or resizing the window with the pressed mouse button.
    /// @param[in] region  the dragged region.
    void beginDrag(ChromeRegion region)
    {
        if (region == ChromeRegion::CLIENT || !_custom_title_bar)
        {
            return;
        }
        if (_native_drag && native::beginWindowDrag(*_window, nativeDirection(region)))
        {
            _released_by_drag = true;
            return;
        }
        // Fallback: move and resize the window ourselves while the button is held.
        int x{};
        int y{};
        int width{};
        int height{};
        glfwGetWindowPos(_window.get(), &x, &y);
        glfwGetWindowSize(_window.get(), &width, &height);
        _manual_drag = ManualDrag{
            .region = region,
            .start_window = Rect::fromSize(toVec(x, y), toVec(width, height)),
            .start_cursor = screenCursor(),
        };
    }

    /// @brief Sets the system window title.
    /// @param[in] title  the UTF-8 title.
    void setTitle(std::string_view title)
    {
        const std::string terminated{ title }; // GLFW needs a null-terminated string
        glfwSetWindowTitle(_window.get(), terminated.c_str());
    }

    // --- Platform specifics for the renderer and the UI backend ----------------------------------

    /// @brief The GLFW window, for backends that integrate with GLFW (e.g. Dear ImGui's GLFW backend).
    /// @return the native window.
    [[nodiscard]] GLFWwindow & nativeWindow() const noexcept
    {
        return *_window;
    }

    /// @brief The Vulkan instance extensions needed to present to this window.
    /// @return the extension names (static strings owned by GLFW).
    [[nodiscard]] static std::vector<const char *> vulkanExtensions()
    {
        std::uint32_t count = 0;
        const char ** names = glfwGetRequiredInstanceExtensions(&count);
        if (names == nullptr)
        {
            throw std::runtime_error{ NO_VULKAN_DRIVER };
        }
        return { names, std::next(names, static_cast<std::ptrdiff_t>(count)) };
    }

    /// @brief Creates the Vulkan surface of the window.
    /// @param[in] instance  the Vulkan instance.
    /// @return the surface; the caller owns it.
    /// @throws std::runtime_error if the surface cannot be created.
    [[nodiscard]] VkSurfaceKHR createSurface(VkInstance instance) const
    {
        VkSurfaceKHR surface = VK_NULL_HANDLE;
        if (glfwCreateWindowSurface(instance, _window.get(), nullptr, &surface) != VK_SUCCESS)
        {
            throw std::runtime_error{ "cannot create the Vulkan surface" };
        }
        return surface;
    }

    /// @brief The chrome region under the cursor, updated on every cursor movement.
    /// @return the hovered region (resize borders only; the UI decides about the caption).
    [[nodiscard]] ChromeRegion hoveredRegion() const noexcept
    {
        return _hovered_region;
    }

    /// @brief Tells once whether the window manager took over the mouse for a move or resize. The pointer
    /// release then never reaches the window, so the UI must be told that the button is up.
    /// @return true once after such a drag began.
    [[nodiscard]] bool takeReleasedByDrag() noexcept
    {
        return std::exchange(_released_by_drag, false);
    }

    /// @brief The chrome sizes.
    /// @return the metrics given at construction.
    [[nodiscard]] const ChromeMetrics & chromeMetrics() const noexcept
    {
        return _spec.chrome;
    }

    /// @brief Names the active window system.
    /// @return "X11", "Wayland", "Win32", "Cocoa" or "other".
    [[nodiscard]] static std::string_view platformName() noexcept
    {
        switch (glfwGetPlatform())
        {
        case GLFW_PLATFORM_X11:
            return "X11";
        case GLFW_PLATFORM_WAYLAND:
            return "Wayland";
        case GLFW_PLATFORM_WIN32:
            return "Win32";
        case GLFW_PLATFORM_COCOA:
            return "Cocoa";
        default:
            return "other";
        }
    }

private:
    /// Deletes a GLFW window.
    struct WindowDeleter
    {
        /// @brief Destroys the window.
        /// @param[in] window  the window.
        void operator()(GLFWwindow * window) const noexcept
        {
            glfwDestroyWindow(window);
        }
    };

    /// A move or resize that GFC performs itself (no window manager support).
    struct ManualDrag
    {
        ChromeRegion region{}; ///< The dragged region.
        Rect start_window;     ///< Window rectangle at the start (screen coordinates).
        Vec2 start_cursor;     ///< Cursor at the start (screen coordinates).
    };

    /// @brief Tells whether the window system is Wayland or that of macOS, which do more for a window than others:
    /// they enlarge it on a display with a high resolution, and it keeps their title bar. Wayland does not let a
    /// program move its window, and on macOS the title bar has the buttons, tiling and full screen users expect.
    /// @return true on Wayland and macOS.
    [[nodiscard]] static bool managedBySystem() noexcept
    {
        const int platform = glfwGetPlatform();
        return platform == GLFW_PLATFORM_WAYLAND || platform == GLFW_PLATFORM_COCOA;
    }

    /// @brief Converts the content scale of a display into the scale for drawing. On Wayland and macOS, sizes are in
    /// units that the system enlarges, and only the framebuffer has more pixels; drawing larger, too, would apply
    /// the scale twice.
    /// @param[in] content_scale  the content scale reported by GLFW.
    /// @return the scale for drawing.
    [[nodiscard]] static float drawingScale(float content_scale) noexcept
    {
        return managedBySystem() ? 1.0F : content_scale;
    }

    /// @brief Converts a pair of integers into a vector.
    /// @param[in] x  horizontal component.
    /// @param[in] y  vertical component.
    /// @return the vector.
    [[nodiscard]] static Vec2 toVec(int x, int y) noexcept
    {
        return { .x = static_cast<float>(x), .y = static_cast<float>(y) };
    }

    /// @brief Finds the platform of a window.
    /// @param[in] window  the window.
    /// @return the platform stored as the window's user pointer.
    [[nodiscard]] static Platform & of(GLFWwindow * window) noexcept
    {
        return *static_cast<Platform *>(glfwGetWindowUserPointer(window));
    }

    /// @brief Maps a chrome region to a _NET_WM_MOVERESIZE direction.
    /// @param[in] region  the region (not CLIENT).
    /// @return the direction; MOVE for the caption.
    [[nodiscard]] static constexpr native::MoveResize nativeDirection(ChromeRegion region) noexcept
    {
        using enum native::MoveResize;
        switch (region)
        {
        case ChromeRegion::TOP_LEFT:
            return SIZE_TOP_LEFT;
        case ChromeRegion::TOP:
            return SIZE_TOP;
        case ChromeRegion::TOP_RIGHT:
            return SIZE_TOP_RIGHT;
        case ChromeRegion::RIGHT:
            return SIZE_RIGHT;
        case ChromeRegion::BOTTOM_RIGHT:
            return SIZE_BOTTOM_RIGHT;
        case ChromeRegion::BOTTOM:
            return SIZE_BOTTOM;
        case ChromeRegion::BOTTOM_LEFT:
            return SIZE_BOTTOM_LEFT;
        case ChromeRegion::LEFT:
            return SIZE_LEFT;
        case ChromeRegion::CAPTION:
        case ChromeRegion::CLIENT:
            return MOVE;
        }
        std::unreachable();
    }

    /// @brief The cursor position in screen coordinates.
    /// @return window position plus cursor position.
    [[nodiscard]] Vec2 screenCursor() const
    {
        int x{};
        int y{};
        double cursor_x{};
        double cursor_y{};
        glfwGetWindowPos(_window.get(), &x, &y);
        glfwGetCursorPos(_window.get(), &cursor_x, &cursor_y);
        return toVec(x, y) + Vec2{ .x = static_cast<float>(cursor_x), .y = static_cast<float>(cursor_y) };
    }

    /// @brief Applies a manual move or resize while the left button is held.
    void updateManualDrag()
    {
        if (!_manual_drag.has_value())
        {
            return;
        }
        if (glfwGetMouseButton(_window.get(), GLFW_MOUSE_BUTTON_LEFT) != GLFW_PRESS)
        {
            _manual_drag.reset();
            return;
        }
        const Vec2 min_size = toVec(_spec.min_size.width, _spec.min_size.height);
        // The drag is measured in screen coordinates, Δ = cursor now − cursor at the start, because window
        // coordinates move along with the window while it is dragged.
        const Vec2 delta = screenCursor() - _manual_drag->start_cursor;
        const Rect next = dragWindow(_manual_drag->start_window, _manual_drag->region, delta, min_size);
        glfwSetWindowPos(_window.get(), static_cast<int>(next.min.x), static_cast<int>(next.min.y));
        if (isResize(_manual_drag->region))
        {
            glfwSetWindowSize(_window.get(), static_cast<int>(next.width()), static_cast<int>(next.height()));
        }
    }

    /// @brief The cursor shape of a chrome region.
    /// @param[in] region  the region.
    /// @return the GLFW standard cursor shape.
    [[nodiscard]] static constexpr int cursorShape(ChromeRegion region) noexcept
    {
        const Edges edges = edgesOf(region);
        if ((edges.left && edges.top) || (edges.right && edges.bottom))
        {
            return GLFW_RESIZE_NWSE_CURSOR;
        }
        if ((edges.right && edges.top) || (edges.left && edges.bottom))
        {
            return GLFW_RESIZE_NESW_CURSOR;
        }
        if (edges.left || edges.right)
        {
            return GLFW_RESIZE_EW_CURSOR;
        }
        return edges.top || edges.bottom ? GLFW_RESIZE_NS_CURSOR : GLFW_ARROW_CURSOR;
    }

    /// @brief Updates the hovered chrome region and the matching cursor shape.
    /// @param[in] cursor  the cursor position in window coordinates.
    void updateHoveredRegion(Vec2 cursor)
    {
        int width{};
        int height{};
        glfwGetWindowSize(_window.get(), &width, &height);
        // The platform only finds the resize borders (over_interactive = true never yields CAPTION); the UI's
        // title bar decides about the caption, because only it knows where its menus and buttons are.
        const ChromeQuery query{
            .window_size = toVec(width, height),
            .cursor = cursor,
            .over_interactive = true,
            .maximized = maximized(),
        };
        const ChromeRegion region = _custom_title_bar ? hitTest(query, _spec.chrome) : ChromeRegion::CLIENT;
        if (region != std::exchange(_hovered_region, region))
        {
            _cursor.reset(glfwCreateStandardCursor(cursorShape(region)));
            glfwSetCursor(_window.get(), _cursor.get());
        }
    }

    /// @brief Registers the GLFW callbacks that turn window events into gfc::ui events. UI toolkits that
    /// install their own callbacks afterwards (Dear ImGui) chain to these.
    /// Every callback marks input, so the main loop draws the frames that show it (GUI-009); the ones that
    /// only mark it exist for that.
    void installCallbacks()
    {
        GLFWwindow * window = _window.get();
        glfwSetWindowCloseCallback(window, &onClose);
        glfwSetFramebufferSizeCallback(window, &onFramebufferSize);
        glfwSetWindowFocusCallback(window, &onFocus);
        glfwSetWindowContentScaleCallback(window, &onContentScale);
        glfwSetDropCallback(window, &onDrop);
        glfwSetCursorPosCallback(window, &onCursorPosition);
        glfwSetMouseButtonCallback(window, &onMouseButton);
        glfwSetKeyCallback(window, &onInput<int, int, int, int>);
        glfwSetCharCallback(window, &onInput<unsigned int>);
        glfwSetScrollCallback(window, &onInput<double, double>);
        glfwSetCursorEnterCallback(window, &onInput<int>);
        glfwSetWindowRefreshCallback(window, &onInput<>);
        glfwSetWindowIconifyCallback(window, &onInput<int>);
        glfwSetWindowMaximizeCallback(window, &onInput<int>);
    }

    /// @brief Records input or a window change.
    /// @param[in] window  the window.
    static void markInput(GLFWwindow * window) noexcept
    {
        of(window)._input = true;
    }

    /// @brief GLFW callback for events that need only a new frame (keys, text, wheel, expose, ...).
    /// @tparam Details  the types of the callback's further parameters.
    /// @param[in] window   the window.
    /// @param[in] details  what happened (unused: the UI toolkit reads it through its own callbacks).
    template<typename... Details>
    static void onInput(GLFWwindow * window, [[maybe_unused]] Details... details) noexcept
    {
        markInput(window);
    }

    /// @brief Records an application event, which is also input.
    /// @param[in] window  the window.
    /// @param[in] event   the event.
    static void report(GLFWwindow * window, Event event)
    {
        Platform & platform = of(window);
        platform._events.push_back(std::move(event));
        platform._input = true;
    }

    /// @brief GLFW callback: the user asked to close the window; the layers decide whether it closes.
    /// @param[in] window  the window.
    static void onClose(GLFWwindow * window)
    {
        glfwSetWindowShouldClose(window, GLFW_FALSE);
        report(window, WindowCloseRequested{});
    }

    /// @brief GLFW callback: the framebuffer size changed.
    /// @param[in] window  the window.
    /// @param[in] width   new width in pixels.
    /// @param[in] height  new height in pixels.
    static void onFramebufferSize(GLFWwindow * window, int width, int height)
    {
        report(window, WindowResized{ .size = { .width = width, .height = height } });
    }

    /// @brief GLFW callback: the window gained or lost the focus.
    /// @param[in] window   the window.
    /// @param[in] focused  GLFW_TRUE if it has the focus now.
    static void onFocus(GLFWwindow * window, int focused)
    {
        report(window, WindowFocusChanged{ .focused = focused == GLFW_TRUE });
    }

    /// @brief GLFW callback: the display scale changed.
    /// @param[in] window   the window.
    /// @param[in] x_scale  the horizontal scale.
    /// @param[in] y_scale  the vertical scale (GFC uses the horizontal one).
    static void onContentScale(GLFWwindow * window, float x_scale, float y_scale)
    {
        static_cast<void>(y_scale);
        report(window, ContentScaleChanged{ .scale = drawingScale(x_scale) });
    }

    /// @brief GLFW callback: files were dropped onto the window (untrusted paths, GUI-006).
    /// @param[in] window  the window.
    /// @param[in] count   number of paths.
    /// @param[in] paths   the UTF-8 paths, owned by GLFW.
    static void onDrop(GLFWwindow * window, int count, const char ** paths)
    {
        const std::span<const char *> dropped{ paths, static_cast<std::size_t>(std::max(count, 0)) };
        const auto is_given = [](const char * path)
        {
            return path != nullptr;
        };
        const auto to_path = [](const char * path)
        {
            return std::filesystem::path{ path };
        };
        auto files = dropped | std::views::filter(is_given) | std::views::transform(to_path) | std::ranges::to<std::vector>();
        report(window, FilesDropped{ .paths = std::move(files) });
    }

    /// @brief GLFW callback: the cursor moved.
    /// @param[in] window  the window.
    /// @param[in] x       horizontal position in window coordinates.
    /// @param[in] y       vertical position in window coordinates.
    static void onCursorPosition(GLFWwindow * window, double x, double y)
    {
        markInput(window);
        of(window).updateHoveredRegion({ .x = static_cast<float>(x), .y = static_cast<float>(y) });
    }

    /// @brief GLFW callback: a mouse button changed; a left press on a border starts a resize.
    /// @param[in] window  the window.
    /// @param[in] button  the button.
    /// @param[in] action  GLFW_PRESS or GLFW_RELEASE.
    /// @param[in] mods    modifier keys (unused).
    // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): the signature of GLFWmousebuttonfun
    static void onMouseButton(GLFWwindow * window, int button, int action, int mods)
    {
        static_cast<void>(mods);
        markInput(window);
        Platform & platform = of(window);
        if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS && isResize(platform._hovered_region))
        {
            platform.beginDrag(platform._hovered_region);
        }
    }

    /// Destroys a GLFW cursor.
    struct CursorDeleter
    {
        /// @brief Destroys the cursor.
        /// @param[in] cursor  the cursor.
        void operator()(GLFWcursor * cursor) const noexcept
        {
            glfwDestroyCursor(cursor);
        }
    };

    WindowSpec _spec;                                     ///< How the window was created.
    std::unique_ptr<GLFWwindow, WindowDeleter> _window;   ///< The window.
    std::unique_ptr<GLFWcursor, CursorDeleter> _cursor;   ///< The current resize cursor.
    std::vector<Event> _events;                           ///< Events since the last poll.
    std::optional<ManualDrag> _manual_drag;               ///< A move or resize GFC performs itself.
    ChromeRegion _hovered_region{ ChromeRegion::CLIENT }; ///< The resize region under the cursor.
    bool _custom_title_bar{};                             ///< Whether the UI draws the title bar.
    bool _native_drag{};                                  ///< Whether the window manager moves the window.
    bool _released_by_drag{};                             ///< The window manager took the mouse.
    bool _input{};                                        ///< A callback ran since the last takeInput.
};

static_assert(WindowControls<Platform>, "layers control the window through the platform");
static_assert(PlatformBackend<Platform>);

} // namespace gfc::ui::glfw
