module;

#include "gfc/contracts.hpp"

/// A backend-neutral list of 2D drawing commands (ARC-004). GFC's own widgets, such as the node editor,
/// paint into a DrawList; a UI backend (e.g. Dear ImGui) replays it. Replacing the UI library therefore
/// does not touch any painting code.
export module gfc.ui:draw;

import std;
import :color;
import :geometry;

export namespace gfc::ui {

/// The fonts a backend provides.
enum class FontRole : std::uint8_t
{
    REGULAR,  ///< Interface text.
    SEMIBOLD, ///< Titles and headings.
    MONO,     ///< Values and numbers.
};

/// Number of FontRole values; a backend loads one font per role.
inline constexpr std::size_t FONT_ROLE_COUNT = static_cast<std::size_t>(FontRole::MONO) + 1;

/// Which corners of a rectangle are rounded.
enum class Corners : std::uint8_t
{
    NONE = 0,
    TOP = 1,
    BOTTOM = 2,
    ALL = TOP | BOTTOM,
};

/// How an outline is drawn.
struct Stroke
{
    Color color;          ///< Colour.
    float thickness{ 1 }; ///< Line width in pixels; positive.

    /// @brief Compares all members.
    /// @return true if both strokes are equal.
    [[nodiscard]] bool operator==(const Stroke &) const = default;
};

/// How a rectangle is filled.
struct Fill
{
    Color color;                     ///< Colour.
    float rounding{};                ///< Corner radius.
    Corners corners{ Corners::ALL }; ///< Which corners are rounded.

    /// @brief Compares all members.
    /// @return true if both fills are equal.
    [[nodiscard]] bool operator==(const Fill &) const = default;
};

/// How text is drawn.
struct TextStyle
{
    FontRole font{ FontRole::REGULAR }; ///< Font.
    float size{};                       ///< Font size in pixels.
    Color color;                        ///< Colour.

    /// @brief Compares all members.
    /// @return true if both styles are equal.
    [[nodiscard]] bool operator==(const TextStyle &) const = default;
};

/// A straight line.
struct LineCommand
{
    Vec2 from;     ///< Start point.
    Vec2 to;       ///< End point.
    Stroke stroke; ///< Colour and width.

    /// @brief Compares all members.
    /// @return true if both commands are equal.
    [[nodiscard]] bool operator==(const LineCommand &) const = default;
};

/// A cubic Bézier curve.
struct BezierCommand
{
    Bezier points; ///< Start, two control points, end.
    Stroke stroke; ///< Colour and width.

    /// @brief Compares all members.
    /// @return true if both commands are equal.
    [[nodiscard]] bool operator==(const BezierCommand &) const = default;
};

/// A filled rectangle.
struct FillRectCommand
{
    Rect rect; ///< Position and size.
    Fill fill; ///< Colour and rounding.

    /// @brief Compares all members.
    /// @return true if both commands are equal.
    [[nodiscard]] bool operator==(const FillRectCommand &) const = default;
};

/// An outlined rectangle with all corners rounded.
struct StrokeRectCommand
{
    Rect rect;        ///< Position and size.
    Stroke stroke;    ///< Colour and width.
    float rounding{}; ///< Corner radius.

    /// @brief Compares all members.
    /// @return true if both commands are equal.
    [[nodiscard]] bool operator==(const StrokeRectCommand &) const = default;
};

/// A filled circle.
struct FillCircleCommand
{
    Circle circle; ///< Centre and radius.
    Color color;   ///< Colour.

    /// @brief Compares all members.
    /// @return true if both commands are equal.
    [[nodiscard]] bool operator==(const FillCircleCommand &) const = default;
};

/// An outlined circle.
struct StrokeCircleCommand
{
    Circle circle; ///< Centre and radius.
    Stroke stroke; ///< Colour and width.

    /// @brief Compares all members.
    /// @return true if both commands are equal.
    [[nodiscard]] bool operator==(const StrokeCircleCommand &) const = default;
};

/// A line of text; `position` is the top-left corner of its first glyph box.
struct TextCommand
{
    Vec2 position;    ///< Top-left corner.
    TextStyle style;  ///< Font, size and colour.
    std::string text; ///< The UTF-8 text.

    /// @brief Compares all members.
    /// @return true if both commands are equal.
    [[nodiscard]] bool operator==(const TextCommand &) const = default;
};

/// Restricts all following commands to a rectangle, until the matching PopClipCommand.
struct PushClipCommand
{
    Rect rect; ///< The clip rectangle.

    /// @brief Compares all members.
    /// @return true if both commands are equal.
    [[nodiscard]] bool operator==(const PushClipCommand &) const = default;
};

/// Ends the innermost clip rectangle.
struct PopClipCommand
{
    /// @brief All pop commands are equal.
    /// @return true.
    [[nodiscard]] bool operator==(const PopClipCommand &) const = default;
};

/// One drawing command.
using DrawCommand = std::variant<LineCommand,
                                 BezierCommand,
                                 FillRectCommand,
                                 StrokeRectCommand,
                                 FillCircleCommand,
                                 StrokeCircleCommand,
                                 TextCommand,
                                 PushClipCommand,
                                 PopClipCommand>;

/// Measures text: the size of @p text in @p font at @p size pixels. Supplied by the UI backend, so GFC's
/// widgets can lay out text without knowing the font rasteriser.
using TextMeasure = std::function_ref<Vec2(FontRole font, float size, std::string_view text) const>;

/// A list of drawing commands in local coordinates (the backend adds the widget's screen origin).
class DrawList
{
public:
    /// @brief Adds a straight line.
    /// @param[in] from    start point.
    /// @param[in] to      end point.
    /// @param[in] stroke  colour and width.
    /// @pre the width is positive.
    void line(Vec2 from, Vec2 to, Stroke stroke) GFC_PRE(stroke.thickness > 0.0F)
    {
        _commands.emplace_back(LineCommand{ .from = from, .to = to, .stroke = stroke });
    }

    /// @brief Adds a cubic Bézier curve.
    /// @param[in] points  start, first control point, second control point, end.
    /// @param[in] stroke  colour and width.
    /// @pre the width is positive.
    void bezier(const Bezier & points, Stroke stroke) GFC_PRE(stroke.thickness > 0.0F)
    {
        _commands.emplace_back(BezierCommand{ .points = points, .stroke = stroke });
    }

    /// @brief Adds a filled rectangle.
    /// @param[in] rect  position and size.
    /// @param[in] fill  colour and rounding.
    void fillRect(const Rect & rect, Fill fill)
    {
        _commands.emplace_back(FillRectCommand{ .rect = rect, .fill = fill });
    }

    /// @brief Adds an outlined rectangle.
    /// @param[in] rect      position and size.
    /// @param[in] stroke    colour and width.
    /// @param[in] rounding  corner radius.
    /// @pre the width is positive.
    void strokeRect(const Rect & rect, Stroke stroke, float rounding) GFC_PRE(stroke.thickness > 0.0F)
    {
        _commands.emplace_back(StrokeRectCommand{ .rect = rect, .stroke = stroke, .rounding = rounding });
    }

    /// @brief Adds a filled circle.
    /// @param[in] circle  centre and radius.
    /// @param[in] color   colour.
    void fillCircle(Circle circle, Color color)
    {
        _commands.emplace_back(FillCircleCommand{ .circle = circle, .color = color });
    }

    /// @brief Adds an outlined circle.
    /// @param[in] circle  centre and radius.
    /// @param[in] stroke  colour and width.
    /// @pre the width is positive.
    void strokeCircle(Circle circle, Stroke stroke) GFC_PRE(stroke.thickness > 0.0F)
    {
        _commands.emplace_back(StrokeCircleCommand{ .circle = circle, .stroke = stroke });
    }

    /// @brief Adds a line of text.
    /// @param[in] position  top-left corner.
    /// @param[in] style     font, size and colour.
    /// @param[in] text      the UTF-8 text.
    void text(Vec2 position, TextStyle style, std::string text)
    {
        _commands.emplace_back(TextCommand{ .position = position, .style = style, .text = std::move(text) });
    }

    /// @brief Restricts the following commands to a rectangle.
    /// @param[in] rect  the clip rectangle.
    void pushClip(const Rect & rect)
    {
        _commands.emplace_back(PushClipCommand{ .rect = rect });
        ++_clip_depth;
    }

    /// @brief Ends the innermost clip rectangle.
    /// @pre a clip rectangle is active.
    void popClip() GFC_PRE(clipDepth() > 0)
    {
        _commands.emplace_back(PopClipCommand{});
        --_clip_depth;
    }

    /// @brief Number of clip rectangles not yet popped.
    /// @return the clip nesting depth.
    [[nodiscard]] std::size_t clipDepth() const noexcept
    {
        return _clip_depth;
    }

    /// @brief The recorded commands, in drawing order.
    /// @return a view of the commands.
    [[nodiscard]] std::span<const DrawCommand> commands() const noexcept
    {
        return _commands;
    }

    /// @brief Removes all commands, keeping the memory for the next frame.
    void clear() noexcept
    {
        _commands.clear();
        _clip_depth = 0;
    }

private:
    std::vector<DrawCommand> _commands; ///< Recorded commands.
    std::size_t _clip_depth{};          ///< Clip rectangles not yet popped.
};

} // namespace gfc::ui
