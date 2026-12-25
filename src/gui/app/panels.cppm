module;

#include "gfc/contracts.hpp"

#include <imgui.h>
#include <imgui_stdlib.h>

// The panels around the editor view: the loaded flows, the problems, the node library and the inspector
// of the selected node, and the status bar below them. Each panel is a type satisfying the Panel concept
// (see :panel); the inspector and the library edit the flow only through the session's edit path.
export module gfc.gui.app:panels;

import std;
import gfc.core;
import gfc.editor;
import gfc.model;
import gfc.ui;
import gfc.ui.imgui;

import :dock;
import :panel;
import :widgets;
import :workbench;

export namespace gfc::gui {

/// The ImGui drag-and-drop payload type of a node type id dragged from the node library.
inline constexpr const char * NODE_TYPE_PAYLOAD = "GFC_NODE_TYPE";

/// The loaded flows; choosing one activates it.
class FlowsPanel
{
public:
    /// @brief The presentation.
    /// @return "Flows", left column.
    [[nodiscard]] static PanelInfo info()
    {
        return { .id = "flows", .title = "Flows", .slot = DockSlot::LEFT, .start = PanelStart::SHOWN, .padding = PanelPadding::NORMAL };
    }

    /// @brief Lists the flows.
    /// @param[in,out] bench    the workbench.
    /// @param[in]     palette  the colours (unused).
    static void draw(Workbench & bench, [[maybe_unused]] const ui::Palette & palette)
    {
        editor::Session & session = bench.session();
        const auto & flows = session.document().workspace().flows;
        if (flows.empty())
        {
            mutedText("No flow loaded");
            return;
        }
        const std::size_t active = session.document().activeIndex();
        for (const auto [index, flow] : std::views::enumerate(flows))
        {
            const auto position = static_cast<std::size_t>(index);
            // "##" appends the index to the ImGui id only, so that equal file names stay distinct.
            const std::string label = std::format("{}##flow{}", editor::displayName(flow.first), position);
            if (ImGui::Selectable(label.c_str(), position == active) && position != active && session.idle())
            {
                session.activateFlow(position);
            }
            itemTooltip(flow.first.string());
        }
    }
};

/// The problems of loading and evaluating; choosing a problem of a node shows the node.
class ProblemsPanel
{
public:
    /// @brief The presentation.
    /// @return "Problems", below the flows.
    [[nodiscard]] static PanelInfo info()
    {
        return {
            .id = "problems",
            .title = "Problems",
            .slot = DockSlot::LEFT_BOTTOM,
            .start = PanelStart::SHOWN,
            .padding = PanelPadding::NORMAL,
        };
    }

    /// @brief Lists the problems, errors first.
    /// @param[in,out] bench    the workbench.
    /// @param[in]     palette  the colours.
    static void draw(Workbench & bench, const ui::Palette & palette)
    {
        const std::vector<editor::Problem> problems = bench.session().document().problems();
        if (problems.empty())
        {
            mutedText("No problems");
            return;
        }
        for (const auto [index, problem] : std::views::enumerate(problems))
        {
            ImGui::PushID(static_cast<int>(index));
            row(bench.session(), problem, palette);
            ImGui::PopID();
        }
    }

private:
    /// @brief Lists one problem.
    /// @param[in,out] session  the editor session.
    /// @param[in]     problem  the problem.
    /// @param[in]     palette  the colours.
    static void row(editor::Session & session, const editor::Problem & problem, const ui::Palette & palette)
    {
        const std::string label = std::format("{}: {}", problem.source, problem.message);
        ImGui::PushStyleColor(ImGuiCol_Text, ui::imgui::toVec4(severityColor(problem.severity, palette)));
        ImGui::PushTextWrapPos(0.0F); // wrap at the right edge of the panel
        const bool chosen = ImGui::Selectable(label.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        if (chosen && problem.node.has_value())
        {
            session.focus(*problem.node);
        }
        if (chosen && problem.link.has_value())
        {
            session.focusLink(*problem.link);
        }
    }
};

/// The node types of the loaded libraries, by category. Clicking a type places a node in the middle of
/// the view; dragging it onto the view places it there.
class LibraryPanel
{
public:
    /// @brief The presentation.
    /// @return "Node library", right column.
    [[nodiscard]] static PanelInfo info()
    {
        return {
            .id = "library",
            .title = "Node library",
            .slot = DockSlot::RIGHT,
            .start = PanelStart::SHOWN,
            .padding = PanelPadding::NORMAL,
        };
    }

    /// @brief Lists the node types that match the filter.
    /// @param[in,out] bench    the workbench.
    /// @param[in]     palette  the colours (unused).
    void draw(Workbench & bench, [[maybe_unused]] const ui::Palette & palette)
    {
        const model::Catalog & catalog = bench.session().document().workspace().catalog;
        if (catalog.libraries.empty())
        {
            mutedText("No library loaded");
            return;
        }
        ImGui::SetNextItemWidth(-std::numeric_limits<float>::min()); // the full width of the panel
        ImGui::InputTextWithHint("##filter", "Filter", &_filter);
        const bool can_place = bench.session().document().hasFlow() && bench.session().idle();
        for (const std::string & category : editor::nodeCategories(catalog))
        {
            categoryTypes(bench, catalog, category, can_place);
        }
    }

    /// @brief Tells whether a node type matches a filter text, ignoring ASCII case.
    /// @param[in] type    the node type.
    /// @param[in] filter  the filter text; empty matches everything.
    /// @return true if the id or the title contains the filter.
    [[nodiscard]] static bool matches(const model::NodeType & type, std::string_view filter)
    {
        const auto lower = [](std::string_view text)
        {
            const auto to_lower = [](char character)
            {
                return static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
            };
            return text | std::views::transform(to_lower) | std::ranges::to<std::string>();
        };
        const std::string wanted = lower(filter);
        return lower(type.id).contains(wanted) || lower(type.title).contains(wanted);
    }

private:
    /// @brief Lists the node types of one category under a heading.
    /// @param[in,out] bench      the workbench.
    /// @param[in]     catalog    the loaded libraries.
    /// @param[in]     category   the category, e.g. "consumer".
    /// @param[in]     can_place  whether a node can be placed now.
    void categoryTypes(Workbench & bench, const model::Catalog & catalog, const std::string & category, bool can_place) const
    {
        const auto in_category = [&](const model::NodeType & type)
        {
            return type.id.starts_with(category + ".") && matches(type, _filter);
        };
        const auto types = catalog.libraries | std::views::transform(&model::Library::node_types) | std::views::join
                           | std::views::filter(in_category)
                           | std::ranges::to<std::vector<std::reference_wrapper<const model::NodeType>>>();
        if (types.empty() || !ImGui::CollapsingHeader(category.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
        {
            return;
        }
        for (const model::NodeType & type : types)
        {
            typeItem(bench, type, can_place);
        }
    }

    /// @brief Shows one node type: clicking places it, dragging carries it to the view.
    /// @param[in,out] bench      the workbench.
    /// @param[in]     type       the node type.
    /// @param[in]     can_place  whether a node can be placed now.
    static void typeItem(Workbench & bench, const model::NodeType & type, bool can_place)
    {
        const std::string label = std::format("{}##{}", type.title, type.id);
        ImGui::BeginDisabled(!can_place);
        if (ImGui::Selectable(label.c_str()))
        {
            editor::Session & session = bench.session();
            session.placeNode(type.id, session.viewCenter());
        }
        if (ImGui::BeginDragDropSource())
        {
            ImGui::SetDragDropPayload(NODE_TYPE_PAYLOAD, type.id.data(), type.id.size());
            ImGui::TextUnformatted(ui::imgui::beginOf(type.title), ui::imgui::endOf(type.title));
            ImGui::EndDragDropSource();
        }
        ImGui::EndDisabled();
        itemTooltip(std::format("{}\n{}", type.id, type.description));
    }

    std::string _filter; ///< The filter text.
};

/// What has parameter fields: nothing, a node (its id) or a link (its input pin).
using FieldOwner = std::variant<std::monostate, std::string, model::PinRef>;

/// The texts of the parameter fields of one node or link, independent of the UI library: a field follows
/// the stored value (also after undo and redo) until the user edits it; Enter applies the text through the
/// session's edit path; a refused text stays in its field with the reason.
class ParameterFields
{
public:
    /// @brief Shows the fields of a node; switching to another node or a link forgets the texts and errors.
    /// @param[in] node  the node id.
    void follow(std::string_view node)
    {
        followOwner(FieldOwner{ std::string{ node } });
    }

    /// @brief Shows the fields of a link; switching to another link or a node forgets the texts and errors.
    /// @param[in] link  the input pin of the link.
    void follow(const model::PinRef & link)
    {
        followOwner(FieldOwner{ link });
    }

    /// @brief Forgets everything (e.g. when no single node or link is selected).
    void clear()
    {
        _owner = std::monostate{};
        _texts.clear();
        _errors.clear();
        _editing.clear();
    }

    /// @brief The node or link the fields belong to.
    /// @return the owner; std::monostate if none.
    [[nodiscard]] const FieldOwner & owner() const noexcept
    {
        return _owner;
    }

    /// @brief Tells whether the fields belong to a node or a link.
    /// @return true if they follow one.
    [[nodiscard]] bool following() const noexcept
    {
        return !std::holds_alternative<std::monostate>(_owner);
    }

    /// @brief The text of a field, taken from the stored value unless the field is being edited or holds
    /// a refused text.
    /// @param[in] parameter  the parameter name.
    /// @param[in] stored     the value stored in the flow (or the default).
    /// @return the text, for the field to edit in place.
    [[nodiscard]] std::string & text(const std::string & parameter, std::string_view stored)
    {
        std::string & field = _texts[parameter];
        if (_editing != parameter && !_errors.contains(parameter))
        {
            field = stored;
        }
        return field;
    }

    /// @brief Records whether a field has the keyboard.
    /// @param[in] parameter  the parameter name.
    /// @param[in] editing    whether it is being edited.
    void setEditing(const std::string & parameter, bool editing)
    {
        if (editing)
        {
            _editing = parameter;
        }
        else if (_editing == parameter)
        {
            _editing.clear();
        }
    }

    /// @brief Applies the text of a field to the node or the link, as one undo step.
    /// @param[in,out] session    the editor session.
    /// @param[in]     parameter  the parameter name.
    /// @return true if the value was applied; otherwise error() tells why.
    /// @pre the fields follow a node or a link.
    bool commit(editor::Session & session, const std::string & parameter) GFC_PRE(following())
    {
        model::ParameterInput input{ .name = parameter, .text = _texts[parameter] };
        bool applied = false;
        if (const auto * link = std::get_if<model::PinRef>(&_owner); link != nullptr)
        {
            applied = session.apply(editor::SetLinkParameter{ .to = *link, .values = std::move(input) });
        }
        else
        {
            applied = session.apply(editor::SetParameter{ .node = std::get<std::string>(_owner), .values = std::move(input) });
        }
        if (applied)
        {
            _errors.erase(parameter);
            return true;
        }
        const std::string reason = session.notice().has_value() ? session.notice()->text : std::string{ "the value is refused" };
        _errors.insert_or_assign(parameter, reason);
        return false;
    }

    /// @brief Why the text of a field was refused.
    /// @param[in] parameter  the parameter name.
    /// @return the reason, or std::nullopt if the field holds no refused text.
    [[nodiscard]] core::OptionalRef<std::string> error(std::string_view parameter) const
    {
        const auto found = _errors.find(parameter);
        return found == _errors.end() ? std::nullopt : core::OptionalRef<std::string>{ found->second };
    }

private:
    /// @brief Switches the fields to a node or a link; switching forgets the texts and errors.
    /// @param[in] owner  the node or link.
    void followOwner(FieldOwner owner)
    {
        if (_owner != owner)
        {
            clear();
            _owner = std::move(owner);
        }
    }

    FieldOwner _owner;                                       ///< The node or link the fields belong to.
    std::map<std::string, std::string, std::less<>> _texts;  ///< Field texts by parameter name.
    std::map<std::string, std::string, std::less<>> _errors; ///< Why a typed value was refused, by parameter.
    std::string _editing;                                    ///< The parameter whose field is being edited.
};

/// The text of the name field of the selected node, independent of the UI library: it follows the stored name
/// (also after undo and redo) until the user edits it. Selecting something else while a name is typed gives the
/// name to the node it was typed for: the click that selects is handled before the field notices that it was left.
class NameField
{
public:
    /// @brief Shows the name of a node, after applying a name that is still being typed for another one.
    /// @param[in,out] session  the editor session.
    /// @param[in]     node     the node id; std::nullopt if no single node is selected.
    void follow(editor::Session & session, const std::optional<std::string> & node)
    {
        std::optional<Owner> owner;
        if (node.has_value())
        {
            const editor::Document & document = session.document();
            owner = Owner{ .flow = { .index = document.activeIndex(), .file = document.path() }, .node = *node };
        }
        if (_owner == owner)
        {
            return;
        }
        if (_editing && ownerExists(session.document()))
        {
            commit(session);
        }
        _owner = std::move(owner);
        _editing = false;
    }

    /// @brief The text of the field, taken from the stored name unless the field is being edited.
    /// @param[in] stored  the name stored in the flow; empty if the node has none.
    /// @return the text, for the field to edit in place.
    [[nodiscard]] std::string & text(std::string_view stored)
    {
        if (!_editing)
        {
            _text = stored;
        }
        return _text;
    }

    /// @brief Records whether the field has the keyboard.
    /// @param[in] editing  whether it is being edited.
    void setEditing(bool editing) noexcept
    {
        _editing = editing;
    }

    /// @brief Tells whether the field belongs to a node.
    /// @return true if it follows one.
    [[nodiscard]] bool following() const noexcept
    {
        return _owner.has_value();
    }

    /// @brief Gives the node the name in the field (see Session::renameNode).
    /// @param[in,out] session  the editor session.
    /// @return true if the node has the name; otherwise the session's notice tells why not.
    /// @pre the field follows a node of the active flow.
    bool commit(editor::Session & session) GFC_PRE(following())
    {
        return session.renameNode({ .node = _owner->node, .label = _text });
    }

private:
    /// Tells flows apart, so that a name never goes to a node with the same id in another flow.
    struct FlowKey
    {
        std::size_t index{};        ///< The position among the open flows.
        std::filesystem::path file; ///< The file of the flow.

        /// @brief Compares two flows.
        /// @return true if both are the same flow.
        [[nodiscard]] bool operator==(const FlowKey &) const = default;
    };

    /// The node to which the field belongs.
    struct Owner
    {
        FlowKey flow;     ///< The flow of the node.
        std::string node; ///< The node id.

        /// @brief Compares two nodes.
        /// @return true if both are the same node of the same flow.
        [[nodiscard]] bool operator==(const Owner &) const = default;
    };

    /// @brief Tells whether the node of the field can still be renamed.
    /// @param[in] document  the open document.
    /// @return true if its flow is active and still has the node.
    [[nodiscard]] bool ownerExists(const editor::Document & document) const
    {
        if (!_owner.has_value() || !document.hasFlow())
        {
            return false;
        }
        const FlowKey active{ .index = document.activeIndex(), .file = document.path() };
        return _owner->flow == active && document.flow().findNode(_owner->node).has_value();
    }

    std::optional<Owner> _owner; ///< The node to which the field belongs.
    std::string _text;           ///< The text in the field.
    bool _editing{ false };      ///< Whether the field has the keyboard.
};

/// The selected node or link: the name of a node (see NameField), its parameters as fields (see
/// ParameterFields), its computed values and its problems; for a link also its type, chosen from the link types
/// that fit its pins.
class InspectorPanel
{
public:
    /// @brief The presentation.
    /// @return "Inspector", below the node library.
    [[nodiscard]] static PanelInfo info()
    {
        return {
            .id = "inspector",
            .title = "Inspector",
            .slot = DockSlot::RIGHT_BOTTOM,
            .start = PanelStart::SHOWN,
            .padding = PanelPadding::NORMAL,
        };
    }

    /// @brief Shows the selected node or link.
    /// @param[in,out] bench    the workbench.
    /// @param[in]     palette  the colours.
    void draw(Workbench & bench, const ui::Palette & palette)
    {
        const editor::Document & document = bench.session().document();
        const std::optional<std::string> selected = selectedNode(document);
        _name.follow(bench.session(), selected);
        if (const auto link = document.state().selected_link; document.hasFlow() && link.has_value())
        {
            drawLink(bench, *link, palette);
            return;
        }
        if (!selected.has_value())
        {
            mutedText(document.state().selection.size() > 1 ? "Several nodes are selected"
                                                            : "Select a node or a link to see its parameters and values");
            _fields.clear();
            return;
        }
        const auto view = std::ranges::find(document.views(), *selected, &editor::NodeView::id);
        const auto found = document.flow().findNode(*selected);
        if (!found.has_value() || view == document.views().end())
        {
            return; // the views are rebuilt in the next frame
        }
        const model::Node node = *found; // NOLINT(performance-unnecessary-copy-initialization): an edit made below changes the flow
        _fields.follow(node.id);
        nameField(bench, node);
        mutedText(std::format("{} · {}", view->type_title, view->id));
        parameters(bench, node);
        values(view->rows);
        badges(view->badges, palette);
    }

private:
    static constexpr float LABEL_COLUMN_IN_EMS = 6.0F; ///< Width of the labels to the right of the fields.

    /// @brief The node that the inspector shows.
    /// @param[in] document  the open document.
    /// @return the id of the selected node; std::nullopt unless exactly one is selected.
    [[nodiscard]] static std::optional<std::string> selectedNode(const editor::Document & document)
    {
        const editor::Selection & selection = document.state().selection;
        if (!document.hasFlow() || selection.size() != 1)
        {
            return std::nullopt;
        }
        return *selection.begin();
    }

    /// @brief Shows the name of the node as a field, with the id as a hint while it has none, and applies what
    /// the user enters. The Rename command puts the cursor into the field and selects the name.
    /// @param[in,out] bench  the workbench.
    /// @param[in]     node   the node.
    void nameField(Workbench & bench, const model::Node & node)
    {
        editor::Session & session = bench.session();
        std::string & text = _name.text(node.label);
        ImGui::PushID(node.id.c_str()); // another node gets another field, which does not take over the cursor
        ImGui::BeginDisabled(!session.idle());
        if (ImGui::IsWindowFocused() && bench.takeRenaming()) // until then the request waits for the panel to come up
        {
            ImGui::SetKeyboardFocusHere();
            _entering_name = true;
        }
        // The cursor arrives in the next frame. Without the flag, a field entered again keeps its old cursor.
        const ImGuiInputTextFlags select_all = _entering_name ? ImGuiInputTextFlags_AutoSelectAll : ImGuiInputTextFlags_None;
        ImGui::SetNextItemWidth(-LABEL_COLUMN_IN_EMS * ImGui::GetFontSize());
        const bool entered = ImGui::InputTextWithHint("Name", node.id.c_str(), &text, ImGuiInputTextFlags_EnterReturnsTrue | select_all);
        const bool committed = entered || ImGui::IsItemDeactivatedAfterEdit();
        _name.setEditing(ImGui::IsItemActive());
        _entering_name = _entering_name && !ImGui::IsItemActive();
        itemTooltip("The name shown for this node. Without one, its id is shown.");
        ImGui::EndDisabled();
        ImGui::PopID();
        if (committed && text != node.label)
        {
            _name.commit(session);
        }
    }

    /// @brief Shows the selected link: its name, its type, its parameters, values and problems.
    /// @param[in,out] bench    the workbench.
    /// @param[in]     to       the input pin of the link.
    /// @param[in]     palette  the colours.
    void drawLink(Workbench & bench, const model::PinRef & to, const ui::Palette & palette)
    {
        const editor::Document & document = bench.session().document();
        const auto found = document.flow().findLink(to);
        const auto view = std::ranges::find(document.linkViews(), to, &editor::LinkView::to);
        if (!found.has_value() || view == document.linkViews().end())
        {
            return; // the views are rebuilt in the next frame
        }
        const model::Link link = *found; // NOLINT(performance-unnecessary-copy-initialization): an edit made below changes the flow
        _fields.follow(to);
        const std::string name = model::linkName(document.workspace().catalog, document.flow(), link);
        const std::string & title = link.label.empty() ? name : link.label;
        ImGui::TextUnformatted(ui::imgui::beginOf(title), ui::imgui::endOf(title));
        if (!link.label.empty())
        {
            mutedText(name);
        }
        linkType(bench, link);
        const auto type = document.workspace().catalog.findLinkType(link.type);
        if (type.has_value())
        {
            parameters(bench, type->parameters, link.parameters);
        }
        if (const auto result = document.linkResult(to); result.has_value())
        {
            values(editor::linkRows(document.workspace().catalog, *result));
        }
        badges(view->badges, palette);
    }

    /// @brief Shows the type of a link as a choice of the types that fit its pins, and "none" for a plain
    /// connection; choosing one changes the type as one undo step.
    /// @param[in,out] bench  the workbench.
    /// @param[in]     link   the link.
    static void linkType(Workbench & bench, const model::Link & link)
    {
        editor::Session & session = bench.session();
        const model::Catalog & catalog = session.document().workspace().catalog;
        const auto title_of = [&catalog](std::string_view id)
        {
            if (id.empty())
            {
                return std::string{ "none (plain connection)" };
            }
            const auto type = catalog.findLinkType(id);
            return type.has_value() ? type->title : std::string{ id };
        };
        ImGui::SeparatorText("Type");
        ImGui::BeginDisabled(!session.idle());
        ImGui::SetNextItemWidth(-1.0F);
        const std::string current = title_of(link.type);
        if (ImGui::BeginCombo("##link_type", current.c_str()))
        {
            std::vector<std::string> choices = model::fittingLinkTypes(catalog, session.document().flow(), link.to);
            choices.insert(choices.begin(), std::string{});
            for (const std::string & id : choices)
            {
                const std::string label = std::format("{}##{}", title_of(id), id);
                const bool current_type = id == link.type;
                if (ImGui::Selectable(label.c_str(), current_type) && !current_type)
                {
                    session.apply(editor::SetLinkType{ .to = link.to, .type = id });
                }
                if (current_type)
                {
                    ImGui::SetItemDefaultFocus(); // the keyboard starts at the current type, not at "none"
                }
            }
            ImGui::EndCombo();
        }
        ImGui::EndDisabled();
        if (const auto type = catalog.findLinkType(link.type); type.has_value())
        {
            itemTooltip(type->description);
        }
    }

    /// @brief Shows the parameters as fields.
    /// @param[in,out] bench  the workbench.
    /// @param[in]     node   the node.
    void parameters(Workbench & bench, const model::Node & node)
    {
        const auto type = bench.session().document().workspace().catalog.findNodeType(node.type);
        if (type.has_value())
        {
            parameters(bench, type->parameters, node.parameters);
        }
    }

    /// @brief Shows the parameters of a node or a link as fields.
    /// @param[in,out] bench       the workbench.
    /// @param[in]     parameters  the parameters its type declares.
    /// @param[in]     stored      the values stored in the flow.
    void parameters(Workbench & bench, std::span<const model::Parameter> parameters, const model::ParameterValues & stored)
    {
        if (parameters.empty())
        {
            return;
        }
        ImGui::SeparatorText("Parameters");
        ImGui::BeginDisabled(!bench.session().idle());
        for (const model::Parameter & parameter : parameters)
        {
            parameterField(bench.session(), stored, parameter);
        }
        ImGui::EndDisabled();
    }

    /// @brief Shows one parameter field and applies what the user enters.
    /// @param[in,out] session    the editor session.
    /// @param[in]     values     the values stored in the flow.
    /// @param[in]     parameter  the parameter.
    void parameterField(editor::Session & session, const model::ParameterValues & values, const model::Parameter & parameter)
    {
        const auto current = values.find(parameter.name);
        const std::string & stored = current == values.end() ? parameter.default_text : current->second.text;
        std::string & text = _fields.text(parameter.name, stored);
        const std::string label = std::format("{}##parameter", parameter.name);
        ImGui::SetNextItemWidth(-LABEL_COLUMN_IN_EMS * ImGui::GetFontSize());
        const bool entered = ImGui::InputText(label.c_str(), &text, ImGuiInputTextFlags_EnterReturnsTrue);
        const bool committed = entered || ImGui::IsItemDeactivatedAfterEdit();
        _fields.setEditing(parameter.name, ImGui::IsItemActive());
        itemTooltip(parameter.description);
        if (committed && text != stored)
        {
            _fields.commit(session, parameter.name);
        }
        if (const auto error = _fields.error(parameter.name); error.has_value())
        {
            wrappedText(*error);
        }
    }

    /// @brief Shows the computed values.
    /// @param[in] rows  the rows of the node or link view.
    static void values(std::span<const editor::RowView> rows)
    {
        const auto is_value = [](const editor::RowView & row)
        {
            return row.kind == editor::RowKind::VALUE;
        };
        if (std::ranges::none_of(rows, is_value))
        {
            return;
        }
        ImGui::SeparatorText("Values");
        constexpr int COLUMNS = 3;
        if (!ImGui::BeginTable("values", COLUMNS, ImGuiTableFlags_SizingStretchProp))
        {
            return;
        }
        for (const editor::RowView & row : rows | std::views::filter(is_value))
        {
            ImGui::TableNextRow();
            for (const std::string_view cell :
                 { std::string_view{ row.label }, std::string_view{ row.sublabel }, std::string_view{ row.value } })
            {
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(ui::imgui::beginOf(cell), ui::imgui::endOf(cell));
            }
        }
        ImGui::EndTable();
    }

    /// @brief Shows the failed checks and errors of the node or link.
    /// @param[in] badges   the badges of the node or link view.
    /// @param[in] palette  the colours.
    static void badges(std::span<const editor::BadgeView> badges, const ui::Palette & palette)
    {
        if (badges.empty())
        {
            return;
        }
        ImGui::SeparatorText("Problems");
        for (const editor::BadgeView & badge : badges)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::imgui::toVec4(severityColor(badge.severity, palette)));
            wrappedText(badge.message);
            ImGui::PopStyleColor();
        }
    }

    NameField _name;              ///< The text of the name field.
    bool _entering_name{ false }; ///< Whether the Rename command is putting the cursor into the name field.
    ParameterFields _fields;      ///< The texts of the parameter fields.
};

/// @brief Brings the inspector to the front: shows it, expands it and gives it the keyboard.
/// @param[in,out] bench  the workbench.
void showInspector(Workbench & bench)
{
    const PanelInfo inspector = InspectorPanel::info();
    const std::string window = windowName(inspector);
    bench.setPanelVisible(inspector.id, true);
    ImGui::SetWindowCollapsed(window.c_str(), false);
    ImGui::SetWindowFocus(window.c_str()); // a window that was never shown is focused when it appears
}

static_assert(Panel<FlowsPanel> && Panel<ProblemsPanel> && Panel<LibraryPanel> && Panel<InspectorPanel>);

/// @brief Draws the status bar: the last notice on the left, zoom and frame rate on the right.
/// @param[in] session  the editor session.
/// @param[in] area     where the status bar is.
/// @param[in] context  the application services (frame rate).
/// @param[in] palette  the colours.
void statusBar(const editor::Session & session, const ui::Rect & area, const ui::AppContext & context, const ui::Palette & palette)
{
    const FixedWindow window{ "status_bar", area };
    if (!window.visible())
    {
        return;
    }
    const float right_edge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    if (const auto & notice = session.notice(); notice.has_value())
    {
        const ImVec4 color = ui::imgui::toVec4(severityColor(notice->severity, palette));
        coloredText(notice->text, color);
    }
    constexpr float PERCENT = 100.0F;
    const float zoom = session.document().state().canvas.zoom() * PERCENT;
    const std::string figures = std::format("{:.0f} %   {:.0f} fps", zoom, context.framesPerSecond());
    const float width = ImGui::CalcTextSize(figures.c_str()).x;
    ImGui::SameLine(right_edge - width);
    mutedText(figures);
}

} // namespace gfc::gui
