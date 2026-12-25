// The edits a user makes to a flow, as values (GUI-003, ARC-007). Every edit is a small type with
// `apply(catalog, flow) -> model::EditResult`; the FlowEdit concept names that requirement, so the
// document applies any edit the same way - one undo step, evaluation, fresh views - and a new kind of edit
// is a new type, not a change to the document. The rules themselves are those of gfc.model, shared with
// the CLI and the loaders.
export module gfc.editor:edits;

import std;
import gfc.model;
import gfc.ui;
import :layout;

export namespace gfc::editor {

/// An edit of a flow: `model::EditResult apply(const model::Catalog &, model::Flow) const`, which returns the
/// edited flow or the reason why the edit is refused.
/// @tparam E  the edit type.
template<typename E>
concept FlowEdit = requires(const E & edit, const model::Catalog & catalog, model::Flow flow) {
    { edit.apply(catalog, std::move(flow)) } -> std::same_as<model::EditResult>;
};

/// Places a new node at a position on the canvas.
struct PlaceNode
{
    model::Node node;  ///< The node; its parameter texts are checked.
    ui::Vec2 position; ///< Its top-left corner in canvas units.

    /// @brief Adds the node and stores its position in the flow's layout.
    /// @param[in] catalog  the loaded libraries.
    /// @param[in] flow     the flow to edit.
    /// @return the edited flow, or why the node cannot be added.
    [[nodiscard]] model::EditResult apply(const model::Catalog & catalog, model::Flow flow) const
    {
        model::EditResult added = model::addNode(catalog, std::move(flow), node);
        if (added.has_value())
        {
            Positions positions = readPositions(added->layout);
            positions.insert_or_assign(node.id, position);
            added->layout = writePositions(added->layout, positions);
        }
        return added;
    }
};

/// Removes nodes together with their links.
struct RemoveNodes
{
    std::vector<std::string> ids; ///< The node ids.

    /// @brief Removes the nodes.
    /// @param[in] catalog  the loaded libraries (unused: removing needs no definitions).
    /// @param[in] flow     the flow to edit.
    /// @return the edited flow, or the first node that does not exist.
    [[nodiscard]] model::EditResult apply([[maybe_unused]] const model::Catalog & catalog, model::Flow flow) const
    {
        return model::removeNodes(std::move(flow), ids);
    }
};

/// Links an output pin to an input pin (UNT-004, GUI-004).
struct ConnectPins
{
    model::Link link; ///< The link, from the output to the input.

    /// @brief Adds the link if the pins fit.
    /// @param[in] catalog  the loaded libraries.
    /// @param[in] flow     the flow to edit.
    /// @return the edited flow, or why the pins cannot be linked.
    [[nodiscard]] model::EditResult apply(const model::Catalog & catalog, model::Flow flow) const
    {
        return model::connect(catalog, std::move(flow), link);
    }
};

/// Moves the ends of a link; its type, label and parameters move with it.
struct RewireLink
{
    model::PinRef to; ///< The input pin of the link before the move, which identifies it.
    model::Link link; ///< The link with its new ends.

    /// @brief Replaces the link if its new ends fit.
    /// @param[in] catalog  the loaded libraries.
    /// @param[in] flow     the flow to edit.
    /// @return the edited flow, or why the link cannot end there.
    [[nodiscard]] model::EditResult apply(const model::Catalog & catalog, model::Flow flow) const
    {
        return model::reconnect(catalog, std::move(flow), to, link);
    }
};

/// Removes the link into an input pin.
struct DisconnectPin
{
    model::PinRef to; ///< The input pin.

    /// @brief Removes the link.
    /// @param[in] catalog  the loaded libraries (unused: removing needs no definitions).
    /// @param[in] flow     the flow to edit.
    /// @return the edited flow, or an error if no link ends at the pin.
    [[nodiscard]] model::EditResult apply([[maybe_unused]] const model::Catalog & catalog, model::Flow flow) const
    {
        return model::disconnect(std::move(flow), to);
    }
};

/// Sets a parameter of a node to a value the user typed.
struct SetParameter
{
    std::string node;             ///< The node id.
    model::ParameterInput values; ///< The parameter name and the value text, e.g. "P" and "2 kW".

    /// @brief Parses and checks the value and sets it.
    /// @param[in] catalog  the loaded libraries.
    /// @param[in] flow     the flow to edit.
    /// @return the edited flow, or why the value is refused.
    [[nodiscard]] model::EditResult apply(const model::Catalog & catalog, model::Flow flow) const
    {
        return model::setParameter(catalog, std::move(flow), node, values);
    }
};

/// Gives a node another name; its id, to which the links refer, stays the same.
struct SetNodeLabel
{
    std::string node;  ///< The node id.
    std::string label; ///< The new name; empty to show the id instead.

    /// @brief Sets the name.
    /// @param[in] catalog  the loaded libraries (unused: a name needs no definitions).
    /// @param[in] flow     the flow to edit.
    /// @return the edited flow, or why the name is refused.
    [[nodiscard]] model::EditResult apply([[maybe_unused]] const model::Catalog & catalog, model::Flow flow) const
    {
        return model::setNodeLabel(std::move(flow), node, label);
    }
};

/// Gives a link a type, changes it, or removes it (an empty type), e.g. makes a link a 5G4 cable.
struct SetLinkType
{
    model::PinRef to; ///< The input pin of the link.
    std::string type; ///< The link type id; empty for a link without a type.

    /// @brief Checks the type against the linked pins and sets it, keeping the parameters it has too.
    /// @param[in] catalog  the loaded libraries.
    /// @param[in] flow     the flow to edit.
    /// @return the edited flow, or why the type is refused.
    [[nodiscard]] model::EditResult apply(const model::Catalog & catalog, model::Flow flow) const
    {
        return model::setLinkType(catalog, std::move(flow), to, type);
    }
};

/// Sets a parameter of a link with a type to a value the user typed.
struct SetLinkParameter
{
    model::PinRef to;             ///< The input pin of the link.
    model::ParameterInput values; ///< The parameter name and the value text, e.g. "length" and "50 m".

    /// @brief Parses and checks the value and sets it.
    /// @param[in] catalog  the loaded libraries.
    /// @param[in] flow     the flow to edit.
    /// @return the edited flow, or why the value is refused.
    [[nodiscard]] model::EditResult apply(const model::Catalog & catalog, model::Flow flow) const
    {
        return model::setLinkParameter(catalog, std::move(flow), to, values);
    }
};

static_assert(FlowEdit<PlaceNode> && FlowEdit<RemoveNodes> && FlowEdit<ConnectPins> && FlowEdit<DisconnectPin> && FlowEdit<SetParameter>);
static_assert(FlowEdit<SetLinkType> && FlowEdit<SetLinkParameter> && FlowEdit<RewireLink> && FlowEdit<SetNodeLabel>);

/// @brief Removes the spaces and tabs around a name that the user typed.
/// @param[in] text  the typed text.
/// @return the part of @p text without them; empty if there is nothing else.
[[nodiscard]] std::string_view trimmed(std::string_view text) noexcept
{
    constexpr std::string_view BLANKS = " \t";
    const std::size_t first = text.find_first_not_of(BLANKS);
    if (first == std::string_view::npos)
    {
        return {};
    }
    return text.substr(first, text.find_last_not_of(BLANKS) - first + 1);
}

/// @brief Finds an id for a new node of a type: the last part of the type id and the first free number,
/// e.g. "three_phase_2" for the type "consumer.three_phase" when "three_phase_1" is taken.
/// @param[in] flow     the flow the node is added to.
/// @param[in] type_id  the node type id.
/// @return an id that no node of @p flow has.
[[nodiscard]] std::string newNodeId(const model::Flow & flow, std::string_view type_id)
{
    const std::size_t last_dot = type_id.rfind('.');
    const std::string_view base = last_dot == std::string_view::npos ? type_id : type_id.substr(last_dot + 1);
    const std::string_view stem = base.empty() ? std::string_view{ "node" } : base;
    // Every node takes at most one of the numbers, so among nodes.size() + 1 numbers one is free.
    const std::size_t candidates = flow.nodes.size() + 1;
    const model::IndexedNodes nodes{ flow };
    for (const std::size_t number : std::views::iota(std::size_t{ 1 }, candidates + 1))
    {
        std::string id = std::format("{}_{}", stem, number);
        if (!nodes.findNode(id).has_value())
        {
            return id;
        }
    }
    std::unreachable();
}

} // namespace gfc::editor
