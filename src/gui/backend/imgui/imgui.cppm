module;

#include "fonts.hpp"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>
#include <vulkan/vulkan.h>

/// The Dear ImGui backend (GUI-001): the ImGui context with GFC's fonts and theme, the replay of gfc.ui
/// draw lists, and the complete GLFW + Vulkan + ImGui backend that satisfies gfc::ui::Backend. Replacing
/// Dear ImGui means replacing this module and the panels; gfc.ui and gfc.editor stay as they are.
export module gfc.ui.imgui;

import std;
import gfc.core;
import gfc.ui;
import gfc.ui.glfw;
import gfc.ui.vulkan;

export namespace gfc::ui::imgui {

/// @brief Converts a colour.
/// @param[in] color  the colour.
/// @return the packed ImGui colour.
[[nodiscard]] constexpr ImU32 toU32(Color color) noexcept
{
    return IM_COL32(color.r, color.g, color.b, color.a);
}

/// @brief Converts a colour.
/// @param[in] color  the colour.
/// @return the ImGui colour with channels from 0 to 1.
[[nodiscard]] constexpr ImVec4 toVec4(Color color) noexcept
{
    return { Color::normalized(color.r), Color::normalized(color.g), Color::normalized(color.b), Color::normalized(color.a) };
}

/// @brief Converts a vector.
/// @param[in] vector  the vector.
/// @return the ImGui vector.
[[nodiscard]] constexpr ImVec2 toImVec(Vec2 vector) noexcept
{
    return { vector.x, vector.y };
}

/// @brief Converts a vector.
/// @param[in] vector  the ImGui vector.
/// @return the gfc.ui vector.
[[nodiscard]] constexpr Vec2 fromImVec(ImVec2 vector) noexcept
{
    return { .x = vector.x, .y = vector.y };
}

/// @brief Looks up the font of a role. The backend loads the fonts in the order of FontRole.
/// @param[in] role  the font role.
/// @return the font.
[[nodiscard]] ImFont * font(FontRole role) noexcept
{
    const ImVector<ImFont *> & fonts = ImGui::GetIO().Fonts->Fonts;
    const auto index = static_cast<int>(role);
    return index < fonts.Size ? fonts[index] : ImGui::GetFont();
}

/// @brief Rounds a font size so that zooming does not rasterise a new glyph set for every fraction.
/// @param[in] size  the wanted size in pixels.
/// @return the size rounded to whole pixels, at least 1.
[[nodiscard]] float quantizedFontSize(float size) noexcept
{
    return std::max(1.0F, std::round(size));
}

/// @brief Measures text (implements gfc::ui::TextMeasure).
/// @param[in] role  the font.
/// @param[in] size  the font size in pixels.
/// @param[in] text  the UTF-8 text.
/// @return width and height of the text.
[[nodiscard]] Vec2 measureText(FontRole role, float size, std::string_view text)
{
    const ImVec2 measured =
        font(role)->CalcTextSizeA(size, std::numeric_limits<float>::max(), 0.0F, text.data(), text.data() + text.size());
    return fromImVec(measured);
}

/// Replays gfc.ui draw commands into an ImGui draw list; one overload per command type (std::visit).
class Replayer
{
public:
    /// @brief Prepares replaying.
    /// @param[in,out] target  the ImGui draw list; must outlive the replayer.
    /// @param[in]     origin  the screen position of the commands' origin.
    Replayer(ImDrawList & target, Vec2 origin) :
        _target(target),
        _origin(origin)
    {}

    /// @brief Draws a line.
    /// @param[in] line  the command.
    void operator()(const LineCommand & line) const
    {
        target().AddLine(at(line.from), at(line.to), toU32(line.stroke.color), line.stroke.thickness);
    }

    /// @brief Draws a Bézier curve.
    /// @param[in] curve  the command.
    void operator()(const BezierCommand & curve) const
    {
        const auto & [p0, p1, p2, p3] = curve.points;
        target().AddBezierCubic(at(p0), at(p1), at(p2), at(p3), toU32(curve.stroke.color), curve.stroke.thickness);
    }

    /// @brief Draws a filled rectangle.
    /// @param[in] rect  the command.
    void operator()(const FillRectCommand & rect) const
    {
        const ImDrawFlags corners = cornerFlags(rect.fill.corners);
        target().AddRectFilled(at(rect.rect.min), at(rect.rect.max), toU32(rect.fill.color), rect.fill.rounding, corners);
    }

    /// @brief Draws an outlined rectangle.
    /// @param[in] rect  the command.
    void operator()(const StrokeRectCommand & rect) const
    {
        target().AddRect(at(rect.rect.min), at(rect.rect.max), toU32(rect.stroke.color), rect.rounding, rect.stroke.thickness);
    }

    /// @brief Draws a filled circle.
    /// @param[in] circle  the command.
    void operator()(const FillCircleCommand & circle) const
    {
        target().AddCircleFilled(at(circle.circle.center), circle.circle.radius, toU32(circle.color));
    }

    /// @brief Draws an outlined circle.
    /// @param[in] circle  the command.
    void operator()(const StrokeCircleCommand & circle) const
    {
        constexpr int AUTOMATIC_SEGMENTS = 0;
        const ImU32 color = toU32(circle.stroke.color);
        target().AddCircle(at(circle.circle.center), circle.circle.radius, color, AUTOMATIC_SEGMENTS, circle.stroke.thickness);
    }

    /// @brief Draws text; text below MIN_TEXT_SIZE is unreadable and skipped.
    /// @param[in] text  the command.
    void operator()(const TextCommand & text) const
    {
        if (text.style.size < MIN_TEXT_SIZE || text.text.empty())
        {
            return;
        }
        const std::string_view content = text.text;
        const float size = quantizedFontSize(text.style.size);
        const ImU32 color = toU32(text.style.color);
        target().AddText(font(text.style.font), size, at(text.position), color, content.data(), content.data() + content.size());
    }

    /// @brief Starts clipping.
    /// @param[in] clip  the command.
    void operator()(const PushClipCommand & clip) const
    {
        constexpr bool INTERSECT_WITH_CURRENT = true;
        target().PushClipRect(at(clip.rect.min), at(clip.rect.max), INTERSECT_WITH_CURRENT);
    }

    /// @brief Ends clipping.
    /// @param[in] clip  the command (no data).
    void operator()(const PopClipCommand & clip) const
    {
        static_cast<void>(clip);
        target().PopClipRect();
    }

private:
    static constexpr float MIN_TEXT_SIZE = 3.0F; ///< Smallest drawn font size in pixels.

    /// @brief The target draw list.
    /// @return the ImGui draw list.
    [[nodiscard]] ImDrawList & target() const noexcept
    {
        return _target.get();
    }

    /// @brief Converts a local point to screen coordinates.
    /// @param[in] point  the point relative to the origin.
    /// @return the ImGui screen point.
    [[nodiscard]] ImVec2 at(Vec2 point) const noexcept
    {
        return toImVec(point + _origin);
    }

    /// @brief Converts rounded corners to ImGui flags.
    /// @param[in] corners  the rounded corners.
    /// @return the ImGui draw flags.
    [[nodiscard]] static constexpr ImDrawFlags cornerFlags(Corners corners) noexcept
    {
        switch (corners) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class
        {
        case Corners::NONE:
            return ImDrawFlags_RoundNone;
        case Corners::TOP:
            return ImDrawFlags_RoundTop;
        case Corners::BOTTOM:
            return ImDrawFlags_RoundBottom;
        case Corners::ALL:
            return ImDrawFlags_RoundAll;
        }
        std::unreachable();
    }

    std::reference_wrapper<ImDrawList> _target; ///< The ImGui draw list.
    Vec2 _origin;                               ///< Screen position of the origin.
};

/// @brief Replays a gfc.ui draw list into an ImGui draw list.
/// @param[in]     list    the commands, in coordinates relative to @p origin.
/// @param[in,out] target  the ImGui draw list (e.g. of the current window).
/// @param[in]     origin  the screen position of the list's origin.
void replay(const DrawList & list, ImDrawList & target, Vec2 origin)
{
    const Replayer replayer{ target, origin };
    for (const DrawCommand & command : list.commands())
    {
        std::visit(replayer, command);
    }
}

namespace detail {

/// @brief Sets ImGui's sizes, roundings and spacings (Walnut-inspired: flat, thin borders, small rounding).
/// @param[in,out] style  the style.
/// @param[in]     scale  the display scale.
void applyMetrics(ImGuiStyle & style, float scale)
{
    style.WindowPadding = { 10.0F, 10.0F };
    style.FramePadding = { 8.0F, 5.0F };
    style.ItemSpacing = { 8.0F, 6.0F };
    style.ItemInnerSpacing = { 6.0F, 4.0F };
    style.CellPadding = { 6.0F, 4.0F };
    style.ScrollbarSize = 12.0F;
    style.GrabMinSize = 10.0F;
    style.WindowBorderSize = 1.0F;
    style.ChildBorderSize = 1.0F;
    style.PopupBorderSize = 1.0F;
    style.FrameBorderSize = 0.0F;
    style.TabBorderSize = 0.0F;
    style.WindowRounding = 6.0F;
    style.ChildRounding = 6.0F;
    style.FrameRounding = 4.0F;
    style.PopupRounding = 6.0F;
    style.ScrollbarRounding = 6.0F;
    style.GrabRounding = 4.0F;
    style.TabRounding = 4.0F;
    style.WindowMenuButtonPosition = ImGuiDir_None;
    style.DockingSeparatorSize = 1.0F;
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
}

/// One entry of a colour table: an ImGui colour slot and its colour.
using ColorSlot = std::pair<ImGuiCol, Color>;

/// @brief Colours of text, windows, frames and title bars.
/// @param[in] palette  the palette.
/// @return the colour slots.
[[nodiscard]] constexpr auto surfaceColors(const Palette & palette) noexcept
{
    constexpr Color TRANSPARENT{ .r = 0, .g = 0, .b = 0, .a = 0 };
    return std::to_array<ColorSlot>({
        { ImGuiCol_Text, palette.text },
        { ImGuiCol_TextDisabled, palette.text_muted },
        { ImGuiCol_WindowBg, palette.surface },
        { ImGuiCol_ChildBg, TRANSPARENT },
        { ImGuiCol_PopupBg, palette.surface },
        { ImGuiCol_Border, palette.border },
        { ImGuiCol_BorderShadow, TRANSPARENT },
        { ImGuiCol_FrameBg, palette.control },
        { ImGuiCol_FrameBgHovered, palette.control_hover },
        { ImGuiCol_FrameBgActive, palette.border },
        { ImGuiCol_TitleBg, palette.surface_sunken },
        { ImGuiCol_TitleBgActive, palette.surface_sunken },
        { ImGuiCol_TitleBgCollapsed, palette.surface_sunken },
        { ImGuiCol_MenuBarBg, palette.surface_sunken },
        { ImGuiCol_ScrollbarBg, TRANSPARENT },
        { ImGuiCol_ScrollbarGrab, palette.control_hover },
        { ImGuiCol_ScrollbarGrabHovered, mix(palette.control_hover, palette.text_muted, 0.3F) },
        { ImGuiCol_ScrollbarGrabActive, palette.text_muted },
        { ImGuiCol_ModalWindowDimBg, Color{ .r = 0, .g = 0, .b = 0, .a = 110 } },
    });
}

/// @brief Colours of buttons, headers, separators and other controls.
/// @param[in] palette  the palette.
/// @return the colour slots.
[[nodiscard]] constexpr auto controlColors(const Palette & palette) noexcept
{
    constexpr Color TRANSPARENT{ .r = 0, .g = 0, .b = 0, .a = 0 };
    return std::to_array<ColorSlot>({
        { ImGuiCol_CheckMark, palette.accent },
        { ImGuiCol_SliderGrab, palette.accent },
        { ImGuiCol_SliderGrabActive, mix(palette.accent, palette.text, 0.2F) },
        { ImGuiCol_Button, palette.control },
        { ImGuiCol_ButtonHovered, palette.control_hover },
        { ImGuiCol_ButtonActive, palette.accent.withAlpha(0.6F) },
        { ImGuiCol_Header, palette.accent.withAlpha(0.22F) },
        { ImGuiCol_HeaderHovered, palette.control_hover },
        { ImGuiCol_HeaderActive, palette.accent.withAlpha(0.4F) },
        { ImGuiCol_Separator, palette.border },
        { ImGuiCol_SeparatorHovered, palette.accent.withAlpha(0.7F) },
        { ImGuiCol_SeparatorActive, palette.accent },
        { ImGuiCol_ResizeGrip, TRANSPARENT },
        { ImGuiCol_ResizeGripHovered, palette.accent.withAlpha(0.5F) },
        { ImGuiCol_ResizeGripActive, palette.accent },
        { ImGuiCol_InputTextCursor, palette.text },
        { ImGuiCol_TextLink, palette.accent },
        { ImGuiCol_TextSelectedBg, palette.accent.withAlpha(0.35F) },
        { ImGuiCol_TreeLines, palette.border },
        { ImGuiCol_DragDropTarget, palette.accent },
        { ImGuiCol_NavCursor, palette.accent },
    });
}

/// @brief Colours of tabs, docking and tables.
/// @param[in] palette  the palette.
/// @return the colour slots.
[[nodiscard]] constexpr auto layoutColors(const Palette & palette) noexcept
{
    constexpr Color TRANSPARENT{ .r = 0, .g = 0, .b = 0, .a = 0 };
    return std::to_array<ColorSlot>({
        { ImGuiCol_Tab, palette.surface_sunken },
        { ImGuiCol_TabHovered, palette.control_hover },
        { ImGuiCol_TabSelected, palette.surface },
        { ImGuiCol_TabSelectedOverline, palette.accent },
        { ImGuiCol_TabDimmed, palette.surface_sunken },
        { ImGuiCol_TabDimmedSelected, palette.surface },
        { ImGuiCol_TabDimmedSelectedOverline, palette.border },
        { ImGuiCol_DockingPreview, palette.accent.withAlpha(0.5F) },
        { ImGuiCol_DockingEmptyBg, palette.background },
        { ImGuiCol_TableHeaderBg, palette.control },
        { ImGuiCol_TableBorderStrong, palette.border },
        { ImGuiCol_TableBorderLight, palette.border.withAlpha(0.6F) },
        { ImGuiCol_TableRowBg, TRANSPARENT },
        { ImGuiCol_TableRowBgAlt, palette.text.withAlpha(0.03F) },
    });
}

} // namespace detail

/// @brief Applies a palette and the display scale to ImGui's style.
/// @param[in] palette  the colours.
/// @param[in] scale    the display scale.
void applyStyle(const Palette & palette, float scale)
{
    ImGuiStyle style;
    detail::applyMetrics(style, scale);
    std::span<ImVec4> colors{ style.Colors };
    const auto apply = [&](std::span<const detail::ColorSlot> slots)
    {
        for (const auto & [slot, color] : slots)
        {
            colors[static_cast<std::size_t>(slot)] = toVec4(color);
        }
    };
    apply(detail::surfaceColors(palette));
    apply(detail::controlColors(palette));
    apply(detail::layoutColors(palette));
    ImGui::GetStyle() = style;
}

/// Options of the ImGui backend.
struct BackendSpec
{
    std::filesystem::path settings_file; ///< Where ImGui stores the panel layout; empty: not stored.
    float font_size{ 15.0F };            ///< Interface font size at 100 % display scale.
};

/// Dear ImGui on GLFW and Vulkan: one complete backend for gfc::ui::Application.
class GlfwVulkanBackend
{
public:
    /// @brief Creates the ImGui context, loads the fonts and connects ImGui to GLFW and Vulkan.
    /// @param[in,out] platform  the GLFW platform; must outlive the backend.
    /// @param[in,out] renderer  the Vulkan renderer; must outlive the backend.
    /// @param[in]     spec      options.
    GlfwVulkanBackend(glfw::Platform & platform, vulkan::Renderer & renderer, BackendSpec spec) :
        _platform(platform),
        _renderer(renderer),
        _spec(std::move(spec)),
        _font_data{ copy(fonts::interRegular()), copy(fonts::interSemiBold()), copy(fonts::jetBrainsMono()) },
        _context(_spec, _font_data, _platform.contentScale()),
        _glfw(_platform.nativeWindow()),
        _vulkan(_renderer.handles())
    {}

    GlfwVulkanBackend(const GlfwVulkanBackend &) = delete ("the backend owns the ImGui context");
    GlfwVulkanBackend(GlfwVulkanBackend &&) = delete ("ImGui refers to the backend's font data, so it never moves");
    GlfwVulkanBackend & operator=(const GlfwVulkanBackend &) = delete ("the backend owns the ImGui context");
    GlfwVulkanBackend & operator=(GlfwVulkanBackend &&) = delete ("ImGui refers to the backend's font data, so it never moves");

    /// @brief Waits for the GPU, then shuts ImGui down (members in reverse order).
    ~GlfwVulkanBackend()
    {
        _renderer.waitIdle();
    }

    // --- Backend ------------------------------------------------------------------------------

    /// @brief Processes window system events.
    /// @return the application events.
    [[nodiscard]] std::vector<Event> pollEvents()
    {
        std::vector<Event> events = _platform.pollEvents();
        for (const Event & event : events)
        {
            if (const auto * scale = std::get_if<ContentScaleChanged>(&event))
            {
                applyStyle(palette(_theme), scale->scale);
            }
        }
        return events;
    }

    /// @brief Starts an ImGui frame.
    /// @return false if the window is minimised (then nothing is drawn and the call waits for events).
    [[nodiscard]] bool beginFrame()
    {
        if (_platform.framebufferSize().empty())
        {
            _platform.waitEvents();
            return false;
        }
        ImGuiIO & io = ImGui::GetIO();
        if (_platform.takeReleasedByDrag())
        {
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        }
        // Over a resize border the platform shows the resize cursor; ImGui must not replace it.
        if (isResize(_platform.hoveredRegion()))
        {
            io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
        }
        else
        {
            io.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
        }
        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        return true;
    }

    /// @brief Renders the ImGui frame and presents it.
    /// @param[in] clear  the background colour.
    void endFrame(Color clear)
    {
        ImGui::Render();
        if (_renderer.beginFrame(_platform.framebufferSize(), clear))
        {
            ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), _renderer.commandBuffer());
            _renderer.endFrame();
        }
    }

    /// @brief Applies a theme to the ImGui style.
    /// @param[in] theme  the theme.
    void applyTheme(ThemeKind theme)
    {
        _theme = theme;
        applyStyle(palette(theme), _platform.contentScale());
    }

    /// @brief The window controls.
    /// @return the platform's controls.
    [[nodiscard]] glfw::Platform & controls() noexcept
    {
        return _platform.controls();
    }

    /// @brief The frame clock.
    /// @return the current time.
    [[nodiscard]] std::chrono::steady_clock::time_point clock() const noexcept
    {
        return std::chrono::steady_clock::now();
    }

    // --- For ImGui layers ---------------------------------------------------------------------

    /// @brief The display scale.
    /// @return the content scale of the window.
    [[nodiscard]] float scale() const
    {
        return _platform.contentScale();
    }

    /// @brief The chrome metrics of the window.
    /// @return the title bar height and the resize border width.
    [[nodiscard]] const ChromeMetrics & chrome() const noexcept
    {
        return _platform.chromeMetrics();
    }

    /// @brief Describes the backend for the About dialog and the logs.
    /// @return e.g. "Dear ImGui 1.93.1 · GLFW (X11) · Vulkan on llvmpipe".
    [[nodiscard]] std::string description() const
    {
        return std::format("Dear ImGui {} · GLFW ({}) · Vulkan on {}",
                           IMGUI_VERSION,
                           glfw::Platform::platformName(),
                           _renderer.deviceName());
    }

private:
    /// @brief Copies embedded font data; ImGui needs it for the whole lifetime of the font atlas.
    /// @param[in] data  the font file.
    /// @return an owned copy.
    [[nodiscard]] static std::vector<std::byte> copy(std::span<const std::byte> data)
    {
        return { data.begin(), data.end() };
    }

    /// Owns the ImGui context, configured for GFC.
    struct Context
    {
        /// @brief Creates and configures the context and loads the fonts.
        /// @param[in] spec       options.
        /// @param[in] font_data  the font files, in FontRole order; must outlive the context.
        /// @param[in] scale      the display scale.
        Context(const BackendSpec & spec, std::array<std::vector<std::byte>, 3> & font_data, float scale) :
            settings_file(spec.settings_file.string())
        {
            IMGUI_CHECKVERSION();
            ImGui::CreateContext();
            ImGuiIO & io = ImGui::GetIO();
            io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable;
            io.ConfigWindowsMoveFromTitleBarOnly = true;
            io.ConfigDpiScaleFonts = true;
            io.IniFilename = settings_file.empty() ? nullptr : settings_file.c_str();
            for (std::vector<std::byte> & data : font_data)
            {
                ImFontConfig config;
                config.FontDataOwnedByAtlas = false;
                config.OversampleH = 2;
                io.Fonts->AddFontFromMemoryTTF(data.data(), static_cast<int>(data.size()), spec.font_size, &config);
            }
            ImGui::GetStyle().FontSizeBase = spec.font_size;
            applyStyle(DARK_PALETTE, scale);
        }

        Context(const Context &) = delete ("the ImGui context is unique");
        Context(Context &&) = delete ("the ImGui context is unique");
        Context & operator=(const Context &) = delete ("the ImGui context is unique");
        Context & operator=(Context &&) = delete ("the ImGui context is unique");

        /// @brief Destroys the ImGui context.
        ~Context()
        {
            ImGui::DestroyContext();
        }

        std::string settings_file; ///< Layout file; ImGui keeps a pointer to it.
    };

    /// Connects ImGui to the GLFW window.
    struct GlfwBinding
    {
        /// @brief Installs ImGui's GLFW callbacks (chained to the platform's).
        /// @param[in] window  the window.
        explicit GlfwBinding(GLFWwindow * window)
        {
            if (!ImGui_ImplGlfw_InitForVulkan(window, true))
            {
                throw std::runtime_error{ "cannot connect Dear ImGui to GLFW" };
            }
        }

        GlfwBinding(const GlfwBinding &) = delete ("the binding is unique");
        GlfwBinding(GlfwBinding &&) = delete ("the binding is unique");
        GlfwBinding & operator=(const GlfwBinding &) = delete ("the binding is unique");
        GlfwBinding & operator=(GlfwBinding &&) = delete ("the binding is unique");

        /// @brief Removes ImGui's GLFW callbacks.
        ~GlfwBinding()
        {
            ImGui_ImplGlfw_Shutdown();
        }
    };

    /// Connects ImGui to the Vulkan renderer (dynamic rendering).
    struct VulkanBinding
    {
        /// @brief Creates ImGui's pipeline and descriptor pool.
        /// @param[in] handles  the renderer's handles.
        explicit VulkanBinding(const vulkan::NativeHandles & handles) :
            color_format(handles.color_format)
        {
            ImGui_ImplVulkan_InitInfo info{};
            info.ApiVersion = handles.api_version;
            info.Instance = handles.instance;
            info.PhysicalDevice = handles.physical_device;
            info.Device = handles.device;
            info.QueueFamily = handles.queue_family;
            info.Queue = handles.queue;
            info.DescriptorPoolSize = DESCRIPTOR_POOL_SIZE;
            info.MinImageCount = handles.min_image_count;
            info.ImageCount = handles.image_count;
            info.UseDynamicRendering = true;
            info.PipelineInfoMain.PipelineRenderingCreateInfo = VkPipelineRenderingCreateInfoKHR{
                .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR,
                .pNext = nullptr,
                .viewMask = 0,
                .colorAttachmentCount = 1,
                .pColorAttachmentFormats = &color_format,
                .depthAttachmentFormat = VK_FORMAT_UNDEFINED,
                .stencilAttachmentFormat = VK_FORMAT_UNDEFINED,
            };
            info.CheckVkResultFn = [](VkResult result)
            {
                if (result != VK_SUCCESS)
                {
                    log::error("Vulkan error {} in Dear ImGui", static_cast<int>(result));
                }
            };
            if (!ImGui_ImplVulkan_Init(&info))
            {
                throw std::runtime_error{ "cannot connect Dear ImGui to Vulkan" };
            }
        }

        VulkanBinding(const VulkanBinding &) = delete ("the binding is unique");
        VulkanBinding(VulkanBinding &&) = delete ("the binding is unique");
        VulkanBinding & operator=(const VulkanBinding &) = delete ("the binding is unique");
        VulkanBinding & operator=(VulkanBinding &&) = delete ("the binding is unique");

        /// @brief Releases ImGui's GPU objects.
        ~VulkanBinding()
        {
            ImGui_ImplVulkan_Shutdown();
        }

        static constexpr std::uint32_t DESCRIPTOR_POOL_SIZE = 64; ///< Texture descriptors ImGui may allocate.
        VkFormat color_format;                                    ///< Swapchain format; ImGui keeps a pointer to it.
    };

    glfw::Platform & _platform;                       ///< The window (not owned).
    vulkan::Renderer & _renderer;                     ///< The renderer (not owned).
    BackendSpec _spec;                                ///< Options.
    std::array<std::vector<std::byte>, 3> _font_data; ///< Font files; must outlive the ImGui context.
    Context _context;                                 ///< The ImGui context.
    GlfwBinding _glfw;                                ///< ImGui ↔ GLFW.
    VulkanBinding _vulkan;                            ///< ImGui ↔ Vulkan.
    ThemeKind _theme{ ThemeKind::DARK };              ///< The active theme.
};

static_assert(Backend<GlfwVulkanBackend>);

} // namespace gfc::ui::imgui
