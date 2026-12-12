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

/// The texts of the parameter fields of one node, independent of the UI library: a field follows the
/// stored value (also after undo and redo) until the user edits it; Enter applies the text through the
/// session's edit path; a refused text stays in its field with the reason.
class ParameterFields
{
public:
    /// @brief Shows the fields of a node; switching to another node forgets the texts and errors.
    /// @param[in] node  the node id.
    void follow(std::string_view node)
    {
        if (_node != node)
        {
            clear();
            _node = node;
        }
    }

    /// @brief Forgets everything (e.g. when no single node is selected).
    void clear()
    {
        _node.clear();
        _texts.clear();
        _errors.clear();
        _editing.clear();
    }

    /// @brief The node the fields belong to.
    /// @return its id; empty if none.
    [[nodiscard]] const std::string & node() const noexcept
    {
        return _node;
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

    /// @brief Applies the text of a field to the node, as one undo step.
    /// @param[in,out] session    the editor session.
    /// @param[in]     parameter  the parameter name.
    /// @return true if the value was applied; otherwise error() tells why.
    /// @pre the fields follow a node.
    bool commit(editor::Session & session, const std::string & parameter) GFC_PRE(!node().empty())
    {
        const editor::SetParameter edit{ .node = _node, .values = { .name = parameter, .text = _texts[parameter] } };
        if (session.apply(edit))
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
    std::string _node;                                       ///< The node the fields belong to.
    std::map<std::string, std::string, std::less<>> _texts;  ///< Field texts by parameter name.
    std::map<std::string, std::string, std::less<>> _errors; ///< Why a typed value was refused, by parameter.
    std::string _editing;                                    ///< The parameter whose field is being edited.
};

/// The selected node: its parameters as fields (see ParameterFields), its computed values and its
/// problems.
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

    /// @brief Shows the selected node.
    /// @param[in,out] bench    the workbench.
    /// @param[in]     palette  the colours.
    void draw(Workbench & bench, const ui::Palette & palette)
    {
        const editor::Document & document = bench.session().document();
        const editor::Selection & selection = document.state().selection;
        if (!document.hasFlow() || selection.size() != 1)
        {
            mutedText(selection.size() > 1 ? "Several nodes are selected" : "Select a node to see its parameters and values");
            _fields.clear();
            return;
        }
        const std::string & id = *selection.begin();
        const auto view = std::ranges::find(document.views(), id, &editor::NodeView::id);
        const auto node = document.flow().findNode(id);
        if (!node.has_value() || view == document.views().end())
        {
            return; // the views are rebuilt in the next frame
        }
        _fields.follow(id);
        header(*view);
        parameters(bench, *node);
        values(*view);
        badges(*view, palette);
    }

private:
    /// @brief Shows the node's title, type and id.
    /// @param[in] view  the node view.
    static void header(const editor::NodeView & view)
    {
        ImGui::TextUnformatted(ui::imgui::beginOf(view.title), ui::imgui::endOf(view.title));
        mutedText(std::format("{} · {}", view.type_title, view.id));
    }

    /// @brief Shows the parameters as fields.
    /// @param[in,out] bench  the workbench.
    /// @param[in]     node   the node.
    void parameters(Workbench & bench, const model::Node & node)
    {
        const auto type = bench.session().document().workspace().catalog.findNodeType(node.type);
        if (!type.has_value() || type->parameters.empty())
        {
            return;
        }
        ImGui::SeparatorText("Parameters");
        ImGui::BeginDisabled(!bench.session().idle());
        for (const model::Parameter & parameter : type->parameters)
        {
            parameterField(bench.session(), node, parameter);
        }
        ImGui::EndDisabled();
    }

    /// @brief Shows one parameter field and applies what the user enters.
    /// @param[in,out] session    the editor session.
    /// @param[in]     node       the node.
    /// @param[in]     parameter  the parameter.
    void parameterField(editor::Session & session, const model::Node & node, const model::Parameter & parameter)
    {
        const auto current = node.parameters.find(parameter.name);
        const std::string & stored = current == node.parameters.end() ? parameter.default_text : current->second.text;
        std::string & text = _fields.text(parameter.name, stored);
        const std::string label = std::format("{}##parameter", parameter.name);
        constexpr float LABEL_COLUMN_IN_EMS = 6.0F;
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
    /// @param[in] view  the node view.
    static void values(const editor::NodeView & view)
    {
        const auto is_value = [](const editor::RowView & row)
        {
            return row.kind == editor::RowKind::VALUE;
        };
        if (std::ranges::none_of(view.rows, is_value))
        {
            return;
        }
        ImGui::SeparatorText("Values");
        constexpr int COLUMNS = 3;
        if (!ImGui::BeginTable("values", COLUMNS, ImGuiTableFlags_SizingStretchProp))
        {
            return;
        }
        for (const editor::RowView & row : view.rows | std::views::filter(is_value))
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

    /// @brief Shows the failed checks and errors of the node.
    /// @param[in] view     the node view.
    /// @param[in] palette  the colours.
    static void badges(const editor::NodeView & view, const ui::Palette & palette)
    {
        if (view.badges.empty())
        {
            return;
        }
        ImGui::SeparatorText("Problems");
        for (const editor::BadgeView & badge : view.badges)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::imgui::toVec4(severityColor(badge.severity, palette)));
            wrappedText(badge.message);
            ImGui::PopStyleColor();
        }
    }

    ParameterFields _fields; ///< The texts of the parameter fields.
};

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
