#include "contract_violation.hpp"

#include <gtest/gtest.h>

import std;
import gfc.core;
import gfc.data;
import gfc.editor;
import gfc.gui.app;
import gfc.gui.settings;
import gfc.io.json;
import gfc.model;
import gfc.ui;

namespace {

using gfc::gui::AppRequest;
using gfc::gui::PanelInfo;
using gfc::gui::Settings;
using gfc::gui::Workbench;
using gfc::ui::CommandId;
using gfc::ui::Key;
using gfc::ui::Shortcut;

namespace ids = gfc::gui::app_command_id;
namespace editor_ids = gfc::editor::command_id;

static_assert(gfc::editor::SessionOwner<Workbench>);

/// @brief The shipped example: a library and a flow.
/// @return its folder.
[[nodiscard]] std::filesystem::path example()
{
    return std::filesystem::path{ GFC_EXAMPLES_DIR };
}

/// @brief The supported file formats, as in main.cpp.
/// @return JSON only.
[[nodiscard]] gfc::data::FormatSet formats()
{
    return gfc::data::FormatSet{ { gfc::io::json::format() } };
}

/// @brief A shortcut.
/// @param[in] key   the key.
/// @param[in] ctrl  whether Ctrl is held.
/// @return the shortcut.
[[nodiscard]] Shortcut keys(Key key, bool ctrl = false)
{
    return { .key = key, .modifiers = { .ctrl = ctrl, .shift = false, .alt = false } };
}

/// @brief A command id.
/// @param[in] id  the id text.
/// @return the id.
[[nodiscard]] CommandId command(std::string_view id)
{
    return CommandId{ std::string{ id } };
}

/// @brief A panel that starts hidden in the right column.
/// @param[in] id  the panel id.
/// @return its presentation.
[[nodiscard]] PanelInfo hiddenPanel(const std::string & id)
{
    return { .id = id, .title = id, .slot = gfc::gui::DockSlot::RIGHT, .start = gfc::gui::PanelStart::HIDDEN, .padding = {} };
}

/// @brief A workbench with the example opened.
/// @return the workbench.
[[nodiscard]] Workbench openExample()
{
    Workbench bench{ formats() };
    const std::array paths{ example() };
    bench.open(paths);
    return bench;
}

/// @brief The labels of a menu, section by section.
/// @param[in] bench  the workbench.
/// @param[in] menu   the menu name.
/// @return the labels.
[[nodiscard]] std::vector<std::vector<std::string>> menuLabels(const Workbench & bench, std::string_view menu)
{
    const auto label_of = [](const gfc::ui::Command<Workbench> & entry)
    {
        return entry.info().label;
    };
    const auto labels_of = [&label_of](const std::vector<gfc::ui::Command<Workbench>> & section)
    {
        return section | std::views::transform(label_of) | std::ranges::to<std::vector>();
    };
    return bench.commands().sections(menu) | std::views::transform(labels_of) | std::ranges::to<std::vector>();
}

TEST(Workbench, RegistersTheEditorAndApplicationCommandsInMenus)
{
    const Workbench bench{ formats() };

    EXPECT_EQ(bench.commands().menus(), (std::vector<std::string>{ "File", "Edit", "View" }));
    const std::vector<std::vector<std::string>> file{
        { "New flow", "Open...", "Open folder...", "Reload" },
        { "Save", "Save as..." },
        { "Quit" },
    };
    EXPECT_EQ(menuLabels(bench, "File"), file);
    EXPECT_EQ(bench.commands().shortcut(command(ids::QUIT)), keys(Key::Q, true));
}

TEST(Workbench, AddsAToggleForEveryPanel)
{
    Workbench bench{ formats() };

    bench.addPanel(hiddenPanel("extra"));

    EXPECT_FALSE(bench.panelVisible("extra"));
    EXPECT_FALSE(bench.panelVisible("unknown"));
    const auto toggle = bench.commands().find(command("view.panel.extra"));
    ASSERT_TRUE(toggle.has_value());
    EXPECT_EQ(toggle->checked(bench), false);
    EXPECT_TRUE(bench.run("view.panel.extra"));
    EXPECT_TRUE(bench.panelVisible("extra"));
    EXPECT_EQ(bench.panels().size(), 1U);
    EXPECT_CONTRACT_VIOLATION(bench.addPanel(hiddenPanel("extra")));
    EXPECT_FALSE(bench.run("view.nothing"));
}

TEST(Workbench, KeepsAnAlwaysShownPanelShown)
{
    Settings settings;
    settings.panels = { { "view", false } }; // hidden by an older version, which could close it
    Workbench bench{ formats(), settings };
    PanelInfo always = hiddenPanel("view");
    always.start = gfc::gui::PanelStart::ALWAYS;

    bench.addPanel(always);
    EXPECT_TRUE(bench.panelVisible("view"));
    EXPECT_FALSE(bench.commands().find(command("view.panel.view")).has_value()); // no View menu toggle

    bench.setPanelVisible("view", false);
    EXPECT_TRUE(bench.panelVisible("view"));

    bench.addPanel(hiddenPanel("extra"));
    bench.run("view.panel.extra");
    bench.resetLayout();
    EXPECT_TRUE(bench.panelVisible("view"));
    EXPECT_FALSE(bench.panelVisible("extra"));
}

TEST(Workbench, AppliesTheSettings)
{
    Settings settings;
    settings.theme = gfc::ui::ThemeKind::LIGHT;
    settings.panels = { { "extra", true } };
    settings.shortcuts = {
        { std::string{ editor_ids::SELECT_ALL }, keys(Key::F8) },
        { std::string{ editor_ids::FIT_VIEW }, keys(Key::Z, true) }, // taken by Undo
        { "view.panel.extra", keys(Key::F3) },
        { "no.such_command", keys(Key::F4) },
    };

    Workbench bench{ formats(), settings };
    bench.addPanel(hiddenPanel("extra"));

    EXPECT_EQ(bench.theme(), gfc::ui::ThemeKind::LIGHT);
    EXPECT_TRUE(bench.panelVisible("extra"));
    EXPECT_EQ(bench.commands().shortcut(command(editor_ids::SELECT_ALL)), keys(Key::F8));
    EXPECT_EQ(bench.commands().shortcut(command(editor_ids::FIT_VIEW)), keys(Key::F));
    EXPECT_EQ(bench.commands().shortcut(command("view.panel.extra")), keys(Key::F3));
    EXPECT_EQ(bench.settingsWarnings().size(), 1U);
    EXPECT_FALSE(bench.settings().shortcuts.contains(editor_ids::FIT_VIEW)); // dropped
    EXPECT_TRUE(bench.settings().shortcuts.contains("no.such_command"));     // kept for a later version
}

TEST(Workbench, StoresOnlyChangedShortcuts)
{
    Workbench bench{ formats() };
    const CommandId select_all = command(editor_ids::SELECT_ALL);

    bench.startCapture(select_all);
    EXPECT_EQ(bench.capturing(), select_all);
    ASSERT_TRUE(bench.bindShortcut(select_all, keys(Key::F8)).has_value());
    EXPECT_EQ(bench.capturing(), std::nullopt);
    EXPECT_EQ(bench.settings().shortcuts.at(std::string{ editor_ids::SELECT_ALL }), keys(Key::F8));

    EXPECT_EQ(bench.bindShortcut(select_all, keys(Key::Z, true)).error(), "Ctrl+Z is already used by 'Undo'");
    ASSERT_TRUE(bench.bindShortcut(select_all, keys(Key::A, true)).has_value()); // the default again
    EXPECT_TRUE(bench.settings().shortcuts.empty());

    ASSERT_TRUE(bench.bindShortcut(select_all, std::nullopt).has_value());
    EXPECT_EQ(bench.settings().shortcuts.at(std::string{ editor_ids::SELECT_ALL }), std::nullopt);
    bench.resetShortcuts();
    EXPECT_TRUE(bench.settings().shortcuts.empty());
    EXPECT_EQ(bench.commands().shortcut(select_all), keys(Key::A, true));

    bench.startCapture(select_all);
    bench.cancelCapture();
    EXPECT_EQ(bench.capturing(), std::nullopt);
}

TEST(Workbench, RecordsTheKeysPressedForACommand)
{
    Workbench bench{ formats() };
    const CommandId fit = command(editor_ids::FIT_VIEW);
    EXPECT_CONTRACT_VIOLATION(bench.recordCapture(keys(Key::F8)));

    bench.startCapture(fit);
    bench.recordCapture(keys(Key::Z, true)); // taken by Undo
    EXPECT_EQ(bench.captureError(), "Ctrl+Z is already used by 'Undo'");
    EXPECT_EQ(bench.capturing(), std::nullopt);

    bench.startCapture(fit);
    EXPECT_TRUE(bench.captureError().empty());
    bench.recordCapture(keys(Key::ESCAPE));
    EXPECT_EQ(bench.capturing(), std::nullopt);
    EXPECT_EQ(bench.commands().shortcut(fit), keys(Key::F));

    bench.startCapture(fit);
    bench.recordCapture(keys(Key::F9));
    EXPECT_EQ(bench.commands().shortcut(fit), keys(Key::F9));
}

TEST(Workbench, RemembersOpenedPaths)
{
    Workbench bench = openExample();
    EXPECT_TRUE(bench.session().document().hasFlow());
    const std::vector<std::filesystem::path> first{ example() };
    EXPECT_TRUE(std::ranges::equal(bench.recent(), first));

    const std::array<std::filesystem::path, 2> both{ "/missing/a.json", "/missing/b.json" };
    bench.open(both);

    const std::vector<std::filesystem::path> expected{ "/missing/a.json", "/missing/b.json", example() };
    EXPECT_TRUE(std::ranges::equal(bench.recent(), expected));
}

TEST(Workbench, QuitsAndAsksAboutUnsavedChangesFirst)
{
    Workbench bench = openExample();
    EXPECT_CONTRACT_VIOLATION(bench.answer(gfc::editor::Answer::DISCARD));

    EXPECT_TRUE(bench.run(ids::QUIT));
    EXPECT_EQ(bench.takeRequests(), std::vector<AppRequest>{ gfc::gui::CloseApplication{} });

    ASSERT_TRUE(bench.session().placeNode("consumer.three_phase", {}));
    bench.quit();
    EXPECT_TRUE(bench.takeRequests().empty());
    ASSERT_TRUE(bench.session().pending().has_value());
    EXPECT_FALSE(bench.run(ids::QUIT)); // no command runs while the question waits

    bench.answer(gfc::editor::Answer::DISCARD);
    EXPECT_EQ(bench.takeRequests(), std::vector<AppRequest>{ gfc::gui::CloseApplication{} });
}

TEST(Workbench, SwitchesTheThemeAndResetsTheLayout)
{
    Workbench bench{ formats() };
    bench.addPanel(hiddenPanel("extra"));
    bench.setPanelVisible("extra", true);

    EXPECT_TRUE(bench.run(ids::DARK_THEME));
    EXPECT_TRUE(bench.run(ids::RESET_LAYOUT));

    EXPECT_EQ(bench.theme(), gfc::ui::ThemeKind::LIGHT);
    EXPECT_FALSE(bench.panelVisible("extra"));
    const std::vector<AppRequest> expected{ gfc::gui::ChangeTheme{ .theme = gfc::ui::ThemeKind::LIGHT }, gfc::gui::ResetLayout{} };
    EXPECT_EQ(bench.takeRequests(), expected);
    EXPECT_EQ(bench.commands().find(command(ids::DARK_THEME))->checked(bench), false);
}

TEST(Workbench, EveryCommandWaitsForTheAnswerToAQuestion)
{
    Workbench bench = openExample();
    bench.session().selectAll();
    ASSERT_TRUE(bench.session().placeNode("consumer.three_phase", {}));
    bench.quit();
    ASSERT_TRUE(bench.session().pending().has_value());

    for (const gfc::ui::Command<Workbench> & command : bench.commands().commands())
    {
        EXPECT_FALSE(command.enabled(bench)) << command.info().id.get();
    }
}

TEST(Workbench, OffersOnlyOpeningQuittingAndTheLookWithoutALibrary)
{
    const Workbench bench{ formats() };
    const std::vector<std::string> expected{
        std::string{ ids::OPEN },       std::string{ ids::OPEN_FOLDER },  std::string{ ids::QUIT },
        std::string{ ids::DARK_THEME }, std::string{ ids::RESET_LAYOUT },
    };
    std::vector<std::string> enabled;
    for (const gfc::ui::Command<Workbench> & command : bench.commands().commands())
    {
        if (command.enabled(bench))
        {
            enabled.push_back(command.info().id.get());
        }
    }
    EXPECT_EQ(enabled, expected);
}

/// An action that is never enabled and does nothing.
struct NoAction
{
    /// @brief Never enabled.
    /// @return false.
    [[nodiscard]] static bool enabled(const Workbench & /*bench*/) noexcept
    {
        return false;
    }

    /// @brief Does nothing.
    static void run(Workbench & /*bench*/) noexcept {}
};

TEST(Workbench, RefusesTakenIdsAndShortcuts)
{
    Workbench bench{ formats() };
    gfc::ui::CommandRegistry<Workbench> registry = bench.commands();
    const gfc::ui::Command<Workbench> open = *registry.find(command(ids::OPEN));
    gfc::ui::CommandInfo other = open.info();
    other.id = command("file.other");
    const gfc::ui::Command<Workbench> same_keys{ other, NoAction{} }; // the shortcut of Open

    EXPECT_FALSE(registry.add(open).has_value());
    EXPECT_FALSE(registry.add(same_keys).has_value());
    EXPECT_FALSE(registry.bind(command("nope"), std::nullopt).has_value());
    EXPECT_EQ(registry.shortcut(command("nope")), std::nullopt);
    EXPECT_FALSE(bench.bindShortcut(command(ids::NEW_FLOW), keys(Key::O, true)).has_value());
    EXPECT_EQ(bench.commands().shortcut(command(ids::NEW_FLOW)), keys(Key::N, true));
}

TEST(Workbench, AsksForFileDialogs)
{
    Workbench empty{ formats() };
    EXPECT_FALSE(empty.run(ids::NEW_FLOW)); // no library to take nodes from
    EXPECT_FALSE(empty.run(ids::SAVE_AS));
    EXPECT_TRUE(empty.run(ids::OPEN));
    EXPECT_EQ(empty.takeDialog(), gfc::gui::FileDialog::OPEN);
    EXPECT_EQ(empty.takeDialog(), std::nullopt);
    EXPECT_TRUE(empty.run(ids::OPEN_FOLDER));
    EXPECT_EQ(empty.takeDialog(), gfc::gui::FileDialog::OPEN_FOLDER);

    Workbench bench = openExample();
    EXPECT_TRUE(bench.run(ids::NEW_FLOW));
    EXPECT_FALSE(bench.session().document().hasFile());
    ASSERT_TRUE(bench.session().placeNode("consumer.three_phase", {}));
    EXPECT_TRUE(bench.run(editor_ids::SAVE)); // a new flow has no file yet
    EXPECT_EQ(bench.takeDialog(), gfc::gui::FileDialog::SAVE_AS);
    EXPECT_TRUE(bench.run(ids::SAVE_AS));
    EXPECT_EQ(bench.takeDialog(), gfc::gui::FileDialog::SAVE_AS);
}

TEST(CanvasCommands, PlaceNodesAndRemoveLinks)
{
    Workbench bench = openExample();
    const gfc::ui::CommandInfo info{ .id = command("canvas.test"), .label = "test", .menu = {}, .group = {}, .shortcut = std::nullopt };
    const gfc::ui::Command<Workbench> place{
        info,
        gfc::gui::PlaceNodeAt{
            .type = "consumer.three_phase",
            .position = { .x = 1.0F, .y = 2.0F },
        },
    };
    const gfc::model::PinRef into = bench.session().document().flow().links.front().to;
    const gfc::ui::Command<Workbench> remove{ info, gfc::gui::RemoveLinkInto{ .to = into } };
    const std::size_t links = bench.session().document().flow().links.size();

    EXPECT_TRUE(bench.run(place));
    EXPECT_TRUE(bench.run(remove));

    EXPECT_TRUE(bench.session().document().flow().findNode("three_phase_1").has_value());
    EXPECT_EQ(bench.session().document().flow().links.size(), links - 1);
    const Workbench empty{ formats() };
    EXPECT_FALSE(place.enabled(empty));
    EXPECT_FALSE(remove.enabled(empty));

    bench.quit(); // asks about the unsaved changes first
    EXPECT_FALSE(place.enabled(bench));
    EXPECT_FALSE(remove.enabled(bench));
}

TEST(ParameterFields, FollowTheStoredValueUntilEdited)
{
    Workbench bench = openExample();
    gfc::gui::ParameterFields fields;
    fields.follow(bench.session(), "light");

    EXPECT_EQ(fields.text("P_phase", "2 kW"), "2 kW");
    fields.setEditing("P_phase", true);
    fields.text("P_phase", "2 kW") = "5 kW"; // the user types
    EXPECT_EQ(fields.text("P_phase", "3 kW"), "5 kW");
    fields.setEditing("cos_phi", false); // another field: no effect
    fields.setEditing("P_phase", false);
    EXPECT_EQ(fields.text("P_phase", "3 kW"), "3 kW");

    fields.follow(bench.session(), "sound");
    EXPECT_EQ(fields.text("P_phase", "3 kW"), "3 kW");
    fields.follow(bench.session(), gfc::model::PinRef{ .node = "main", .pin = "outlets", .index = 1 });
    EXPECT_TRUE(fields.following());
    fields.follow(bench.session(), std::nullopt);
    EXPECT_FALSE(fields.following());
    EXPECT_FALSE(bench.session().document().canUndo()); // following alone changes nothing
}

TEST(ParameterFields, ApplyATextOrKeepItWithTheReason)
{
    Workbench bench = openExample();
    gfc::gui::ParameterFields fields;
    EXPECT_CONTRACT_VIOLATION(fields.commit(bench.session(), "P_phase"));
    fields.follow(bench.session(), "light");

    fields.text("P_phase", "2 kW") = "4 kW";
    EXPECT_TRUE(fields.commit(bench.session(), "P_phase"));
    EXPECT_EQ(bench.session().document().flow().findNode("light")->parameters.at("P_phase").text, "4 kW");

    fields.text("P_phase", "4 kW") = "lots";
    EXPECT_FALSE(fields.commit(bench.session(), "P_phase"));
    ASSERT_TRUE(fields.error("P_phase").has_value());
    EXPECT_EQ(fields.text("P_phase", "4 kW"), "lots"); // kept for correcting

    fields.follow(bench.session(), "sound");
    EXPECT_FALSE(fields.error("P_phase").has_value());
}

TEST(ParameterFields, ApplyATextToALink)
{
    Workbench bench = openExample();
    gfc::gui::ParameterFields fields;
    const gfc::model::PinRef cable{ .node = "main", .pin = "outlets", .index = 1 };
    fields.follow(bench.session(), cable);

    fields.text("length", "75 m") = "60 m";
    EXPECT_TRUE(fields.commit(bench.session(), "length"));
    EXPECT_EQ(bench.session().document().flow().findLink(cable)->parameters.at("length").text, "60 m");

    fields.text("length", "60 m") = "60 V";
    EXPECT_FALSE(fields.commit(bench.session(), "length"));
    ASSERT_TRUE(fields.error("length").has_value());
}

/// @brief Tells whether the session shows a warning, e.g. why an edit was refused.
/// @param[in] bench  the workbench.
/// @return true if its notice is a warning.
[[nodiscard]] bool warned(const Workbench & bench)
{
    const auto & notice = bench.session().notice();
    return notice.has_value() && notice->severity == gfc::core::Severity::WARNING;
}

/// @brief Types into a parameter field without leaving it.
/// @param[in,out] fields     the fields.
/// @param[in]     parameter  the parameter name and the typed text.
/// @param[in]     stored     the stored value.
void typeValue(gfc::gui::ParameterFields & fields, const gfc::model::ParameterInput & parameter, std::string_view stored)
{
    fields.setEditing(parameter.name, true);
    fields.text(parameter.name, stored) = parameter.text;
}

TEST(ParameterFields, GiveATypedValueToItsItemWhenAnotherOneIsSelected)
{
    Workbench bench = openExample();
    const gfc::model::PinRef cable{ .node = "main", .pin = "outlets", .index = 1 };
    const gfc::model::ParameterValues sound = bench.session().document().flow().findNode("sound")->parameters;
    gfc::gui::ParameterFields fields;

    fields.follow(bench.session(), "light");
    typeValue(fields, { .name = "P_phase", .text = "7 kW" }, "2 kW");
    fields.follow(bench.session(), "sound");
    EXPECT_EQ(bench.session().document().flow().findNode("light")->parameters.at("P_phase").text, "7 kW");
    EXPECT_EQ(fields.text("P_phase", "3 kW"), "3 kW");

    fields.follow(bench.session(), cable);
    typeValue(fields, { .name = "length", .text = "60 m" }, "75 m");
    fields.follow(bench.session(), std::nullopt); // nothing is selected
    EXPECT_EQ(bench.session().document().flow().findLink(cable)->parameters.at("length").text, "60 m");
    EXPECT_EQ(bench.session().document().flow().findNode("sound")->parameters, sound);
}

TEST(ParameterFields, ChangeNothingWhenAnUntouchedOrRefusedFieldIsLeft)
{
    Workbench bench = openExample();
    gfc::gui::ParameterFields fields;

    fields.follow(bench.session(), "light");
    typeValue(fields, { .name = "cos_phi", .text = "1" }, "1"); // the default, which the flow does not store
    fields.follow(bench.session(), "sound");
    EXPECT_FALSE(bench.session().document().canUndo());
    EXPECT_FALSE(warned(bench));

    typeValue(fields, { .name = "P_phase", .text = "lots" }, "3 kW");
    fields.follow(bench.session(), "light");
    EXPECT_FALSE(bench.session().document().canUndo());
    EXPECT_TRUE(warned(bench)); // the user learns that the value was not taken
}

TEST(ParameterFields, DropATypedValueWhenItsItemIsGone)
{
    Workbench bench = openExample();
    const gfc::model::PinRef cable{ .node = "main", .pin = "outlets", .index = 1 };
    gfc::gui::ParameterFields fields;

    fields.follow(bench.session(), cable);
    typeValue(fields, { .name = "length", .text = "60 m" }, "75 m");
    ASSERT_TRUE(bench.session().removeLink(cable));
    fields.follow(bench.session(), std::nullopt);
    EXPECT_FALSE(bench.session().document().flow().findLink(cable).has_value());
    EXPECT_FALSE(warned(bench));

    fields.follow(bench.session(), "light");
    typeValue(fields, { .name = "P_phase", .text = "7 kW" }, "2 kW");
    bench.session().newFlow(); // another flow is shown
    fields.follow(bench.session(), std::nullopt);
    EXPECT_TRUE(bench.session().document().flow().nodes.empty());
    EXPECT_FALSE(fields.following());
}

TEST(Workbench, RenamesExactlyOneSelectedNode)
{
    Workbench bench = openExample();
    const auto enabled = [&bench]
    {
        return bench.commands().find(command(ids::RENAME))->enabled(bench);
    };
    bench.session().clearSelection();
    EXPECT_FALSE(enabled());
    bench.session().selectAll();
    EXPECT_FALSE(enabled());
    bench.session().selectLink({ .node = "main", .pin = "outlets", .index = 1 });
    EXPECT_FALSE(enabled());
    bench.session().select("light");
    EXPECT_TRUE(enabled());

    EXPECT_FALSE(bench.renaming());
    bench.run(ids::RENAME);
    EXPECT_TRUE(bench.renaming());
    EXPECT_TRUE(bench.takeRenaming());
    EXPECT_FALSE(bench.takeRenaming());
}

/// @brief The stored name of a node.
/// @param[in] bench  the workbench.
/// @param[in] id     the node id.
/// @return its label.
[[nodiscard]] std::string labelOf(const Workbench & bench, std::string_view id)
{
    return bench.session().document().flow().findNode(id)->label;
}

TEST(NameField, FollowsTheStoredNameUntilEdited)
{
    Workbench bench = openExample();
    gfc::gui::NameField field;
    EXPECT_CONTRACT_VIOLATION(field.commit(bench.session()));
    field.follow(bench.session(), "light");

    EXPECT_EQ(field.text("Light"), "Light");
    field.setEditing(true);
    field.text("Light") = "Front"; // the user types
    field.follow(bench.session(), "light");
    EXPECT_EQ(field.text("Light"), "Front");
    EXPECT_TRUE(field.commit(bench.session()));
    EXPECT_EQ(labelOf(bench, "light"), "Front");
    field.setEditing(false);
    EXPECT_EQ(field.text("Light"), "Light"); // e.g. after undo
}

TEST(NameField, GivesATypedNameToItsNodeWhenAnotherOneIsSelected)
{
    Workbench bench = openExample();
    const std::string sound = labelOf(bench, "sound");
    gfc::gui::NameField field;
    field.follow(bench.session(), "light");
    field.text(labelOf(bench, "light")) = "Front";
    field.setEditing(true);

    field.follow(bench.session(), "sound");

    EXPECT_EQ(labelOf(bench, "light"), "Front");
    EXPECT_EQ(labelOf(bench, "sound"), sound);
    EXPECT_EQ(field.text(sound), sound);

    field.text(sound) = "PA";
    field.setEditing(true);
    field.follow(bench.session(), std::nullopt); // nothing is selected
    EXPECT_EQ(labelOf(bench, "sound"), "PA");
    EXPECT_FALSE(field.following());
}

TEST(NameField, DropsATypedNameWhenItsNodeIsGone)
{
    Workbench bench = openExample();
    gfc::gui::NameField field;
    const auto type_name = [&]
    {
        field.follow(bench.session(), "light");
        field.text({}) = "Front";
        field.setEditing(true);
    };
    type_name();
    ASSERT_TRUE(bench.session().apply(gfc::editor::RemoveNodes{ .ids = { "light" } }));
    field.follow(bench.session(), std::nullopt);
    EXPECT_FALSE(bench.session().document().flow().findNode("light").has_value());
    bench.session().undo();

    type_name();
    bench.session().newFlow(); // another flow is shown
    field.follow(bench.session(), std::nullopt);
    EXPECT_TRUE(bench.session().document().flow().nodes.empty());

    bench.session().open(std::array{ example() });
    type_name();
    bench.session().open(std::array{ example() / "libraries" }); // no flow at all
    field.follow(bench.session(), std::nullopt);
    EXPECT_FALSE(bench.session().document().hasFlow());
    EXPECT_FALSE(field.following());
}

TEST(LibraryPanel, FiltersByIdAndTitleIgnoringCase)
{
    gfc::model::NodeType type;
    type.id = "consumer.three_phase";
    type.title = "Three-phase consumer";

    EXPECT_TRUE(gfc::gui::LibraryPanel::matches(type, ""));
    EXPECT_TRUE(gfc::gui::LibraryPanel::matches(type, "THREE"));
    EXPECT_TRUE(gfc::gui::LibraryPanel::matches(type, "consumer.t"));
    EXPECT_FALSE(gfc::gui::LibraryPanel::matches(type, "generator"));
}

} // namespace
