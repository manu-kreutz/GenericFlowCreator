module;

#include "gfc/contracts.hpp"

// Paints the node editor into a backend-neutral draw list: grid, links, nodes and the selection box, in
// the style of the README hero images (GUI-002, GUI-003).
export module gfc.editor:painter;

import std;
import gfc.core;
import gfc.model;
import gfc.ui;
import :canvas;
import :hit_test;
import :node_view;
import :state;

export namespace gfc::editor {

/// Whether a dragged link could be made where it is (GUI-004).
enum class LinkVerdict : std::uint8_t
{
    OPEN,    ///< Not over a pin yet.
    FITS,    ///< Over a pin it may be linked to.
    REFUSED, ///< Over a pin it may not be linked to; the session tells why.
};

/// A link being dragged, as painted: from the pin it started at to the pointer or the target pin.
struct LinkPreview
{
    ui::Vec2 from;       ///< Start, canvas coordinates (the pin centre).
    ui::Vec2 to;         ///< End, canvas coordinates (the pointer, or the target pin's centre).
    LinkVerdict verdict; ///< Whether it may be made.
};

/// Pointer feedback drawn on top of the scene.
struct Overlay
{
    std::optional<std::size_t> hovered_node;   ///< Node view under the pointer.
    std::optional<std::size_t> hovered_link;   ///< Link under the pointer.
    std::optional<model::PinRef> hovered_pin;  ///< Pin under the pointer.
    std::optional<ui::Rect> selection_box;     ///< Rubber band in canvas coordinates.
    std::optional<LinkPreview> dragged_link;   ///< The link being dragged out of a pin or re-wired.
    std::optional<model::PinRef> rewired_link; ///< The input pin of the link whose end is being moved: drawn only as the preview.
};


/// @brief Picks the colour of a severity.
/// @param[in] severity  the severity.
/// @param[in] palette   the palette.
/// @return the warning, error or muted text colour.
[[nodiscard]] constexpr ui::Color severityColor(core::Severity severity, const ui::Palette & palette) noexcept
{
    switch (severity) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
    {
    case core::Severity::ERROR:
        return palette.error;
    case core::Severity::WARNING:
        return palette.warning;
    case core::Severity::INFO:
        return palette.text_muted;
    }
    std::unreachable();
}

/// @brief Picks the colour of a node status.
/// @param[in] status   the status.
/// @param[in] palette  the palette.
/// @return the success, warning, error or muted colour.
[[nodiscard]] constexpr ui::Color statusColor(NodeStatus status, const ui::Palette & palette) noexcept
{
    switch (status) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
    {
    case NodeStatus::OK:
        return palette.success;
    case NodeStatus::WARNING:
        return palette.warning;
    case NodeStatus::ERROR:
        return palette.error;
    case NodeStatus::UNEVALUATED:
        return palette.text_muted;
    }
    std::unreachable();
}

/// Where a node is drawn in the editor view. Node views are laid out in unzoomed node-local units; this
/// maps them to view coordinates, so painting code never repeats the zoom arithmetic. A value: it keeps
/// the node's size, not the node view (LNG-011).
class PlacedNode
{
public:
    /// @brief Places a node.
    /// @param[in] view    the node view; only its size is kept.
    /// @param[in] origin  its top-left corner in view coordinates.
    /// @param[in] zoom    the zoom factor.
    /// @pre the zoom factor is positive.
    PlacedNode(const NodeView & view, ui::Vec2 origin, float zoom) GFC_PRE(zoom > 0.0F) :
        _size(view.size),
        _origin(origin),
        _zoom(zoom)
    {}

    /// @brief The zoom factor.
    /// @return the factor from node-local units to view pixels.
    [[nodiscard]] float zoom() const noexcept
    {
        return _zoom;
    }

    /// @brief The width of the node in node-local units.
    /// @return the unzoomed width.
    [[nodiscard]] float width() const noexcept
    {
        return _size.x;
    }

    /// @brief Scales a node-local length to view pixels.
    /// @param[in] length  the unzoomed length.
    /// @return the length in view pixels.
    [[nodiscard]] float scaled(float length) const noexcept
    {
        return length * _zoom;
    }

    /// @brief Maps a node-local point to view coordinates.
    /// @param[in] local  the point relative to the node's top-left corner, unzoomed.
    /// @return the point in view coordinates.
    [[nodiscard]] ui::Vec2 at(ui::Vec2 local) const noexcept
    {
        return _origin + (local * _zoom);
    }

    /// @brief Maps a node-local rectangle to view coordinates.
    /// @param[in] local  the rectangle relative to the node's top-left corner, unzoomed.
    /// @return the rectangle in view coordinates.
    [[nodiscard]] ui::Rect at(const ui::Rect & local) const noexcept
    {
        return { .min = at(local.min), .max = at(local.max) };
    }

    /// @brief The whole node in view coordinates.
    /// @return the node rectangle.
    [[nodiscard]] ui::Rect rect() const noexcept
    {
        return at(ui::Rect::fromSize({}, _size));
    }

private:
    ui::Vec2 _size;   ///< Size in node-local units.
    ui::Vec2 _origin; ///< Top-left corner in view coordinates.
    float _zoom;      ///< Node-local units to view pixels.
};

/// Paints the editor view into a draw list it owns. The palette and sizes are given once; `paint` draws
/// one frame in layers (background, grid, links, nodes, selection box) and hands the list over.
class Painter
{
public:
    /// @brief Prepares painting.
    /// @param[in] palette  the colours.
    /// @param[in] style    the node sizes.
    Painter(const ui::Palette & palette, const NodeStyle & style) :
        _palette(palette),
        _style(style)
    {}

    /// @brief Paints the whole editor view.
    /// @param[in] scene      the drawn flow.
    /// @param[in] state      canvas and selection.
    /// @param[in] overlay    pointer feedback.
    /// @param[in] view_size  the size of the view.
    /// @return the drawing commands in view coordinates.
    [[nodiscard]] ui::DrawList paint(const Scene & scene, const EditorState & state, const Overlay & overlay, ui::Vec2 view_size) &&
    {
        const ui::Rect view_rect = ui::Rect::fromSize({}, view_size);
        list().pushClip(view_rect);
        list().fillRect(view_rect, { .color = _palette.background });
        paintGrid(state.canvas, view_size);
        const ui::Rect visible = state.canvas.visible(view_size);
        paintLinks(scene, state, overlay, visible);
        if (state.canvas.zoom() >= DETAIL_ZOOM)
        {
            paintLinkLabels(scene, state, overlay.rewired_link, visible);
        }
        paintNodes(scene, state, overlay, visible);
        if (!overlay.rewired_link.has_value())
        {
            paintLinkHandles(scene, state);
        }
        if (overlay.dragged_link.has_value())
        {
            paintLinkPreview(*overlay.dragged_link, state.canvas);
        }
        if (overlay.selection_box.has_value())
        {
            paintSelectionBox(state.canvas.toView(*overlay.selection_box));
        }
        list().popClip();
        return std::move(_list);
    }

private:
    static constexpr float MIN_GRID_SPACING = 12.0F;      ///< Closest grid dots in view pixels.
    static constexpr float SHADOW_OFFSET = 3.0F;          ///< Downward shift of the node shadow.
    static constexpr float BADGE_ROUNDING = 4.0F;         ///< Corner radius of a badge.
    static constexpr float HOVER_GROWTH = 1.3F;           ///< Size factor of the hovered pin.
    static constexpr float HIGHLIGHT_GROWTH = 1.4F;       ///< Width factor of highlighted links.
    static constexpr float LINK_HIGHLIGHT_TINT = 0.35F;   ///< Share of the text colour in a highlighted link.
    static constexpr float GRID_DOT_PER_ZOOM = 2.4F;      ///< Grid dot size at zoom 1.
    static constexpr float GRID_DOT_MIN = 1.2F;           ///< Smallest grid dot, so the grid stays visible.
    static constexpr float GRID_DOT_MAX = 3.0F;           ///< Largest grid dot, so the grid stays quiet.
    static constexpr float SELECTION_GAP = 1.5F;          ///< Space between a selected node and its accent ring.
    static constexpr float SELECTION_WIDTH = 2.0F;        ///< Width of the accent ring of a selected node.
    static constexpr float LINKED_PIN_BORDER = 2.0F;      ///< Width of the surface-coloured border of a linked pin.
    static constexpr float OPEN_PIN_RING = 1.5F;          ///< Width of the ring of an open (unlinked) pin.
    static constexpr float SELECTION_BOX_ROUNDING = 2.0F; ///< Corner radius of the rubber band.
    static constexpr float HANDLE_GROWTH = 1.5F;          ///< Size factor of the end handles of the selected link.

    /// How a link is drawn.
    enum class LinkLook : std::uint8_t
    {
        NORMAL,      ///< In the link colour.
        HIGHLIGHTED, ///< Hovered or attached to a selected node: brighter and wider.
        SELECTED,    ///< The selected link: in the accent colour and wider.
    };

    /// How a pin is drawn.
    enum class PinLook : std::uint8_t
    {
        OPEN,   ///< No link ends here: a ring.
        LINKED, ///< A link ends here: filled.
    };

    /// How a node is emphasised.
    struct Emphasis
    {
        bool selected{}; ///< The node is selected.
        bool hovered{};  ///< The pointer is over the node.
    };

    /// @brief The draw list.
    /// @return the draw list given at construction.
    [[nodiscard]] ui::DrawList & list() noexcept
    {
        return _list;
    }

    /// @brief The distance between grid dots in view pixels; doubles when zoomed out so the dots never crowd.
    /// @param[in] zoom  the zoom factor.
    /// @return the grid spacing, at least MIN_GRID_SPACING.
    [[nodiscard]] float gridSpacing(float zoom) const noexcept
    {
        float spacing = _style.grid_spacing * zoom;
        while (spacing < MIN_GRID_SPACING)
        {
            spacing *= 2.0F;
        }
        return spacing;
    }

    /// @brief The first grid line at or before the view's edge.
    /// @param[in] offset   the canvas offset along one axis.
    /// @param[in] spacing  the grid spacing.
    /// @return the view coordinate of the first grid line, one spacing outside the view.
    [[nodiscard]] static float gridStart(float offset, float spacing) noexcept
    {
        return std::fmod(offset, spacing) - spacing;
    }

    /// @brief Paints the dot grid.
    /// @param[in] canvas     the view transform.
    /// @param[in] view_size  the size of the view.
    void paintGrid(const Canvas & canvas, ui::Vec2 view_size)
    {
        const float spacing = gridSpacing(canvas.zoom());
        const float dot = std::clamp(GRID_DOT_PER_ZOOM * canvas.zoom(), GRID_DOT_MIN, GRID_DOT_MAX);
        const ui::Vec2 dot_size{ .x = dot, .y = dot };
        const ui::Fill fill{ .color = _palette.grid, .rounding = dot * 0.5F };
        const ui::Vec2 first{ .x = gridStart(canvas.offset().x, spacing), .y = gridStart(canvas.offset().y, spacing) };
        // The dots run from the first grid line to one spacing past the view's far edge. Per axis, the k-th line
        // (k ≥ 0) lies at first + k · spacing, so the line count is ⌈(view_size + spacing − first) / spacing⌉.
        const ui::Vec2 one_more{ .x = spacing, .y = spacing };
        const ui::Vec2 covered = view_size + one_more - first;
        const auto lines = [spacing](float length)
        {
            return static_cast<int>(std::ceil(length / spacing));
        };
        const int rows = lines(covered.y);
        const int columns = lines(covered.x);
        for (int row = 0; row < rows; ++row)
        {
            for (int column = 0; column < columns; ++column)
            {
                const ui::Vec2 position{
                    .x = first.x + (static_cast<float>(column) * spacing),
                    .y = first.y + (static_cast<float>(row) * spacing),
                };
                list().fillRect(ui::Rect::fromSize(position, dot_size), fill);
            }
        }
    }

    /// @brief Paints the visible links; the selected link, links of selected nodes and the hovered link are
    /// highlighted, and a typed link whose checks fail takes the colour of its state.
    /// @param[in] scene    the drawn flow.
    /// @param[in] state    canvas and selection.
    /// @param[in] overlay  the link under the pointer and the link being re-wired (not drawn).
    /// @param[in] visible  the visible canvas area.
    void paintLinks(const Scene & scene, const EditorState & state, const Overlay & overlay, const ui::Rect & visible)
    {
        // Half a line sticks out of its curve; the width of the thickest line keeps it painted at the view's edge.
        const ui::Rect area = visible.expanded(_style.link_thickness * HIGHLIGHT_GROWTH);
        for (const auto [index, link] : core::indexed(scene.links))
        {
            const auto curve = scene.curve(index);
            if (!curve.has_value() || !curveBounds(*curve).overlaps(area) || overlay.rewired_link == link.to)
            {
                continue;
            }
            const bool highlighted =
                overlay.hovered_link == index || state.selection.contains(link.from.node) || state.selection.contains(link.to.node);
            const LinkLook look = linkLook(state.selected_link == link.to, highlighted);
            list().bezier(state.canvas.toView(*curve), linkStroke(look, linkColor(scene.linkView(index)), state.canvas.zoom()));
        }
    }

    /// @brief Picks how a link is drawn.
    /// @param[in] selected     whether the link is selected.
    /// @param[in] highlighted  whether it is hovered or attached to a selected node.
    /// @return SELECTED before HIGHLIGHTED before NORMAL.
    [[nodiscard]] static constexpr LinkLook linkLook(bool selected, bool highlighted) noexcept
    {
        if (selected)
        {
            return LinkLook::SELECTED;
        }
        return highlighted ? LinkLook::HIGHLIGHTED : LinkLook::NORMAL;
    }

    /// @brief The colour of a link: its state's colour when a check failed, else the link colour.
    /// @param[in] view  the view of the link, if it has one.
    /// @return the colour.
    [[nodiscard]] ui::Color linkColor(core::OptionalRef<LinkView> view) const noexcept
    {
        const auto failed = [](const LinkView & link)
        {
            return link.status == NodeStatus::WARNING || link.status == NodeStatus::ERROR;
        };
        if (!view.has_value() || !failed(*view))
        {
            return _palette.link;
        }
        return statusColor(view->status, _palette);
    }

    /// @brief Paints the labels of the links as pills in the middle of their curves, e.g. the cable type
    /// and length; the border takes the colour of the link's state.
    /// @param[in] scene    the drawn flow.
    /// @param[in] state    canvas and selection.
    /// @param[in] rewired  the link being re-wired, whose label is not drawn.
    /// @param[in] visible  the visible canvas area.
    void paintLinkLabels(const Scene & scene,
                         const EditorState & state,
                         const std::optional<model::PinRef> & rewired,
                         const ui::Rect & visible)
    {
        const float zoom = state.canvas.zoom();
        for (const auto [index, link] : core::indexed(scene.links))
        {
            const auto rect = scene.labelRect(index);
            if (!rect.has_value() || !rect->overlaps(visible) || rewired == link.to)
            {
                continue;
            }
            const auto view = scene.linkView(index);
            const ui::Rect pill = state.canvas.toView(*rect);
            const float rounding = pill.size().y * 0.5F; // fully round ends
            const ui::Color border = state.selected_link == link.to ? _palette.accent : linkColor(view);
            list().fillRect(pill, { .color = _palette.surface, .rounding = rounding });
            list().strokeRect(pill, { .color = border }, rounding);
            const ui::Vec2 text = pill.min + (ui::Vec2{ .x = _style.link_label_padding, .y = _style.link_label_margin } * zoom);
            list().text(text, { .font = ui::FontRole::REGULAR, .size = _style.text_size * zoom, .color = _palette.text }, view->label);
        }
    }

    /// @brief Paints handles on both ends of the selected link, which can be dragged to another pin. They
    /// cover the pins, so they are drawn after the nodes.
    /// @param[in] scene  the drawn flow.
    /// @param[in] state  canvas and selection.
    void paintLinkHandles(const Scene & scene, const EditorState & state)
    {
        if (!state.selected_link.has_value())
        {
            return;
        }
        const float radius = _style.pin_radius * HANDLE_GROWTH * state.canvas.zoom();
        for (const auto & end : { scene.pinCenter(state.selected_link.value()), selectedSource(scene, *state.selected_link) })
        {
            if (end.has_value())
            {
                const ui::Circle handle{ .center = state.canvas.toView(*end), .radius = radius };
                list().fillCircle(handle, _palette.accent);
                list().strokeCircle(handle, { .color = _palette.surface, .thickness = LINKED_PIN_BORDER * state.canvas.zoom() });
            }
        }
    }

    /// @brief The output end of a link.
    /// @param[in] scene  the drawn flow.
    /// @param[in] to     the input pin of the link.
    /// @return the centre of its output pin, or std::nullopt if the link or the pin does not exist.
    [[nodiscard]] static std::optional<ui::Vec2> selectedSource(const Scene & scene, const model::PinRef & to)
    {
        const auto source_of = [&scene](std::size_t link)
        {
            return scene.pinCenter(scene.links.at(link).from);
        };
        return scene.findLink(to).and_then(source_of);
    }

    /// @brief Paints a link being dragged: in the link colour while open, in the success colour over a pin it
    /// fits and in the error colour over a pin it does not fit (GUI-004). The curve leaves the left end to the
    /// right, like a link from an output, whichever end was dragged.
    /// @param[in] preview  the dragged link.
    /// @param[in] canvas   pan and zoom.
    void paintLinkPreview(const LinkPreview & preview, const Canvas & canvas)
    {
        const bool forward = preview.from.x <= preview.to.x;
        const ui::Vec2 left = forward ? preview.from : preview.to;
        const ui::Vec2 right = forward ? preview.to : preview.from;
        const ui::Bezier curve = canvas.toView(linkCurve(left, right));
        const ui::Color color = previewColor(preview.verdict);
        const float thickness = _style.link_thickness * canvas.zoom() * HIGHLIGHT_GROWTH;
        list().bezier(curve, { .color = color, .thickness = thickness });
    }

    /// @brief The colour of a dragged link.
    /// @param[in] verdict  whether it may be made.
    /// @return the link, success or error colour.
    [[nodiscard]] ui::Color previewColor(LinkVerdict verdict) const noexcept
    {
        switch (verdict) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
        {
        case LinkVerdict::OPEN:
            return _palette.link;
        case LinkVerdict::FITS:
            return _palette.success;
        case LinkVerdict::REFUSED:
            return _palette.error;
        }
        std::unreachable();
    }

    /// @brief The stroke of a link.
    /// @param[in] look   normal, highlighted or selected.
    /// @param[in] color  the colour of the link (see linkColor).
    /// @param[in] zoom   the zoom factor.
    /// @return colour and width of the link.
    [[nodiscard]] ui::Stroke linkStroke(LinkLook look, ui::Color color, float zoom) const
    {
        const float thickness = _style.link_thickness * zoom;
        switch (look) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
        {
        case LinkLook::NORMAL:
            return { .color = color.withAlpha(ui::opacity::NEAR_OPAQUE), .thickness = thickness };
        case LinkLook::HIGHLIGHTED:
            return { .color = ui::mix(color, _palette.text, LINK_HIGHLIGHT_TINT), .thickness = thickness * HIGHLIGHT_GROWTH };
        case LinkLook::SELECTED:
            return { .color = _palette.accent, .thickness = thickness * HIGHLIGHT_GROWTH };
        }
        std::unreachable();
    }

    /// @brief Paints the visible nodes in drawing order (selected nodes on top).
    /// @param[in] scene    the drawn flow.
    /// @param[in] state    canvas and selection.
    /// @param[in] overlay  pointer feedback.
    /// @param[in] visible  the visible canvas area.
    void paintNodes(const Scene & scene, const EditorState & state, const Overlay & overlay, const ui::Rect & visible)
    {
        // Pins stick out of the node edges by their radius; one pin diameter of slack keeps them painted
        // while their node is just outside the view.
        const ui::Rect area = visible.expanded(_style.pin_radius * 2.0F);
        for (const std::size_t index : drawOrder(scene.views, state.selection))
        {
            const ui::Rect rect = scene.rect(index);
            if (!rect.overlaps(area))
            {
                continue;
            }
            const NodeView & view = scene.views.at(index);
            const PlacedNode node{ view, state.canvas.toView(rect.min), state.canvas.zoom() };
            const Emphasis emphasis{ .selected = state.selection.contains(view.id), .hovered = overlay.hovered_node == index };
            paintNode(view, node, emphasis);
            paintPins(view, node, overlay.hovered_pin);
        }
    }

    /// @brief Paints one node: frame and header, then its details where they are readable.
    /// @param[in] view      the node view.
    /// @param[in] node      where the node is drawn.
    /// @param[in] emphasis  selection and hover state.
    void paintNode(const NodeView & view, const PlacedNode & node, Emphasis emphasis)
    {
        paintFrame(view, node);
        paintBorder(node, emphasis);
        list().pushClip(node.rect());
        paintHeader(view, node);
        if (node.zoom() >= DETAIL_ZOOM)
        {
            paintPinLabels(view, node);
            paintRows(view, node);
            paintBadges(view, node);
        }
        list().popClip();
    }

    /// @brief Paints the shadow, the body and the coloured header band of a node.
    /// @param[in] view  the node view.
    /// @param[in] node  where the node is drawn.
    void paintFrame(const NodeView & view, const PlacedNode & node)
    {
        const float rounding = node.scaled(_style.rounding);
        const ui::Vec2 shadow_offset{ .x = 0.0F, .y = node.scaled(SHADOW_OFFSET) };
        list().fillRect(node.rect().translated(shadow_offset).expanded(node.zoom()), { .color = _palette.shadow, .rounding = rounding });
        list().fillRect(node.rect(), { .color = _palette.surface, .rounding = rounding });
        const ui::Rect header = node.at(ui::Rect::fromSize({}, { .x = node.width(), .y = _style.header_height }));
        const ui::Color category = _palette.categories.at(view.category);
        list().fillRect(header, { .color = category, .rounding = rounding, .corners = ui::Corners::TOP });
    }

    /// @brief Paints the border of a node: an accent ring when selected, a lighter border when hovered.
    /// @param[in] node      the placed node.
    /// @param[in] emphasis  selection and hover state.
    void paintBorder(const PlacedNode & node, Emphasis emphasis)
    {
        const float rounding = node.scaled(_style.rounding);
        if (emphasis.selected)
        {
            const float gap = node.scaled(SELECTION_GAP);
            const ui::Stroke ring{ .color = _palette.accent, .thickness = node.scaled(SELECTION_WIDTH) };
            list().strokeRect(node.rect().expanded(gap), ring, rounding + gap); // the ring's corners follow the node's
            return;
        }
        const ui::Color color = emphasis.hovered ? _palette.text_muted : _palette.border;
        list().strokeRect(node.rect(), { .color = color }, rounding);
    }

    /// @brief The node-local top of text that is centred vertically in a band.
    /// @param[in] band_top     the top of the band, node-local.
    /// @param[in] band_height  the height of the band, node-local.
    /// @param[in] text_size    the font size, node-local.
    /// @return the node-local top of the text.
    [[nodiscard]] static constexpr float centeredText(float band_top, float band_height, float text_size) noexcept
    {
        return band_top + ((band_height - text_size) * 0.5F);
    }

    /// @brief The style of node text.
    /// @param[in] node   the placed node; gives the zoom.
    /// @param[in] font   the font.
    /// @param[in] color  the colour.
    /// @return the text style at the node's zoom, in the text size of rows, pins and badges.
    [[nodiscard]] ui::TextStyle nodeText(const PlacedNode & node, ui::FontRole font, ui::Color color) const noexcept
    {
        return { .font = font, .size = node.scaled(_style.text_size), .color = color };
    }

    /// @brief Paints the title and the status dot of a node; a title that is too long ends before the dot.
    /// @param[in] view  the node view.
    /// @param[in] node  where the node is drawn.
    void paintHeader(const NodeView & view, const PlacedNode & node)
    {
        const ui::Vec2 title{ .x = _style.padding, .y = centeredText(0.0F, _style.header_height, _style.title_size) };
        const ui::TextStyle title_style{
            .font = ui::FontRole::SEMIBOLD,
            .size = node.scaled(_style.title_size),
            .color = _palette.text_on_accent,
        };
        const ui::Vec2 dot{ .x = node.width() - _style.padding, .y = _style.header_height * 0.5F };
        const ui::Vec2 title_end{ .x = dot.x - _style.status_radius - _style.status_gap, .y = _style.header_height };
        const bool may_be_cut = view.size.x >= _style.max_width; // a narrower node is wide enough for its title
        if (may_be_cut)                                          // a clip costs a draw call, so only where it is needed
        {
            list().pushClip(ui::Rect::fromCorners(node.at(ui::Vec2{}), node.at(title_end)));
        }
        list().text(node.at(title), title_style, view.title);
        if (may_be_cut)
        {
            list().popClip();
        }
        const ui::Circle status{ .center = node.at(dot), .radius = node.scaled(_style.status_radius) };
        list().fillCircle(status, statusColor(view.status, _palette));
        list().strokeCircle(status, { .color = _palette.text_on_accent.withAlpha(ui::opacity::DOMINANT) });
    }

    /// @brief Paints the pin labels: inputs at the left edge, outputs right-aligned at the right edge.
    /// @param[in] view  the node view.
    /// @param[in] node  where the node is drawn.
    void paintPinLabels(const NodeView & view, const PlacedNode & node)
    {
        const ui::TextStyle style = nodeText(node, ui::FontRole::REGULAR, _palette.text_muted);
        for (const PinView & pin : view.pins)
        {
            const bool input = pin.direction == model::Direction::INPUT;
            const float x = input ? _style.padding : node.width() - _style.padding - pin.label_width;
            const ui::Vec2 label{ .x = x, .y = pin.offset.y - (_style.text_size * 0.5F) };
            list().text(node.at(label), style, pin.label);
        }
    }

    /// @brief Paints the "label  sublabel  value" rows.
    /// @param[in] view  the node view.
    /// @param[in] node  where the node is drawn.
    void paintRows(const NodeView & view, const PlacedNode & node)
    {
        for (const auto & [index, row] : std::views::enumerate(view.rows))
        {
            const float top = view.rows_top + (static_cast<float>(index) * _style.row_height);
            const float text_y = centeredText(top, _style.row_height, _style.text_size);
            paintRow(view, node, row, text_y);
        }
    }

    /// @brief Paints one row in three columns; default parameter values are muted.
    /// @param[in] view    the node view.
    /// @param[in] node    where the node is drawn.
    /// @param[in] row     the row.
    /// @param[in] text_y  the node-local top of the row text.
    void paintRow(const NodeView & view, const PlacedNode & node, const RowView & row, float text_y)
    {
        const ui::TextStyle muted = nodeText(node, ui::FontRole::MONO, _palette.text_muted);
        const ui::TextStyle value = nodeText(node, ui::FontRole::MONO, row.is_default ? _palette.text_muted : _palette.text);
        const ui::Vec2 label_at{ .x = _style.padding, .y = text_y };
        const ui::Vec2 sublabel_at{ .x = _style.padding + view.label_column + (_style.label_gap * 0.5F), .y = text_y };
        const ui::Vec2 value_at{ .x = node.width() - _style.padding - row.value_width, .y = text_y };
        list().text(node.at(label_at), muted, row.label);
        list().text(node.at(sublabel_at), muted, row.sublabel);
        list().text(node.at(value_at), value, row.value);
    }

    /// @brief Paints the failed-check badges.
    /// @param[in] view  the node view.
    /// @param[in] node  where the node is drawn.
    void paintBadges(const NodeView & view, const PlacedNode & node)
    {
        for (const auto & [index, badge] : std::views::enumerate(view.badges))
        {
            const float top = view.badges_top + (static_cast<float>(index) * (_style.badge_height + _style.section_gap));
            paintBadge(node, badge, top);
        }
    }

    /// @brief Paints one badge, tinted with its severity colour.
    /// @param[in] node   the placed node.
    /// @param[in] badge  the badge.
    /// @param[in] top    the node-local top of the badge.
    void paintBadge(const PlacedNode & node, const BadgeView & badge, float top)
    {
        const float inset = _style.padding * 0.5F;
        const ui::Rect local{
            .min = { .x = inset, .y = top },
            .max = { .x = node.width() - inset, .y = top + _style.badge_height },
        };
        const ui::Rect box = node.at(local);
        const ui::Color color = severityColor(badge.severity, _palette);
        const float rounding = node.scaled(BADGE_ROUNDING);
        list().fillRect(box, { .color = color.withAlpha(ui::opacity::SUBTLE), .rounding = rounding });
        list().strokeRect(box, { .color = color.withAlpha(ui::opacity::STRONG) }, rounding);
        const ui::Vec2 text{ .x = local.min.x + inset, .y = centeredText(top, _style.badge_height, _style.text_size) };
        list().text(node.at(text), nodeText(node, ui::FontRole::SEMIBOLD, color), badge.message);
    }

    /// @brief Paints the pins of a node; they stick out of its edges, so they are outside its clip.
    /// @param[in] view     the node view.
    /// @param[in] node     where the node is drawn.
    /// @param[in] hovered  the pin under the pointer, if any.
    void paintPins(const NodeView & view, const PlacedNode & node, const std::optional<model::PinRef> & hovered)
    {
        for (const PinView & pin : view.pins)
        {
            const float growth = hovered == pin.ref ? HOVER_GROWTH : 1.0F;
            const ui::Circle circle{ .center = node.at(pin.offset), .radius = node.scaled(_style.pin_radius * growth) };
            paintPin(circle, pin.linked ? PinLook::LINKED : PinLook::OPEN, node.zoom());
        }
    }

    /// @brief Paints one pin: filled when linked, a ring when open.
    /// @param[in] circle  the pin in view coordinates.
    /// @param[in] look    open or linked.
    /// @param[in] zoom    the zoom factor.
    void paintPin(const ui::Circle & circle, PinLook look, float zoom)
    {
        if (look == PinLook::LINKED)
        {
            list().fillCircle(circle, _palette.link);
            list().strokeCircle(circle, { .color = _palette.surface, .thickness = LINKED_PIN_BORDER * zoom });
            return;
        }
        // The ring is inset by half its width, so it lies inside the pin circle.
        const ui::Circle ring{ .center = circle.center, .radius = circle.radius - (OPEN_PIN_RING * 0.5F * zoom) };
        list().fillCircle(circle, _palette.surface);
        list().strokeCircle(ring, { .color = _palette.link, .thickness = OPEN_PIN_RING * zoom });
    }

    /// @brief Paints the rubber band of a box selection.
    /// @param[in] box  the box in view coordinates.
    void paintSelectionBox(const ui::Rect & box)
    {
        list().fillRect(box, { .color = _palette.accent.withAlpha(ui::opacity::SUBTLE), .rounding = SELECTION_BOX_ROUNDING });
        list().strokeRect(box, { .color = _palette.accent.withAlpha(ui::opacity::DOMINANT) }, SELECTION_BOX_ROUNDING);
    }

    ui::DrawList _list;   ///< The drawing commands painted so far.
    ui::Palette _palette; ///< The colours.
    NodeStyle _style;     ///< The node sizes.
};

} // namespace gfc::editor
