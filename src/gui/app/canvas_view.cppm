module;

#include <imgui.h>

// The editor view as a panel: reads the pointer for the session, shows what the session paints, tells why
// a dragged link is refused (GUI-004), places node types dropped from the node library and opens the
// context menu. The context menu is made of commands: the registered ones by id, and commands with
// parameters (place this type here, remove the link into this pin) built for the click.
export module gfc.gui.app:canvas_view;

import std;
import gfc.editor;
import gfc.model;
import gfc.ui;
import gfc.ui.imgui;

import :dock;
import :menus;
import :panel;
import :panels;
import :widgets;
import :workbench;

export namespace gfc::gui {

/// The registered commands at the end of the canvas context menu.
inline constexpr std::array<std::string_view, 6> CANVAS_MENU_COMMANDS{
    editor::command_id::DELETE_SELECTION, editor::command_id::SELECT_ALL, editor::command_id::CLEAR_SELECTION,
    editor::command_id::AUTO_ARRANGE,     editor::command_id::FIT_VIEW,   editor::command_id::RESET_ZOOM,
};

/// Places a node of a type at a canvas position: a command with parameters, built for a context menu.
struct PlaceNodeAt
{
    std::string type;  ///< The node type id.
    ui::Vec2 position; ///< Its top-left corner in canvas coordinates.

    /// @brief Tells whether a node can be placed.
    /// @param[in] bench  the workbench.
    /// @return true while a flow is shown and the session is idle.
    [[nodiscard]] static bool enabled(const Workbench & bench)
    {
        return bench.session().idle() && bench.session().document().hasFlow();
    }

    /// @brief Places the node.
    /// @param[in,out] bench  the workbench.
    void run(Workbench & bench) const
    {
        bench.session().placeNode(type, position);
    }
};

/// Removes the link into an input pin: a command with a parameter, built for a context menu.
struct RemoveLinkInto
{
    model::PinRef to; ///< The input pin.

    /// @brief Tells whether the link can be removed.
    /// @param[in] bench  the workbench.
    /// @return true while a flow is shown and the session is idle.
    [[nodiscard]] static bool enabled(const Workbench & bench)
    {
        return bench.session().idle() && bench.session().document().hasFlow();
    }

    /// @brief Removes the link.
    /// @param[in,out] bench  the workbench.
    void run(Workbench & bench) const
    {
        bench.session().removeLink(to);
    }
};

/// The pointer buttons of the editor, in the order of editor::Button.
inline constexpr std::array ALL_BUTTONS{ editor::Button::LEFT, editor::Button::RIGHT, editor::Button::MIDDLE };

/// @brief The ImGui number of a pointer button.
/// @param[in] button  the editor button.
/// @return the ImGui mouse button.
[[nodiscard]] constexpr ImGuiMouseButton imguiButton(editor::Button button) noexcept
{
    switch (button)
    {
    case editor::Button::LEFT:
        return ImGuiMouseButton_Left;
    case editor::Button::RIGHT:
        return ImGuiMouseButton_Right;
    case editor::Button::MIDDLE:
        return ImGuiMouseButton_Middle;
    }
    std::unreachable();
}

/// @brief The held arrow keys as a direction.
/// @return −1, 0 or 1 per axis (right and down positive); opposite keys cancel out.
[[nodiscard]] ui::Vec2 heldArrows()
{
    const auto axis = [](ImGuiKey negative, ImGuiKey positive)
    {
        return (ImGui::IsKeyDown(positive) ? 1.0F : 0.0F) - (ImGui::IsKeyDown(negative) ? 1.0F : 0.0F);
    };
    return { .x = axis(ImGuiKey_LeftArrow, ImGuiKey_RightArrow), .y = axis(ImGuiKey_UpArrow, ImGuiKey_DownArrow) };
}

/// @brief Reads the input of this frame for the editor view.
/// @param[in] origin    the top-left corner of the view on screen.
/// @param[in] hovered   whether the pointer is over the view and not over another window.
/// @param[in] keyboard  whether the view has the keyboard focus (and no text field takes the keys).
/// @return the input; presses and the wheel count only while @p hovered, arrow keys only with @p keyboard.
[[nodiscard]] editor::PointerInput pointerInput(ui::Vec2 origin, bool hovered, bool keyboard)
{
    const ImGuiIO & io = ImGui::GetIO();
    editor::PointerInput input{
        .position = ui::imgui::fromImVec(io.MousePos) - origin,
        .hovered = hovered,
        .double_clicked = hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left),
        .wheel = hovered ? io.MouseWheel : 0.0F,
        .shift = io.KeyShift,
        .ctrl = io.KeyCtrl,
        .arrows = keyboard ? heldArrows() : ui::Vec2{},
        .delta_time = io.DeltaTime,
    };
    for (const editor::Button button : ALL_BUTTONS)
    {
        const auto index = static_cast<std::size_t>(button);
        const ImGuiMouseButton imgui_button = imguiButton(button);
        input.pressed.at(index) = hovered && ImGui::IsMouseClicked(imgui_button);
        input.down.at(index) = ImGui::IsMouseDown(imgui_button);
    }
    return input;
}

/// @brief Draws a painting of the session into the current window, clipped to the view.
/// @param[in] list  the drawing commands in view coordinates.
/// @param[in] view  the view rectangle on screen.
void showPainting(const ui::DrawList & list, const ui::Rect & view)
{
    ImDrawList & target = *ImGui::GetWindowDrawList();
    constexpr bool INTERSECT_WITH_CURRENT_CLIP = true;
    target.PushClipRect(ui::imgui::toImVec(view.min), ui::imgui::toImVec(view.max), INTERSECT_WITH_CURRENT_CLIP);
    ui::imgui::replay(list, target, view.min);
    target.PopClipRect();
}

/// @brief Shows how to start while no flow is open.
/// @param[in] view     the view rectangle on screen.
/// @param[in] palette  the colours.
void showEmptyHint(const ui::Rect & view, const ui::Palette & palette)
{
    constexpr std::string_view HINT = "Drop library and flow files or folders here, or use File > Open";
    const ui::Vec2 text_size = ui::imgui::fromImVec(ImGui::CalcTextSize(ui::imgui::beginOf(HINT), ui::imgui::endOf(HINT)));
    // Centred text: its top-left corner is half the text size away from the centre of the view.
    const ui::Vec2 position = view.center() - text_size * 0.5F;
    const ImU32 color = ui::imgui::toU32(palette.text_muted);
    ImGui::GetWindowDrawList()->AddText(ui::imgui::toImVec(position), color, ui::imgui::beginOf(HINT), ui::imgui::endOf(HINT));
}

/// What a right click on the editor view was on.
struct ContextTarget
{
    std::optional<std::string> node;   ///< The node under the click.
    std::optional<model::PinRef> link; ///< The input pin of the link under the click.
    ui::Vec2 position;                 ///< Where the click was, in canvas coordinates.
};

/// The editor view.
class CanvasPanel
{
public:
    /// @brief The presentation.
    /// @return "Flow", the middle of the layout, edge to edge, always shown.
    [[nodiscard]] static PanelInfo info()
    {
        return { .id = "canvas", .title = "Flow", .slot = DockSlot::CENTER, .start = PanelStart::ALWAYS, .padding = PanelPadding::NONE };
    }

    /// @brief Draws the editor view into the rest of the current window: passes the pointer to the
    /// session, shows its painting, accepts dropped node types and shows the context menu.
    /// @param[in,out] bench    the workbench.
    /// @param[in]     palette  the colours.
    void draw(Workbench & bench, const ui::Palette & palette)
    {
        const ui::Vec2 origin = ui::imgui::fromImVec(ImGui::GetCursorScreenPos());
        const ui::Vec2 size = ui::imgui::fromImVec(ImGui::GetContentRegionAvail());
        if (size.x <= 0.0F || size.y <= 0.0F)
        {
            return; // ImGui refuses empty items, e.g. while the window is tiny
        }
        if (ImGui::IsWindowAppearing())
        {
            return; // a docked window gets its size one frame later: fitting the flow now would use the wrong size
        }
        // The invisible button takes the pointer, so that dragging on the canvas never moves an ImGui window.
        constexpr ImGuiButtonFlags EVERY_BUTTON =
            ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle;
        ImGui::InvisibleButton("canvas", ui::imgui::toImVec(size), EVERY_BUTTON);
        editor::Session & session = bench.session();
        // The arrow keys pan while the Flow panel has the focus; an open menu or a text field takes them.
        const bool keyboard = ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput;
        const editor::PointerInput input = pointerInput(origin, ImGui::IsItemHovered(), keyboard);
        const editor::InteractionResult result = session.update(input, size, ui::imgui::measureText);
        acceptDroppedType(session, origin);
        const ui::Rect view = ui::Rect::fromSize(origin, size);
        if (!session.document().hasFlow())
        {
            showEmptyHint(view, palette);
            return;
        }
        showPainting(session.paint(palette), view);
        if (const auto & hint = session.linkHint(); hint.has_value() && ImGui::BeginTooltip())
        {
            ImGui::TextUnformatted(ui::imgui::beginOf(*hint), ui::imgui::endOf(*hint)); // why the link is refused (GUI-004)
            ImGui::EndTooltip();
        }
        if (result.activated_node.has_value() || result.activated_link.has_value())
        {
            showInspector(bench); // the double-click selected the node or link, so the inspector shows it
        }
        contextMenu(bench, result);
    }

private:
    /// @brief Shows the inspector panel in front.
    /// @param[in,out] bench  the workbench.
    static void showInspector(Workbench & bench)
    {
        const PanelInfo inspector = InspectorPanel::info();
        bench.setPanelVisible(inspector.id, true);
        ImGui::SetWindowFocus(windowName(inspector).c_str()); // a window that was never shown is focused when it appears
    }

    /// @brief Places a node type dropped from the node library where it was dropped.
    /// @param[in,out] session  the editor session.
    /// @param[in]     origin   the top-left corner of the view on screen.
    static void acceptDroppedType(editor::Session & session, ui::Vec2 origin)
    {
        if (!session.document().hasFlow() || !ImGui::BeginDragDropTarget())
        {
            return;
        }
        if (const ImGuiPayload * payload = ImGui::AcceptDragDropPayload(NODE_TYPE_PAYLOAD); payload != nullptr)
        {
            const std::string type{ static_cast<const char *>(payload->Data), static_cast<std::size_t>(payload->DataSize) };
            const ui::Vec2 pointer = ui::imgui::fromImVec(ImGui::GetMousePos()) - origin;
            session.placeNode(type, session.document().state().canvas.toCanvas(pointer));
        }
        ImGui::EndDragDropTarget();
    }

    /// @brief Opens the context menu after a right click and draws it while it is open.
    /// @param[in,out] bench   the workbench.
    /// @param[in]     result  the interaction of this frame.
    void contextMenu(Workbench & bench, const editor::InteractionResult & result)
    {
        constexpr const char * MENU_ID = "canvas_menu";
        if (result.open_context_menu)
        {
            _target = { .node = result.context_node, .link = result.context_link, .position = result.context_position };
            if (_target.node.has_value() && !bench.session().document().state().selection.contains(*_target.node))
            {
                bench.session().select(*_target.node); // the menu acts on the clicked node
            }
            ImGui::OpenPopup(MENU_ID);
        }
        if (!ImGui::BeginPopup(MENU_ID))
        {
            return;
        }
        if (_target.link.has_value())
        {
            const ui::Command<Workbench> remove{ commandInfo("canvas.remove_link", "Remove link"), RemoveLinkInto{ .to = *_target.link } };
            commandItem(bench, remove);
            ImGui::Separator();
        }
        if (!_target.node.has_value() && !_target.link.has_value())
        {
            addNodeMenu(bench, _target.position);
            ImGui::Separator();
        }
        commandItems(bench, CANVAS_MENU_COMMANDS);
        ImGui::EndPopup();
    }

    /// @brief The "Add node" submenu: the node types by category, placed where the menu was opened.
    /// @param[in,out] bench     the workbench.
    /// @param[in]     position  the canvas position of the right click.
    static void addNodeMenu(Workbench & bench, ui::Vec2 position)
    {
        const model::Catalog & catalog = bench.session().document().workspace().catalog;
        if (!ImGui::BeginMenu("Add node", !catalog.libraries.empty()))
        {
            return;
        }
        for (const std::string & category : editor::nodeCategories(catalog))
        {
            if (!ImGui::BeginMenu(category.c_str()))
            {
                continue;
            }
            const auto in_category = [&category](const model::NodeType & type)
            {
                return type.id.starts_with(category + ".");
            };
            for (const model::NodeType & type : catalog.libraries | std::views::transform(&model::Library::node_types) | std::views::join
                                                    | std::views::filter(in_category))
            {
                const ui::Command<Workbench> place{ commandInfo("canvas.place." + type.id, type.title),
                                                    PlaceNodeAt{ .type = type.id, .position = position } };
                commandItem(bench, place);
                itemTooltip(type.description);
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
    }

    /// @brief Describes a command of the context menu that is not registered (it has parameters).
    /// @param[in] id     its id.
    /// @param[in] label  its label.
    /// @return the presentation: no main menu, no shortcut.
    [[nodiscard]] static ui::CommandInfo commandInfo(std::string id, std::string label)
    {
        return { .id = ui::CommandId{ std::move(id) }, .label = std::move(label), .menu = {}, .group = {}, .shortcut = std::nullopt };
    }

    ContextTarget _target; ///< What the open context menu acts on.
};

static_assert(Panel<CanvasPanel>);

} // namespace gfc::gui
