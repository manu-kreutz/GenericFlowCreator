module;

#define GLFW_INCLUDE_VULKAN // glfwGetInstanceProcAddress
#include "fonts.hpp"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>
#include <imgui_internal.h> // the text cursor's blink timer (GUI-009)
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
[[nodiscard]] ImFont & font(FontRole role) noexcept
{
    const ImVector<ImFont *> & loaded = ImGui::GetIO().Fonts->Fonts;
    const std::span<ImFont * const> fonts{ loaded.Data, static_cast<std::size_t>(loaded.Size) };
    const auto index = static_cast<std::size_t>(role);
    return index < fonts.size() ? *fonts.at(index) : *ImGui::GetFont();
}

/// @brief The start of a text for ImGui's text functions, which take the text as a [begin, end) pointer pair
/// instead of a null-terminated string; pass endOf(text) with it.
/// @param[in] text  the text.
/// @return the address of its first character.
[[nodiscard]] const char * beginOf(std::string_view text) noexcept
{
    return std::to_address(text.begin());
}

/// @brief The end of a text for ImGui's text functions (see beginOf).
/// @param[in] text  the text.
/// @return the address one past its last character.
[[nodiscard]] const char * endOf(std::string_view text) noexcept
{
    return std::to_address(text.end());
}

/// @brief Rounds a font size so that zooming does not rasterise a new glyph set for every fraction.
/// @param[in] size  the wanted size in pixels.
/// @return the size rounded to whole pixels, at least 1.
[[nodiscard]] float quantizedFontSize(float size) noexcept
{
    constexpr float SMALLEST_SIZE = 1.0F; // a glyph needs at least one pixel
    return std::max(SMALLEST_SIZE, std::round(size));
}

/// @brief Measures text (implements gfc::ui::TextMeasure).
/// @param[in] role  the font.
/// @param[in] size  the font size in pixels.
/// @param[in] text  the UTF-8 text.
/// @return width and height of the text.
[[nodiscard]] Vec2 measureText(FontRole role, float size, std::string_view text)
{
    constexpr float UNLIMITED_WIDTH = std::numeric_limits<float>::max();
    constexpr float NO_WRAPPING = 0.0F;
    const ImVec2 measured = font(role).CalcTextSizeA(size, UNLIMITED_WIDTH, NO_WRAPPING, beginOf(text), endOf(text));
    return fromImVec(measured);
}

/// Replays gfc.ui draw commands into an ImGui draw list; one overload per command type (std::visit). The
/// draw list is passed to every call, so the replayer holds only values (LNG-011).
class Replayer
{
public:
    /// @brief Prepares replaying.
    /// @param[in] origin  the screen position of the commands' origin.
    explicit Replayer(Vec2 origin) noexcept :
        _origin(origin)
    {}

    /// @brief Draws a line.
    /// @param[in,out] target  the ImGui draw list.
    /// @param[in] line  the command.
    void draw(ImDrawList & target, const LineCommand & line) const
    {
        target.AddLine(at(line.from), at(line.to), toU32(line.stroke.color), line.stroke.thickness);
    }

    /// @brief Draws a Bézier curve.
    /// @param[in,out] target  the ImGui draw list.
    /// @param[in] curve  the command.
    void draw(ImDrawList & target, const BezierCommand & curve) const
    {
        const auto & [p0, p1, p2, p3] = curve.points;
        target.AddBezierCubic(at(p0), at(p1), at(p2), at(p3), toU32(curve.stroke.color), curve.stroke.thickness);
    }

    /// @brief Draws a filled rectangle.
    /// @param[in,out] target  the ImGui draw list.
    /// @param[in] rect  the command.
    void draw(ImDrawList & target, const FillRectCommand & rect) const
    {
        const ImDrawFlags corners = cornerFlags(rect.fill.corners);
        target.AddRectFilled(at(rect.rect.min), at(rect.rect.max), toU32(rect.fill.color), rect.fill.rounding, corners);
    }

    /// @brief Draws an outlined rectangle.
    /// @param[in,out] target  the ImGui draw list.
    /// @param[in] rect  the command.
    void draw(ImDrawList & target, const StrokeRectCommand & rect) const
    {
        target.AddRect(at(rect.rect.min), at(rect.rect.max), toU32(rect.stroke.color), rect.rounding, rect.stroke.thickness);
    }

    /// @brief Draws a filled circle.
    /// @param[in,out] target  the ImGui draw list.
    /// @param[in] circle  the command.
    void draw(ImDrawList & target, const FillCircleCommand & circle) const
    {
        target.AddCircleFilled(at(circle.circle.center), circle.circle.radius, toU32(circle.color));
    }

    /// @brief Draws an outlined circle.
    /// @param[in,out] target  the ImGui draw list.
    /// @param[in] circle  the command.
    void draw(ImDrawList & target, const StrokeCircleCommand & circle) const
    {
        constexpr int AUTOMATIC_SEGMENTS = 0;
        const ImU32 color = toU32(circle.stroke.color);
        target.AddCircle(at(circle.circle.center), circle.circle.radius, color, AUTOMATIC_SEGMENTS, circle.stroke.thickness);
    }

    /// @brief Draws text; text below MIN_TEXT_SIZE is unreadable and skipped.
    /// @param[in,out] target  the ImGui draw list.
    /// @param[in] text  the command.
    void draw(ImDrawList & target, const TextCommand & text) const
    {
        if (text.style.size < MIN_TEXT_SIZE || text.text.empty())
        {
            return;
        }
        const std::string_view content = text.text;
        const float size = quantizedFontSize(text.style.size);
        const ImU32 color = toU32(text.style.color);
        target.AddText(&font(text.style.font), size, at(text.position), color, beginOf(content), endOf(content));
    }

    /// @brief Starts clipping.
    /// @param[in,out] target  the ImGui draw list.
    /// @param[in] clip  the command.
    void draw(ImDrawList & target, const PushClipCommand & clip) const
    {
        constexpr bool INTERSECT_WITH_CURRENT = true;
        target.PushClipRect(at(clip.rect.min), at(clip.rect.max), INTERSECT_WITH_CURRENT);
    }

    /// @brief Ends clipping.
    /// @param[in,out] target  the ImGui draw list.
    /// @param[in] clip  the command (no data).
    static void draw(ImDrawList & target, const PopClipCommand & clip)
    {
        static_cast<void>(clip);
        target.PopClipRect();
    }

private:
    static constexpr float MIN_TEXT_SIZE = 3.0F; ///< Smallest drawn font size in pixels.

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

    Vec2 _origin; ///< Screen position of the origin.
};

/// @brief Replays a gfc.ui draw list into an ImGui draw list.
/// @param[in]     list    the commands, in coordinates relative to @p origin.
/// @param[in,out] target  the ImGui draw list (e.g. of the current window).
/// @param[in]     origin  the screen position of the list's origin.
void replay(const DrawList & list, ImDrawList & target, Vec2 origin)
{
    const Replayer replayer{ origin };
    const auto draw_command = [&](const auto & command)
    {
        replayer.draw(target, command);
    };
    for (const DrawCommand & command : list.commands())
    {
        std::visit(draw_command, command);
    }
}

namespace detail {

/// @brief Sets ImGui's sizes, roundings and spacings (Walnut-inspired: flat, thin borders, small rounding).
/// @param[in,out] style  the style.
/// @param[in]     scale  the display scale.
void applyMetrics(ImGuiStyle & style, float scale)
{
    // Design values in unscaled pixels; ScaleAllSizes adapts them to the display.
    constexpr ImVec2 WINDOW_PADDING{ 10.0F, 10.0F };
    constexpr ImVec2 FRAME_PADDING{ 8.0F, 5.0F }; // inside buttons and input fields
    constexpr ImVec2 ITEM_SPACING{ 8.0F, 6.0F };  // between widgets
    constexpr ImVec2 INNER_SPACING{ 6.0F, 4.0F }; // within a widget and in table cells
    constexpr float SCROLLBAR_WIDTH = 12.0F;
    constexpr float GRAB_MIN_SIZE = 10.0F; // slider and scrollbar grabs
    constexpr float HAIRLINE = 1.0F;       // the only border width: flat, thin borders
    constexpr float NO_BORDER = 0.0F;
    constexpr float PANEL_ROUNDING = 6.0F;   // windows, popups, scrollbars
    constexpr float CONTROL_ROUNDING = 4.0F; // frames, grabs, tabs
    style.WindowPadding = WINDOW_PADDING;
    style.FramePadding = FRAME_PADDING;
    style.ItemSpacing = ITEM_SPACING;
    style.ItemInnerSpacing = INNER_SPACING;
    style.CellPadding = INNER_SPACING;
    style.ScrollbarSize = SCROLLBAR_WIDTH;
    style.GrabMinSize = GRAB_MIN_SIZE;
    style.WindowBorderSize = HAIRLINE;
    style.ChildBorderSize = HAIRLINE;
    style.PopupBorderSize = HAIRLINE;
    style.FrameBorderSize = NO_BORDER;
    style.TabBorderSize = NO_BORDER;
    style.WindowRounding = PANEL_ROUNDING;
    style.ChildRounding = PANEL_ROUNDING;
    style.FrameRounding = CONTROL_ROUNDING;
    style.PopupRounding = PANEL_ROUNDING;
    style.ScrollbarRounding = PANEL_ROUNDING;
    style.GrabRounding = CONTROL_ROUNDING;
    style.TabRounding = CONTROL_ROUNDING;
    style.WindowMenuButtonPosition = ImGuiDir_None;
    style.DockingSeparatorSize = HAIRLINE;
    style.ScaleAllSizes(scale);
    style.FontScaleDpi = scale;
}

/// One entry of a colour table: an ImGui colour slot and its colour.
using ColorSlot = std::pair<ImGuiCol, Color>;

/// @brief Colours of text, windows, frames and title bars.
/// @param[in] palette  the palette.
/// @return the colour slots.
[[nodiscard]] constexpr auto surfaceColors(const Palette & palette)
{
    constexpr Color TRANSPARENT{ .r = 0, .g = 0, .b = 0, .a = 0 };
    constexpr Color BLACK{};           // opaque black, dims the window behind modal dialogs
    constexpr float HOVER_TINT = 0.3F; // share of the muted text colour in a hovered scrollbar grab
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
        { ImGuiCol_ScrollbarGrabHovered, mix(palette.control_hover, palette.text_muted, HOVER_TINT) },
        { ImGuiCol_ScrollbarGrabActive, palette.text_muted },
        { ImGuiCol_ModalWindowDimBg, BLACK.withAlpha(opacity::MEDIUM) },
    });
}

/// @brief Colours of buttons, headers, separators and other controls.
/// @param[in] palette  the palette.
/// @return the colour slots.
[[nodiscard]] constexpr auto controlColors(const Palette & palette)
{
    constexpr float ACTIVE_TINT = 0.2F; // share of the text colour in a dragged slider grab
    constexpr Color TRANSPARENT{ .r = 0, .g = 0, .b = 0, .a = 0 };
    return std::to_array<ColorSlot>({
        { ImGuiCol_CheckMark, palette.accent },
        { ImGuiCol_SliderGrab, palette.accent },
        { ImGuiCol_SliderGrabActive, mix(palette.accent, palette.text, ACTIVE_TINT) },
        { ImGuiCol_Button, palette.control },
        { ImGuiCol_ButtonHovered, palette.control_hover },
        { ImGuiCol_ButtonActive, palette.accent.withAlpha(opacity::STRONG) },
        { ImGuiCol_Header, palette.accent.withAlpha(opacity::SOFT) },
        { ImGuiCol_HeaderHovered, palette.control_hover },
        { ImGuiCol_HeaderActive, palette.accent.withAlpha(opacity::MEDIUM) },
        { ImGuiCol_Separator, palette.border },
        { ImGuiCol_SeparatorHovered, palette.accent.withAlpha(opacity::STRONG) },
        { ImGuiCol_SeparatorActive, palette.accent },
        { ImGuiCol_ResizeGrip, TRANSPARENT },
        { ImGuiCol_ResizeGripHovered, palette.accent.withAlpha(opacity::MEDIUM) },
        { ImGuiCol_ResizeGripActive, palette.accent },
        { ImGuiCol_InputTextCursor, palette.text },
        { ImGuiCol_TextLink, palette.accent },
        { ImGuiCol_TextSelectedBg, palette.accent.withAlpha(opacity::MEDIUM) },
        { ImGuiCol_TreeLines, palette.border },
        { ImGuiCol_DragDropTarget, palette.accent },
        { ImGuiCol_NavCursor, palette.accent },
    });
}

/// @brief Colours of tabs, docking and tables.
/// @param[in] palette  the palette.
/// @return the colour slots.
[[nodiscard]] constexpr auto layoutColors(const Palette & palette)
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
        { ImGuiCol_DockingPreview, palette.accent.withAlpha(opacity::MEDIUM) },
        { ImGuiCol_DockingEmptyBg, palette.background },
        { ImGuiCol_TableHeaderBg, palette.control },
        { ImGuiCol_TableBorderStrong, palette.border },
        { ImGuiCol_TableBorderLight, palette.border.withAlpha(opacity::STRONG) },
        { ImGuiCol_TableRowBg, TRANSPARENT },
        { ImGuiCol_TableRowBgAlt, palette.text.withAlpha(opacity::FAINT) },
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
            colors.at(static_cast<std::size_t>(slot)) = toVec4(color);
        }
    };
    apply(detail::surfaceColors(palette));
    apply(detail::controlColors(palette));
    apply(detail::layoutColors(palette));
    ImGui::GetStyle() = style;
}

/// @brief The time until Dear ImGui's text cursor next appears or disappears. ImGui shows it while
/// fmod(timer, 1.2 s) <= 0.8 s, and always while the timer is not positive (it starts at −0.3 s after input).
/// @param[in] timer  the blink timer of the active text field, in seconds.
/// @return the seconds until the cursor changes, at least 0.
[[nodiscard]] float cursorBlinkChangeIn(float timer) noexcept
{
    constexpr float VISIBLE = 0.8F; // visible part of a blink period
    constexpr float PERIOD = 1.2F;  // one blink: visible, then hidden
    if (timer < VISIBLE)
    {
        return VISIBLE - timer; // still in the first visible part, or in the pause after input
    }
    const float phase = std::fmod(timer, PERIOD);
    return phase <= VISIBLE ? VISIBLE - phase : PERIOD - phase;
}

/// @brief Tells whether a key or mouse button is held that keeps an interaction running: a drag, a pan,
/// a box selection or held arrow keys. Modifier keys alone do not count.
/// @return true if such a button or key is down.
[[nodiscard]] bool interactionHeld()
{
    if (ImGui::IsAnyMouseDown())
    {
        return true;
    }
    const auto is_modifier = [](ImGuiKey key)
    {
        return (key >= ImGuiKey_LeftCtrl && key <= ImGuiKey_RightSuper)
               || (key >= ImGuiKey_ReservedForModCtrl && key <= ImGuiKey_ReservedForModSuper);
    };
    for (int index = ImGuiKey_NamedKey_BEGIN; index < ImGuiKey_NamedKey_END; ++index)
    {
        const auto key = static_cast<ImGuiKey>(index);
        if (!is_modifier(key) && ImGui::IsKeyDown(key))
        {
            return true;
        }
    }
    return false;
}

/// Interface font size in pixels at 100 % display scale: the size the theme's spacing is designed for.
inline constexpr float DEFAULT_FONT_SIZE = 15.0F;

/// Options of the ImGui backend.
struct BackendSpec
{
    std::filesystem::path settings_file;  ///< Where ImGui stores the panel layout; empty: not stored.
    float font_size{ DEFAULT_FONT_SIZE }; ///< Interface font size at 100 % display scale.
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
        _glfw(std::in_place, _platform.nativeWindow()),
        _vulkan(std::in_place, _renderer.handles())
    {}

    GlfwVulkanBackend(const GlfwVulkanBackend &) = delete ("the backend owns the ImGui context");
    GlfwVulkanBackend(GlfwVulkanBackend &&) = delete ("ImGui refers to the backend's font data and needs a fixed address");
    GlfwVulkanBackend & operator=(const GlfwVulkanBackend &) = delete ("the backend owns the ImGui context");
    GlfwVulkanBackend & operator=(GlfwVulkanBackend &&) = delete ("ImGui refers to the backend's font data and needs a fixed address");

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
            if (const auto scale = core::alternative<ContentScaleChanged>(event))
            {
                applyStyle(palette(_theme), scale->scale);
            }
        }
        return events;
    }

    /// @brief Sleeps until input arrives or the wait ends (GUI-009).
    /// @param[in] wait  zero: return at once; a duration: wait at most that long; std::nullopt: wait for input.
    static void waitEvents(FrameWait wait)
    {
        glfw::Platform::waitEvents(wait);
    }

    /// @brief Tells once whether input arrived since the last call, and remembers when for the hover delays.
    /// @return true if the window system reported input.
    [[nodiscard]] bool takeInput()
    {
        const bool input = _platform.takeInput();
        if (input)
        {
            _last_input = clock();
        }
        return input;
    }

    /// @brief When Dear ImGui itself needs the next frame: at once while a button or key is held; else
    /// once the hover delays after the last input have passed (tooltips), or when the text cursor blinks.
    /// @return zero, a delay, or std::nullopt if ImGui needs no frame without input.
    [[nodiscard]] FrameWait nextFrameIn() const
    {
        if (interactionHeld())
        {
            return FrameClock::duration::zero();
        }
        // One frame late enough for every hover delay, plus a little, so the frame lands after it.
        constexpr std::chrono::milliseconds MARGIN{ 20 };
        const auto to_duration = [](float seconds)
        {
            return std::chrono::duration_cast<FrameClock::duration>(std::chrono::duration<float>{ seconds });
        };
        FrameWait wait;
        const ImGuiStyle & style = ImGui::GetStyle();
        const FrameClock::duration hover_delay =
            to_duration(std::max({ style.HoverDelayNormal, style.HoverDelayShort, style.HoverStationaryDelay })) + MARGIN;
        if (const FrameClock::duration since_input = clock() - _last_input; since_input < hover_delay)
        {
            wait = hover_delay - since_input;
        }
        const ImGuiContext & context = *ImGui::GetCurrentContext();
        const ImGuiInputTextState & text = context.InputTextState;
        if (ImGui::GetIO().ConfigInputTextCursorBlink && text.ID != 0 && text.ID == context.ActiveId)
        {
            const FrameClock::duration blink = to_duration(cursorBlinkChangeIn(text.CursorAnim)) + MARGIN;
            wait = wait.has_value() ? std::min(*wait, blink) : blink;
        }
        return wait;
    }

    /// @brief Starts an ImGui frame.
    /// @return false if the window is minimised (then nothing is drawn and the call waits for events).
    [[nodiscard]] bool beginFrame()
    {
        if (_platform.framebufferSize().empty())
        {
            glfw::Platform::waitEvents(std::nullopt);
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
    [[nodiscard]] static std::chrono::steady_clock::time_point clock() noexcept
    {
        return std::chrono::steady_clock::now();
    }

    /// @brief Tells whether nothing can be drawn because the graphics device was lost.
    /// @return true until restoreGraphics() succeeds.
    [[nodiscard]] bool graphicsLost() const noexcept
    {
        return _renderer.lost() || !_vulkan.has_value();
    }

    /// @brief Replaces the lost graphics device and connects ImGui to the new one. Windows, layout and focus belong
    /// to the ImGui context and stay; ImGui uploads its fonts again with the next frame.
    /// @return an empty value, or why there is no graphics device now.
    [[nodiscard]] std::expected<void, std::string> restoreGraphics()
    {
        _renderer.waitIdle(); // if only the surface was lost, the device still draws
        _vulkan.reset();      // before the renderer: it holds objects of the device
        _glfw.reset();        // ImGui forgets its window when the connection to Vulkan ends
        if (auto restored = _renderer.restore(_platform.framebufferSize()); !restored.has_value())
        {
            return restored;
        }
        try
        {
            _glfw.emplace(_platform.nativeWindow());
            _vulkan.emplace(_renderer.handles());
        }
        catch (const std::runtime_error & error)
        {
            return std::unexpected{ std::string{ error.what() } };
        }
        // Keys and buttons that were held may have been released meanwhile, and what was pressed since the last
        // frame would act on something the user could not see.
        ImGuiIO & io = ImGui::GetIO();
        io.ClearEventsQueue();
        io.ClearInputKeys();
        io.ClearInputMouse();
        return {};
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
        Context(const BackendSpec & spec, std::array<std::vector<std::byte>, FONT_ROLE_COUNT> & font_data, float scale) :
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
        explicit GlfwBinding(GLFWwindow & window)
        {
            constexpr bool CHAIN_CALLBACKS = true; // keep the platform's callbacks and call them after ImGui's
            if (!ImGui_ImplGlfw_InitForVulkan(&window, CHAIN_CALLBACKS))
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
            loadFunctions(handles);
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

        /// @brief Gives ImGui the Vulkan functions, found through GLFW: GFC does not link the Vulkan loader.
        /// @param[in] handles  the renderer's handles.
        /// @throws std::runtime_error if the driver lacks a function.
        static void loadFunctions(const vulkan::NativeHandles & handles)
        {
            VkInstance instance = handles.instance;
            // A C function pointer (no captures); ImGui passes the instance back as untyped user data.
            const auto load = [](const char * name, void * user_data)
            {
                return glfwGetInstanceProcAddress(static_cast<VkInstance>(user_data), name);
            };
            if (!ImGui_ImplVulkan_LoadFunctions(handles.api_version, load, instance))
            {
                throw std::runtime_error{ "the graphics driver lacks Vulkan functions: update the graphics driver" };
            }
        }

        static constexpr std::uint32_t DESCRIPTOR_POOL_SIZE = 64; ///< Texture descriptors ImGui may allocate.
        VkFormat color_format;                                    ///< Swapchain format; ImGui keeps a pointer to it.
    };

    glfw::Platform & _platform;                                     ///< The window (not owned).
    vulkan::Renderer & _renderer;                                   ///< The renderer (not owned).
    BackendSpec _spec;                                              ///< Options.
    std::array<std::vector<std::byte>, FONT_ROLE_COUNT> _font_data; ///< Font files; must outlive the ImGui context.
    Context _context;                                               ///< The ImGui context.
    std::optional<GlfwBinding> _glfw;                               ///< ImGui ↔ GLFW; empty without a graphics device.
    std::optional<VulkanBinding> _vulkan;                           ///< ImGui ↔ Vulkan; empty without a graphics device.
    ThemeKind _theme{ ThemeKind::DARK };                            ///< The active theme.
    FrameClock::time_point _last_input{ clock() };                  ///< When input last arrived (hover delays).
};

static_assert(Backend<GlfwVulkanBackend>);

} // namespace gfc::ui::imgui
