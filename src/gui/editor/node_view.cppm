// What the editor shows for every node: title, pins, values, failed checks and the resulting size.
// Built from the model and the evaluation; independent of any UI library.
export module gfc.editor:node_view;

import std;
import gfc.core;
import gfc.engine;
import gfc.expr;
import gfc.model;
import gfc.ui;

export namespace gfc::editor {

// NOLINTBEGIN(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers): each default is named by its field
/// Sizes of the node drawing in canvas units (at 100 % zoom).
struct NodeStyle
{
    float min_width{ 200.0F };        ///< Narrowest node.
    float max_width{ 400.0F };        ///< Widest node; longer text is clipped.
    float header_height{ 30.0F };     ///< Height of the coloured title bar.
    float row_height{ 20.0F };        ///< Height of a value row.
    float pin_row_height{ 20.0F };    ///< Height of a pin row.
    float padding{ 12.0F };           ///< Inner horizontal padding.
    float section_gap{ 6.0F };        ///< Space between the sections of a node.
    float label_gap{ 16.0F };         ///< Least space between a label and its value.
    float badge_height{ 22.0F };      ///< Height of a failed-check badge.
    float rounding{ 8.0F };           ///< Corner radius.
    float pin_radius{ 5.5F };         ///< Radius of a pin.
    float title_size{ 14.0F };        ///< Font size of the title.
    float status_radius{ 4.0F };      ///< Radius of the status dot at the right end of the title.
    float status_gap{ 6.0F };         ///< Least space between the title and the status dot.
    float text_size{ 12.5F };         ///< Font size of rows, pins and badges.
    float link_thickness{ 2.5F };     ///< Width of links.
    float grid_spacing{ 24.0F };      ///< Distance between grid dots.
    float link_label_padding{ 6.0F }; ///< Horizontal padding inside the label of a link.
    float link_label_margin{ 3.0F };  ///< Vertical padding inside the label of a link.
};
// NOLINTEND(cppcoreguidelines-avoid-magic-numbers,readability-magic-numbers)

/// Zoom below which rows, pin labels, badges and link labels are not drawn (they would be unreadable).
inline constexpr float DETAIL_ZOOM = 0.45F;

/// The overall state of a node after evaluation.
enum class NodeStatus : std::uint8_t
{
    OK,          ///< Evaluated, all checks passed.
    WARNING,     ///< A check of severity warning failed.
    ERROR,       ///< A check of severity error failed, or the node could not be evaluated.
    UNEVALUATED, ///< No evaluation is available (e.g. the flow has a cycle).
};

/// A pin as drawn on a node.
struct PinView
{
    model::PinRef ref;            ///< The pin.
    model::Direction direction{}; ///< Input (left edge) or output (right edge).
    std::string label;            ///< Displayed name, e.g. "outlets 3".
    std::string type;             ///< Pin type id.
    ui::Vec2 offset;              ///< Centre relative to the node's top-left corner.
    bool linked{};                ///< Whether a link ends at this pin.
    float label_width{};          ///< Width of the label in canvas units.

    /// @brief Compares all members.
    /// @return true if both pins are equal.
    [[nodiscard]] bool operator==(const PinView &) const = default;
};

/// What a row shows.
enum class RowKind : std::uint8_t
{
    PARAMETER, ///< A parameter of the node.
    VALUE,     ///< A computed value.
};

/// A "label  value" row, e.g. "I  L1  51.82 A".
struct RowView
{
    RowKind kind{};       ///< Parameter or computed value.
    std::string label;    ///< Name, e.g. "I"; empty for the second and later elements of a vector.
    std::string sublabel; ///< Element label of vectors, e.g. "L1".
    std::string value;    ///< Formatted value.
    bool is_default{};    ///< Whether a parameter keeps its default value.
    float value_width{};  ///< Width of the value in canvas units.

    /// @brief Compares all members.
    /// @return true if both rows are equal.
    [[nodiscard]] bool operator==(const RowView &) const = default;
};

/// A failed check or an evaluation error shown on the node.
struct BadgeView
{
    core::Severity severity{}; ///< Severity.
    std::string message;       ///< Message.

    /// @brief Compares all members.
    /// @return true if both badges are equal.
    [[nodiscard]] bool operator==(const BadgeView &) const = default;
};

/// Everything needed to draw and hit-test a node.
struct NodeView
{
    std::string id;                ///< Node id.
    std::string title;             ///< Label, or the id if the node has no label.
    std::string type_title;        ///< Title of the node type.
    std::size_t category{};        ///< Index of the header colour (see nodeCategories).
    NodeStatus status{};           ///< Overall state.
    std::vector<PinView> pins;     ///< Inputs first, then outputs.
    std::vector<RowView> rows;     ///< Parameters, then values.
    std::vector<BadgeView> badges; ///< Failed checks and errors.
    ui::Vec2 size;                 ///< Size in canvas units.
    float rows_top{};              ///< Offset of the first row from the top.
    float badges_top{};            ///< Offset of the first badge from the top.
    float label_column{};          ///< Width of the widest row label (aligns the sublabels).
    float sublabel_column{};       ///< Width of the widest sublabel.

    /// @brief Compares all members.
    /// @return true if both views are equal.
    [[nodiscard]] bool operator==(const NodeView &) const = default;
};

/// @brief Lists the node categories of the loaded libraries: the part of a node type id before the first
/// dot ("consumer", "distributor", "supply"), in the order the libraries define them. A category keeps its
/// colour as long as the libraries do not change.
/// @param[in] catalog  the loaded libraries.
/// @return the categories in order of first appearance.
[[nodiscard]] std::vector<std::string> nodeCategories(const model::Catalog & catalog)
{
    std::vector<std::string> categories;
    for (const model::Library & library : catalog.libraries)
    {
        for (const model::NodeType & type : library.node_types)
        {
            std::string category{ std::string_view{ type.id }.substr(0, type.id.find('.')) };
            if (!std::ranges::contains(categories, category))
            {
                categories.push_back(std::move(category));
            }
        }
    }
    return categories;
}

/// @brief Finds the colour index of a node type.
/// @param[in] categories  the categories from nodeCategories.
/// @param[in] type_id     the node type id.
/// @return the index into Palette::categories.
[[nodiscard]] std::size_t categoryIndex(std::span<const std::string> categories, std::string_view type_id) noexcept
{
    const std::string_view category = type_id.substr(0, type_id.find('.'));
    const auto found = std::ranges::find(categories, category);
    const auto index = static_cast<std::size_t>(found - categories.begin());
    return index % ui::CATEGORY_COLORS;
}

/// @brief Derives the overall state of an evaluated node or link from its check outcomes.
/// @param[in] complete  whether everything could be computed.
/// @param[in] checks    the check outcomes.
/// @return ERROR if something failed to compute or an error check failed, else WARNING or OK.
[[nodiscard]] NodeStatus evaluatedStatus(bool complete, std::span<const engine::CheckOutcome> checks) noexcept
{
    const auto failed = [&](core::Severity severity)
    {
        const auto failed_with_severity = [severity](const engine::CheckOutcome & check)
        {
            return !check.passed && check.severity == severity;
        };
        return std::ranges::any_of(checks, failed_with_severity);
    };
    if (!complete || failed(core::Severity::ERROR))
    {
        return NodeStatus::ERROR;
    }
    return failed(core::Severity::WARNING) ? NodeStatus::WARNING : NodeStatus::OK;
}

/// @brief Derives the overall state of a node from its evaluation result.
/// @param[in] result  the result, or std::nullopt if the flow was not evaluated.
/// @return the node status.
[[nodiscard]] NodeStatus nodeStatus(core::OptionalRef<engine::NodeResult> result) noexcept
{
    if (!result.has_value())
    {
        return NodeStatus::UNEVALUATED;
    }
    return evaluatedStatus(result->complete(), result->checks);
}

/// The pins at which a link starts or ends.
using LinkedPins = std::set<model::PinRef>;

/// @brief Collects the linked pins of a flow.
/// @param[in] flow  the flow.
/// @return both pins of every link.
[[nodiscard]] LinkedPins linkedPins(const model::Flow & flow)
{
    LinkedPins linked;
    for (const model::Link & link : flow.links)
    {
        linked.insert(link.from);
        linked.insert(link.to);
    }
    return linked;
}

/// @brief Adds the pins of a node type, inputs first; a pin group adds one pin per member.
/// @param[in]     linked  the linked pins of the flow.
/// @param[in]     node    the node.
/// @param[in]     type    its node type.
/// @param[in,out] view    receives the pins (positions are set when the view is placed).
void addPins(const LinkedPins & linked, const model::Node & node, const model::NodeType & type, NodeView & view)
{
    for (const model::Direction direction : { model::Direction::INPUT, model::Direction::OUTPUT })
    {
        const auto in_direction = [direction](const model::PinDeclaration & candidate)
        {
            return candidate.direction == direction;
        };
        for (const model::PinDeclaration & pin : type.pins | std::views::filter(in_direction))
        {
            for (const std::size_t index : std::views::iota(std::size_t{ 0 }, pin.count))
            {
                model::PinRef ref{ .node = node.id, .pin = pin.name, .index = index };
                const bool is_linked = linked.contains(ref);
                // Members of a group are numbered from 1 for people.
                const std::size_t number = index + 1;
                std::string label = model::pinKind(pin.count) == model::PinKind::GROUP ? std::format("{} {}", pin.name, number) : pin.name;
                view.pins.push_back({
                    .ref = std::move(ref),
                    .direction = direction,
                    .label = std::move(label),
                    .type = pin.type,
                    .offset = {},
                    .linked = is_linked,
                    .label_width = {},
                });
            }
        }
    }
}

/// @brief Adds what the node type defines: the pins and one row per parameter.
/// @param[in]     catalog  the loaded libraries.
/// @param[in]     linked   the linked pins of the flow.
/// @param[in]     node     the node.
/// @param[in,out] view     receives pins and rows, or an error badge if the type is unknown.
void addTypeContent(const model::Catalog & catalog, const LinkedPins & linked, const model::Node & node, NodeView & view)
{
    const auto type = catalog.findNodeType(node.type);
    if (!type.has_value())
    {
        view.status = NodeStatus::ERROR;
        view.badges.push_back({ .severity = core::Severity::ERROR, .message = std::format("unknown node type '{}'", node.type) });
        return;
    }
    view.type_title = type->title;
    addPins(linked, node, *type, view);
    for (const model::Parameter & parameter : type->parameters)
    {
        const auto override_value = node.parameters.find(parameter.name);
        const bool is_default = override_value == node.parameters.end();
        view.rows.push_back({
            .kind = RowKind::PARAMETER,
            .label = parameter.name,
            .sublabel = {},
            .value = is_default ? parameter.default_text : override_value->second.text,
            .is_default = is_default,
            .value_width = {},
        });
    }
}

/// @brief Creates a row of a computed value.
/// @param[in] label     the value name (empty for later elements of a vector).
/// @param[in] sublabel  the element label of a vector.
/// @param[in] value     the formatted value.
/// @return the row.
[[nodiscard]] RowView valueRow(std::string label, std::string sublabel, std::string value)
{
    return {
        .kind = RowKind::VALUE,
        .label = std::move(label),
        .sublabel = std::move(sublabel),
        .value = std::move(value),
        .is_default = false,
        .value_width = {},
    };
}

/// @brief Finds the element labels of a vector value, e.g. the phases "L1", "L2", "L3".
/// @param[in] catalog  the loaded libraries, which define the index sets.
/// @param[in] value    the value.
/// @return the labels, or std::nullopt for a scalar or an unknown index set.
[[nodiscard]] std::optional<std::span<const std::string>> elementLabels(const model::Catalog & catalog, const engine::NamedValue & value)
{
    if (!value.type.index_set.has_value())
    {
        return std::nullopt;
    }
    const auto found = catalog.index_sets.find(*value.type.index_set);
    if (found == catalog.index_sets.end())
    {
        return std::nullopt;
    }
    return std::span<const std::string>{ found->second };
}

/// @brief Adds the rows of one computed value: one row for a scalar, one per element for a vector.
/// @param[in]     catalog  the loaded libraries (units and index set labels).
/// @param[in]     value    the value.
/// @param[in,out] rows     receives the rows.
void addValueRows(const model::Catalog & catalog, const engine::NamedValue & value, std::vector<RowView> & rows)
{
    const auto labels = elementLabels(catalog, value);
    if (!labels.has_value() || value.value.elements.size() <= 1)
    {
        rows.push_back(valueRow(value.name, {}, engine::formatValue(value.type, value.value, catalog)));
        return;
    }
    for (const auto & [index, element] : std::views::enumerate(value.value.elements))
    {
        const auto position = static_cast<std::size_t>(index);
        // Only the first element row names the value; elements without a label are numbered from 1.
        std::string label = position == 0 ? value.name : std::string{};
        std::string sublabel = position < labels->size() ? labels->at(position) : std::to_string(position + 1);
        const expr::Value single{ { element } };
        std::string text = engine::formatValue(value.type, single, catalog);
        rows.push_back(valueRow(std::move(label), std::move(sublabel), std::move(text)));
    }
}

/// @brief Builds the badges of an evaluation result: one per failed check and per error.
/// @param[in] checks       the check outcomes.
/// @param[in] diagnostics  the errors.
/// @return the badges, failed checks first.
[[nodiscard]] std::vector<BadgeView> resultBadges(std::span<const engine::CheckOutcome> checks,
                                                  std::span<const core::Diagnostic> diagnostics)
{
    std::vector<BadgeView> badges;
    const auto failed = [](const engine::CheckOutcome & outcome)
    {
        return !outcome.passed;
    };
    for (const engine::CheckOutcome & check : checks | std::views::filter(failed))
    {
        badges.push_back({ .severity = check.severity, .message = check.message });
    }
    for (const core::Diagnostic & diagnostic : diagnostics)
    {
        badges.push_back({ .severity = diagnostic.severity, .message = diagnostic.message });
    }
    return badges;
}

/// @brief Adds what the evaluation computed: value rows, failed checks and errors.
/// @param[in]     catalog  the loaded libraries.
/// @param[in]     result   the node's evaluation result.
/// @param[in,out] view     receives rows and badges.
void addResultContent(const model::Catalog & catalog, const engine::NodeResult & result, NodeView & view)
{
    for (const engine::NamedValue & value : result.values)
    {
        addValueRows(catalog, value, view.rows);
    }
    std::ranges::move(resultBadges(result.checks, result.diagnostics), std::back_inserter(view.badges));
}

/// A link as drawn: the label on its wire, its state and its problems.
struct LinkView
{
    model::PinRef to;              ///< The link's input pin, which identifies it.
    std::string label;             ///< Text on the wire, e.g. "H07RN-F 5G4 · 50 m"; empty for none.
    NodeStatus status{};           ///< Overall state; OK for a link without a type.
    ui::Vec2 label_size;           ///< Size of the label's pill in canvas units: text plus padding; zero without a label.
    std::vector<BadgeView> badges; ///< Failed checks and errors of a typed link.

    /// @brief Compares all members.
    /// @return true if both views are equal.
    [[nodiscard]] bool operator==(const LinkView &) const = default;
};

/// @brief Derives the overall state of a link from its evaluation result.
/// @param[in] link    the link.
/// @param[in] result  the result of a typed link, or std::nullopt if it was not evaluated.
/// @return OK for a link without a type; for a typed link the state of its result (UNEVALUATED without one).
[[nodiscard]] NodeStatus linkStatus(const model::Link & link, core::OptionalRef<engine::LinkResult> result)
{
    if (!link.typed())
    {
        return NodeStatus::OK;
    }
    return result.has_value() ? evaluatedStatus(result->complete(), result->checks) : NodeStatus::UNEVALUATED;
}

/// @brief Builds the text on the wire of a link: its label or its type's title, then the caption its type
/// computes, e.g. "H07RN-F 5G4 · 50 m".
/// @param[in] catalog  the loaded libraries (the type's title).
/// @param[in] link     the link.
/// @param[in] result   the result of a typed link (the caption), or std::nullopt.
/// @return the text; the label alone for a link without a type (often empty).
[[nodiscard]] std::string linkLabel(const model::Catalog & catalog, const model::Link & link, core::OptionalRef<engine::LinkResult> result)
{
    if (!link.typed())
    {
        return link.label;
    }
    const auto type = catalog.findLinkType(link.type);
    const std::string & title = type.has_value() ? type->title : link.type;
    const std::string & name = link.label.empty() ? title : link.label;
    if (!result.has_value() || result->caption.empty())
    {
        return name;
    }
    return std::format("{} · {}", name, result->caption);
}

/// @brief Builds the view of a link, without measuring its label.
/// @param[in] catalog  the loaded libraries.
/// @param[in] link     the link.
/// @param[in] result   the result of a typed link, or std::nullopt if it was not evaluated.
/// @return the view; its label width is 0.
[[nodiscard]] LinkView linkView(const model::Catalog & catalog, const model::Link & link, core::OptionalRef<engine::LinkResult> result)
{
    LinkView view;
    view.to = link.to;
    view.label = linkLabel(catalog, link, result);
    view.status = linkStatus(link, result);
    if (result.has_value())
    {
        view.badges = resultBadges(result->checks, result->diagnostics);
    }
    return view;
}

/// @brief Lists the computed values of a typed link. They are not part of its view, because only the inspector
/// shows them, for one link at a time.
/// @param[in] catalog  the loaded libraries (units and index set labels).
/// @param[in] result   the result of the link.
/// @return the rows, in definition order.
[[nodiscard]] std::vector<RowView> linkRows(const model::Catalog & catalog, const engine::LinkResult & result)
{
    std::vector<RowView> rows;
    for (const engine::NamedValue & value : result.values)
    {
        addValueRows(catalog, value, rows);
    }
    return rows;
}

/// Builds the node views of one flow.
///
/// What all nodes share (colour categories, text measurement, sizes) is given once to the constructor;
/// the libraries and the flow are passed to each call, so the builder holds only values (LNG-011).
/// `build` runs three small steps: collect the content (pins, rows, badges), measure it, and place the
/// sections.
class NodeViewBuilder
{
public:
    /// Pin sides: inputs (left edge) and outputs (right edge), indexed by model::Direction.
    static constexpr std::size_t SIDES = static_cast<std::size_t>(model::Direction::OUTPUT) + 1;

    /// @brief Prepares building node views.
    /// @param[in] catalog  the loaded libraries, which give the colour categories.
    /// @param[in] measure  measures text in the backend's fonts; must outlive the builder (a view, D-18).
    /// @param[in] style    the node sizes.
    NodeViewBuilder(const model::Catalog & catalog, ui::TextMeasure measure, const NodeStyle & style) :
        _categories(nodeCategories(catalog)),
        _measure(measure),
        _style(style)
    {}

    /// @brief Builds the view of one node.
    /// @param[in] catalog  the loaded libraries.
    /// @param[in] linked   the linked pins of the flow.
    /// @param[in] node     a node of the flow.
    /// @param[in] result   its evaluation result, or std::nullopt if the flow was not evaluated.
    /// @return the node view with its size and pin positions.
    [[nodiscard]] NodeView build(const model::Catalog & catalog,
                                 const LinkedPins & linked,
                                 const model::Node & node,
                                 core::OptionalRef<engine::NodeResult> result) const
    {
        NodeView view{
            .id = node.id,
            .title = model::displayName(node),
            .type_title = node.type,
            .category = categoryIndex(_categories, node.type),
            .status = nodeStatus(result),
            .pins = {},
            .rows = {},
            .badges = {},
            .size = {},
            .rows_top = {},
            .badges_top = {},
            .label_column = {},
            .sublabel_column = {},
        };
        addTypeContent(catalog, linked, node, view);
        if (result.has_value())
        {
            addResultContent(catalog, *result, view);
        }
        place(view, measure(view));
        return view;
    }

    /// @brief Builds the views of all links of a flow: label, width of the label and state.
    /// @param[in] catalog     the loaded libraries.
    /// @param[in] flow        the flow.
    /// @param[in] evaluation  the evaluation of this flow, or std::nullopt if it could not be evaluated.
    /// @return one view per link, in the order of the flow's links.
    [[nodiscard]] std::vector<LinkView>
        buildLinks(const model::Catalog & catalog, const model::Flow & flow, core::OptionalRef<engine::Evaluation> evaluation) const
    {
        std::size_t typed_links = 0; // the evaluation has one result per typed link, in the same order
        const auto next_result = [&](const model::Link & link) -> core::OptionalRef<engine::LinkResult>
        {
            if (!link.typed() || !evaluation.has_value())
            {
                return std::nullopt;
            }
            const std::size_t position = typed_links;
            ++typed_links;
            return evaluation->links.at(position);
        };
        std::vector<LinkView> views;
        views.reserve(flow.links.size());
        for (const model::Link & link : flow.links)
        {
            LinkView view = linkView(catalog, link, next_result(link));
            if (!view.label.empty())
            {
                // The pill holds the text with padding on every side: text + 2·padding by text size + 2·margin.
                const float text = textWidth(ui::FontRole::REGULAR, _style.text_size, view.label);
                view.label_size = {
                    .x = text + (2.0F * _style.link_label_padding),
                    .y = _style.text_size + (2.0F * _style.link_label_margin),
                };
            }
            views.push_back(std::move(view));
        }
        return views;
    }

    /// @brief Builds the views of all nodes of a flow.
    /// @param[in] catalog     the loaded libraries.
    /// @param[in] flow        the flow.
    /// @param[in] evaluation  the evaluation of this flow, or std::nullopt if it could not be evaluated.
    /// @return one view per node, in the order of the flow's nodes.
    [[nodiscard]] std::vector<NodeView>
        buildAll(const model::Catalog & catalog, const model::Flow & flow, core::OptionalRef<engine::Evaluation> evaluation) const
    {
        const LinkedPins linked = linkedPins(flow);
        std::vector<NodeView> views;
        views.reserve(flow.nodes.size());
        for (const auto [index, node] : core::indexed(flow.nodes))
        {
            const auto result_of_node = [index](const engine::Evaluation & complete) -> const engine::NodeResult &
            {
                return complete.nodes.at(index); // one result per node, in the same order
            };
            views.push_back(build(catalog, linked, node, evaluation.transform(result_of_node)));
        }
        return views;
    }

private:
    // --- Measuring ----------------------------------------------------------------------------

    /// @brief Measures a text.
    /// @param[in] font  the font.
    /// @param[in] size  the font size.
    /// @param[in] text  the text.
    /// @return its width in canvas units.
    [[nodiscard]] float textWidth(ui::FontRole font, float size, std::string_view text) const
    {
        return _measure(font, size, text).x;
    }

    /// @brief Measures the title and the status dot, whose centre is on the right edge of the content.
    /// @param[in] view  the node view.
    /// @return the width both need without overlapping.
    [[nodiscard]] float measureHeader(const NodeView & view) const
    {
        return textWidth(ui::FontRole::SEMIBOLD, _style.title_size, view.title) + _style.status_gap + _style.status_radius;
    }

    /// @brief Measures all texts of a node and stores the widths the painter needs for alignment.
    /// @param[in,out] view  the node view; receives column and text widths.
    /// @return the node width: the widest content plus padding, clamped to the style's limits.
    [[nodiscard]] float measure(NodeView & view) const
    {
        const float content = std::max({
            measureHeader(view),
            measureRows(view),
            measurePins(view),
            measureBadges(view),
        });
        // width = clamp(widest content + padding on both sides, min_width, max_width)
        return std::clamp(content + (2.0F * _style.padding), _style.min_width, _style.max_width);
    }

    /// @brief Measures the rows: the label and sublabel columns and every value.
    /// @param[in,out] view  the node view; receives the column widths and the value widths.
    /// @return the width of the widest row.
    [[nodiscard]] float measureRows(NodeView & view) const
    {
        for (const RowView & row : view.rows)
        {
            view.label_column = std::max(view.label_column, textWidth(ui::FontRole::MONO, _style.text_size, row.label));
            view.sublabel_column = std::max(view.sublabel_column, textWidth(ui::FontRole::MONO, _style.text_size, row.sublabel));
        }
        // Row layout: label column | half a gap | sublabel column (if any row has one) | gap | value.
        //   labels = label_column + (sublabel_column + label_gap / 2, if any sublabel)
        //   row width = labels + label_gap + value width
        const float sublabels = view.sublabel_column > 0.0F ? view.sublabel_column + (_style.label_gap * 0.5F) : 0.0F;
        const float labels = view.label_column + sublabels;
        float widest = 0.0F;
        for (RowView & row : view.rows)
        {
            row.value_width = textWidth(ui::FontRole::MONO, _style.text_size, row.value);
            widest = std::max(widest, labels + _style.label_gap + row.value_width);
        }
        return widest;
    }

    /// @brief Measures the pin labels.
    /// @param[in,out] view  the node view; receives the label widths.
    /// @return the widest input label plus the widest output label plus a gap.
    [[nodiscard]] float measurePins(NodeView & view) const
    {
        // Inputs are labelled at the left edge and outputs at the right edge of the same rows, so the
        // width is: widest input label + label_gap + widest output label.
        std::array<float, SIDES> widest{};
        for (PinView & pin : view.pins)
        {
            pin.label_width = textWidth(ui::FontRole::REGULAR, _style.text_size, pin.label);
            float & side = widest.at(static_cast<std::size_t>(pin.direction));
            side = std::max(side, pin.label_width);
        }
        return std::ranges::fold_left(widest, _style.label_gap, std::plus{});
    }

    /// @brief Measures the badges.
    /// @param[in] view  the node view.
    /// @return the width of the widest badge.
    [[nodiscard]] float measureBadges(const NodeView & view) const
    {
        float widest = 0.0F;
        for (const BadgeView & badge : view.badges)
        {
            // A badge is inset by half the padding on both sides, so its text needs one padding more.
            widest = std::max(widest, textWidth(ui::FontRole::SEMIBOLD, _style.text_size, badge.message) + _style.padding);
        }
        return widest;
    }

    // --- Placing ------------------------------------------------------------------------------

    /// @brief Places the sections top to bottom (header, pins, rows, badges) and the pins on the edges.
    /// @param[in,out] view   the node view; receives pin offsets, section offsets and the size.
    /// @param[in]     width  the node width.
    void place(NodeView & view, float width) const
    {
        view.size.x = width;
        const float pins_top = _style.header_height + _style.section_gap;
        const std::size_t pin_rows = placePins(view, pins_top);
        const float pins_bottom = pins_top + (static_cast<float>(pin_rows) * _style.pin_row_height);
        // The rows follow the pins after a gap; the gap is dropped when either section is empty.
        const bool gap_after_pins = pin_rows > 0 && !view.rows.empty();
        placeSections(view, pins_bottom + (gap_after_pins ? _style.section_gap : 0.0F));
    }

    /// @brief Places the pins on the node edges: inputs on the left, outputs on the right, one row each,
    /// both sides starting at the top of the pin section.
    /// @param[in,out] view      the node view; its size.x is the node width; receives the pin offsets.
    /// @param[in]     pins_top  the top of the pin section.
    /// @return the number of pin rows (the larger of the input and the output count).
    std::size_t placePins(NodeView & view, float pins_top) const
    {
        const float width = view.size.x;
        std::array<std::size_t, SIDES> rows{};
        for (PinView & pin : view.pins)
        {
            std::size_t & row = rows.at(static_cast<std::size_t>(pin.direction));
            // A pin sits on its edge, vertically centred in its row: y = pins_top + (row + ½) · pin_row_height.
            const float x = pin.direction == model::Direction::INPUT ? 0.0F : width;
            const float y = pins_top + ((static_cast<float>(row) + 0.5F) * _style.pin_row_height);
            pin.offset = { .x = x, .y = y };
            ++row;
        }
        return std::ranges::max(rows);
    }

    /// @brief Places the rows and the badges and computes the node size. Sections are separated by
    /// section_gap; an empty section takes no space.
    /// @param[in,out] view      the node view; its size.x is the node width; receives rows_top, badges_top and
    ///                          the height.
    /// @param[in]     rows_top  the top of the row section.
    void placeSections(NodeView & view, float rows_top) const
    {
        view.rows_top = rows_top;
        const float rows_bottom = view.rows_top + (static_cast<float>(view.rows.size()) * _style.row_height);
        view.badges_top = rows_bottom + (view.badges.empty() ? 0.0F : _style.section_gap);
        // Every badge takes its height plus a gap below it: badges_bottom = badges_top + n · (badge_height + gap).
        const float badge_step = _style.badge_height + _style.section_gap;
        const float badges_bottom = view.badges_top + (static_cast<float>(view.badges.size()) * badge_step);
        view.size.y = badges_bottom + _style.section_gap;
    }

    std::vector<std::string> _categories; ///< Node categories (header colours).
    ui::TextMeasure _measure;             ///< Text measurement of the UI backend.
    NodeStyle _style;                     ///< Node sizes.
};

/// @brief Finds a pin of a node view.
/// @param[in] view  the node view.
/// @param[in] ref   the pin.
/// @return the pin view, or std::nullopt if the node has no such pin.
[[nodiscard]] core::OptionalRef<PinView> findPin(const NodeView & view, const model::PinRef & ref)
{
    return core::findFirst(view.pins, ref, &PinView::ref);
}

} // namespace gfc::editor
