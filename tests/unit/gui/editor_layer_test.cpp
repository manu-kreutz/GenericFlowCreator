#include "contract_violation.hpp"

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h> // FindWindowByName: which panels are drawn

#ifndef _WIN32
#    include <sys/resource.h> // setrlimit: a folder that cannot be opened, even as root
#endif

import std;
import gfc.core;
import gfc.data;
import gfc.editor;
import gfc.gui.app;
import gfc.gui.settings;
import gfc.io.json;
import gfc.model;
import gfc.ui;
import gfc.ui.imgui;

namespace {

using gfc::gui::EditorLayer;
using gfc::ui::AppContext;
using gfc::ui::Rect;
using gfc::ui::ThemeKind;
using gfc::ui::WindowState;

/// @brief The shipped example: a library and a flow.
/// @return its folder.
[[nodiscard]] std::filesystem::path example()
{
    return std::filesystem::path{ GFC_EXAMPLES_DIR };
}

/// Display size of the headless frames in pixels.
constexpr ImVec2 DISPLAY_SIZE{ 1280.0F, 800.0F };

/// Height of the custom title bar in the tests, in pixels.
constexpr float CAPTION_HEIGHT = 40.0F;

/// Duration of one headless frame in seconds (ImGui needs a positive step).
constexpr float FRAME_STEP = 1.0F / 60.0F;

/// A Dear ImGui context without a window or GPU: frames are built and thrown away, so the editor layer
/// runs exactly as in the application, only without pixels.
class HeadlessImGui
{
public:
    /// @brief Creates the context for a fixed display size.
    HeadlessImGui()
    {
        ImGui::CreateContext();
        ImGuiIO & io = ImGui::GetIO();
        io.DisplaySize = DISPLAY_SIZE;
        io.DeltaTime = FRAME_STEP;
        io.IniFilename = nullptr;
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard; // as in the application
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // font textures are requested, never uploaded
    }

    HeadlessImGui(const HeadlessImGui &) = delete ("the ImGui context is unique");
    HeadlessImGui(HeadlessImGui &&) = delete ("the ImGui context is unique");
    HeadlessImGui & operator=(const HeadlessImGui &) = delete ("the ImGui context is unique");
    HeadlessImGui & operator=(HeadlessImGui &&) = delete ("the ImGui context is unique");

    /// @brief Destroys the context.
    ~HeadlessImGui()
    {
        ImGui::DestroyContext();
    }

    /// @brief Runs the layer's UI for one frame.
    /// @param[in,out] layer    the editor layer.
    /// @param[in,out] context  the application services.
    static void frame(EditorLayer & layer, AppContext & context)
    {
        ImGui::NewFrame();
        layer.onUi(context);
        ImGui::Render();
    }
};

/// @brief The supported file formats, as in main.cpp.
/// @return JSON only.
[[nodiscard]] gfc::data::FormatSet formats()
{
    return gfc::data::FormatSet{ { gfc::io::json::format() } };
}

/// @brief The context of an application whose UI draws the title bar.
/// @return a dark-themed context.
[[nodiscard]] AppContext customChromeContext()
{
    const WindowState state{ .custom_title_bar = true, .maximized = false };
    return AppContext{ state, ThemeKind::DARK };
}

/// @brief The titles requested from the window since the last call.
/// @param[in,out] context  the application services.
/// @return the requested titles, in order.
[[nodiscard]] std::vector<std::string> requestedTitles(AppContext & context)
{
    std::vector<std::string> titles;
    for (const gfc::ui::WindowRequest & request : context.window().takeRequests())
    {
        if (const auto * title = std::get_if<gfc::ui::SetWindowTitle>(&request))
        {
            titles.push_back(title->title);
        }
    }
    return titles;
}

TEST(EditorLayer, OpensTheGivenPathsWhenAttached)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), { example() }, CAPTION_HEIGHT };

    layer.onAttach(context);
    HeadlessImGui::frame(layer, context);

    EXPECT_TRUE(layer.session().document().hasFlow());
    EXPECT_EQ(layer.session().document().path().filename(), "festival.json");
    ASSERT_TRUE(layer.session().notice().has_value());
    EXPECT_EQ(layer.session().notice()->severity, gfc::core::Severity::INFO);
}

TEST(EditorLayer, StartsEmptyWithoutPaths)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT };

    layer.onAttach(context);
    HeadlessImGui::frame(layer, context);

    EXPECT_FALSE(layer.session().document().hasFlow());
    EXPECT_EQ(requestedTitles(context), std::vector<std::string>{ "GenericFlowCreator" });
}

TEST(EditorLayer, NamesTheFlowInTheTitleOnce)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), { example() }, CAPTION_HEIGHT };
    layer.onAttach(context);

    constexpr int FRAMES = 3;
    for (int frame = 0; frame < FRAMES; ++frame)
    {
        HeadlessImGui::frame(layer, context);
    }

    EXPECT_EQ(requestedTitles(context), std::vector<std::string>{ "festival.json - GenericFlowCreator" });
}

TEST(EditorLayer, OpensDroppedFilesAndIgnoresOtherEvents)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT };
    const gfc::ui::Event dropped = gfc::ui::FilesDropped{ .paths = { example() } };
    const gfc::ui::Event focus = gfc::ui::WindowFocusChanged{};

    EXPECT_TRUE(layer.onEvent(dropped, context));
    EXPECT_FALSE(layer.onEvent(focus, context));
    EXPECT_TRUE(layer.session().document().hasFlow());
}

/// @brief Clicks with the left mouse button: one frame to move there, one to press and one to release.
/// @param[in,out] layer     the editor layer.
/// @param[in,out] context   the application services.
/// @param[in]     position  the click position in pixels.
void click(EditorLayer & layer, AppContext & context, ImVec2 position)
{
    ImGui::GetIO().AddMousePosEvent(position.x, position.y);
    HeadlessImGui::frame(layer, context);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    HeadlessImGui::frame(layer, context);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    HeadlessImGui::frame(layer, context);
}

/// @brief Holds or releases the key that a user holds for shortcuts: Ctrl, or Cmd on a Mac.
/// @param[in] held  true to hold it.
void holdCtrl(bool held)
{
    ImGuiIO & io = ImGui::GetIO();
    io.AddKeyEvent(io.ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl, held);
}

/// @brief Presses a key chord for one frame and releases it in the next.
/// @param[in,out] layer    the editor layer.
/// @param[in,out] context  the application services.
/// @param[in]     key      the key.
/// @param[in]     ctrl     whether Ctrl is held (Cmd on a Mac).
void pressKey(EditorLayer & layer, AppContext & context, ImGuiKey key, bool ctrl)
{
    holdCtrl(ctrl);
    ImGui::GetIO().AddKeyEvent(key, true);
    HeadlessImGui::frame(layer, context);
    ImGui::GetIO().AddKeyEvent(key, false);
    holdCtrl(false);
    HeadlessImGui::frame(layer, context);
}

TEST(EditorLayer, QuitsOnCtrlQ)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT };
    HeadlessImGui::frame(layer, context);

    pressKey(layer, context, ImGuiKey_Q, true);

    EXPECT_TRUE(context.closeRequested());
}

/// @brief The window requests other than titles since the last call.
/// @param[in,out] context  the application services.
/// @return the requests, in order.
[[nodiscard]] std::vector<gfc::ui::WindowRequest> windowActions(AppContext & context)
{
    std::vector<gfc::ui::WindowRequest> actions = context.window().takeRequests();
    std::erase_if(actions,
                  [](const gfc::ui::WindowRequest & request)
                  {
                      return std::holds_alternative<gfc::ui::SetWindowTitle>(request);
                  });
    return actions;
}

TEST(EditorLayer, RunsCommandsByShortcut)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), { example() }, CAPTION_HEIGHT };
    layer.onAttach(context);
    HeadlessImGui::frame(layer, context);

    pressKey(layer, context, ImGuiKey_A, true);
    EXPECT_EQ(layer.session().document().state().selection.size(), layer.session().document().flow().nodes.size());

    pressKey(layer, context, ImGuiKey_Escape, false);
    EXPECT_TRUE(layer.session().document().state().selection.empty());

    pressKey(layer, context, ImGuiKey_L, true); // the example stores no layout, so arranging changes it
    EXPECT_TRUE(layer.session().document().dirty());
    pressKey(layer, context, ImGuiKey_Z, true);
    EXPECT_FALSE(layer.session().document().dirty());
}

TEST(EditorLayer, MarksUnsavedChangesInTheTitle)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), { example() }, CAPTION_HEIGHT };
    layer.onAttach(context);
    HeadlessImGui::frame(layer, context);
    static_cast<void>(requestedTitles(context));

    pressKey(layer, context, ImGuiKey_L, true);

    EXPECT_EQ(requestedTitles(context), std::vector<std::string>{ "festival.json* - GenericFlowCreator" });
}

TEST(EditorLayer, DrawsWindowButtonsThatControlTheWindow)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT };
    HeadlessImGui::frame(layer, context);
    const float half = CAPTION_HEIGHT * 0.5F;

    click(layer, context, { DISPLAY_SIZE.x - (5.0F * half), half });
    EXPECT_EQ(windowActions(context), std::vector<gfc::ui::WindowRequest>{ gfc::ui::MinimizeWindow{} });

    click(layer, context, { DISPLAY_SIZE.x - (3.0F * half), half });
    EXPECT_EQ(windowActions(context), std::vector<gfc::ui::WindowRequest>{ gfc::ui::ToggleMaximizeWindow{} });

    click(layer, context, { DISPLAY_SIZE.x * 0.6F, half }); // the empty caption moves the window
    EXPECT_EQ(windowActions(context),
              std::vector<gfc::ui::WindowRequest>{ gfc::ui::BeginWindowDrag{ .region = gfc::ui::ChromeRegion::CAPTION } });
    click(layer, context, { DISPLAY_SIZE.x * 0.6F, half }); // the second click of a double click maximises
    EXPECT_EQ(windowActions(context), std::vector<gfc::ui::WindowRequest>{ gfc::ui::ToggleMaximizeWindow{} });

    click(layer, context, { DISPLAY_SIZE.x - half, half });
    EXPECT_TRUE(context.closeRequested());
}

TEST(EditorLayer, LeavesTheTitleBarToTheSystemWithoutCustomChrome)
{
    const HeadlessImGui imgui;
    AppContext context{ WindowState{ .custom_title_bar = false, .maximized = false }, ThemeKind::LIGHT };
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT };
    HeadlessImGui::frame(layer, context);

    click(layer, context, { DISPLAY_SIZE.x - 10.0F, 10.0F }); // where the close button would be

    EXPECT_FALSE(context.closeRequested());
    EXPECT_TRUE(windowActions(context).empty());
}

TEST(EditorLayer, OpensAPathTypedIntoTheOpenDialog)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT };
    HeadlessImGui::frame(layer, context);

    pressKey(layer, context, ImGuiKey_O, true); // File > Open...
    HeadlessImGui::frame(layer, context);       // the dialog appears and focuses its field
    ImGui::GetIO().AddInputCharactersUTF8(example().string().c_str());
    HeadlessImGui::frame(layer, context);
    pressKey(layer, context, ImGuiKey_Enter, false);

    EXPECT_TRUE(layer.session().document().hasFlow());
    EXPECT_FALSE(ImGui::GetIO().WantTextInput); // the dialog closed
    EXPECT_EQ(layer.workbench().recent().front(), example());
}

TEST(EditorLayer, OpensTheFileMenu)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT };
    HeadlessImGui::frame(layer, context);

    click(layer, context, { 20.0F, CAPTION_HEIGHT * 0.5F }); // the File menu

    EXPECT_TRUE(ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel));
}

/// @brief Tells whether a modal dialog is open.
/// @return true if any popup is open.
[[nodiscard]] bool dialogOpen()
{
    return ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
}

TEST(EditorLayer, ClosesAtOnceWithoutUnsavedChanges)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), { example() }, CAPTION_HEIGHT };
    layer.onAttach(context);
    HeadlessImGui::frame(layer, context);

    EXPECT_FALSE(layer.onEvent(gfc::ui::WindowCloseRequested{}, context)); // the application closes the window
}

TEST(EditorLayer, AsksBeforeClosingWithUnsavedChangesAndCanCancel)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), { example() }, CAPTION_HEIGHT };
    layer.onAttach(context);
    HeadlessImGui::frame(layer, context);
    pressKey(layer, context, ImGuiKey_L, true); // arranging changes the example's empty layout

    EXPECT_TRUE(layer.onEvent(gfc::ui::WindowCloseRequested{}, context)); // the window stays open
    HeadlessImGui::frame(layer, context);
    EXPECT_TRUE(dialogOpen());

    pressKey(layer, context, ImGuiKey_Escape, false);

    EXPECT_FALSE(dialogOpen());
    EXPECT_FALSE(context.closeRequested());
    EXPECT_TRUE(layer.session().document().dirty());
}

TEST(EditorLayer, AsksBeforeQuittingOrOpeningWithUnsavedChanges)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), { example() }, CAPTION_HEIGHT };
    layer.onAttach(context);
    HeadlessImGui::frame(layer, context);
    pressKey(layer, context, ImGuiKey_L, true);

    pressKey(layer, context, ImGuiKey_Q, true);
    EXPECT_FALSE(context.closeRequested());
    EXPECT_EQ(layer.session().pending(), gfc::editor::GuardedAction{ gfc::editor::Quit{} });
    pressKey(layer, context, ImGuiKey_Escape, false);

    click(layer, context, { DISPLAY_SIZE.x - (CAPTION_HEIGHT * 0.5F), CAPTION_HEIGHT * 0.5F }); // the close button
    EXPECT_FALSE(context.closeRequested());
    pressKey(layer, context, ImGuiKey_Escape, false);

    EXPECT_TRUE(layer.onEvent(gfc::ui::FilesDropped{ .paths = { example() } }, context));
    EXPECT_TRUE(std::holds_alternative<gfc::editor::OpenPaths>(*layer.session().pending()));
}

/// @brief Tells whether a panel's window was drawn in the last frame.
/// @param[in] info  the panel.
/// @return true if its window is active.
[[nodiscard]] bool panelDrawn(const gfc::gui::PanelInfo & info)
{
    const ImGuiWindow * window = ImGui::FindWindowByName(gfc::gui::windowName(info).c_str());
    return window != nullptr && window->Active;
}

/// @brief Runs a few frames, so that docking and fitting settle.
/// @param[in,out] layer    the editor layer.
/// @param[in,out] context  the application services.
void settle(EditorLayer & layer, AppContext & context)
{
    constexpr int FRAMES = 3;
    for (int frame = 0; frame < FRAMES; ++frame)
    {
        HeadlessImGui::frame(layer, context);
    }
}

/// A fresh temporary folder named after the running test, removed at the end of the test.
class TemporaryFolder
{
public:
    /// @brief Creates the folder (empty). Its path contains no link, as the file dialog returns it (on macOS, the
    /// folder for temporary files is behind one).
    TemporaryFolder() :
        _path(std::filesystem::canonical(std::filesystem::temp_directory_path())
              / std::format("gfc_gui_test_{}", ::testing::UnitTest::GetInstance()->current_test_info()->name()))
    {
        std::filesystem::remove_all(_path);
        std::filesystem::create_directories(_path);
    }

    TemporaryFolder(const TemporaryFolder &) = delete ("owns the folder");
    TemporaryFolder(TemporaryFolder &&) = delete ("owns the folder");
    TemporaryFolder & operator=(const TemporaryFolder &) = delete ("owns the folder");
    TemporaryFolder & operator=(TemporaryFolder &&) = delete ("owns the folder");

    /// @brief Removes the folder.
    ~TemporaryFolder()
    {
        std::error_code ignored;
        std::filesystem::remove_all(_path, ignored);
    }

    /// @brief The folder.
    /// @return its path.
    [[nodiscard]] const std::filesystem::path & path() const noexcept
    {
        return _path;
    }

private:
    std::filesystem::path _path; ///< The folder.
};

TEST(EditorLayer, DocksTheShownPanelsAndTogglesThem)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), { example() }, CAPTION_HEIGHT };
    layer.onAttach(context);
    settle(layer, context);
    gfc::gui::Workbench & bench = layer.workbench();

    for (const gfc::gui::PanelInfo & info : bench.panels())
    {
        EXPECT_EQ(panelDrawn(info), info.start != gfc::gui::PanelStart::HIDDEN) << info.id;
    }
    const ImGuiWindow * canvas = ImGui::FindWindowByName(gfc::gui::windowName(gfc::gui::CanvasPanel::info()).c_str());
    ASSERT_NE(canvas, nullptr);
    EXPECT_NE(canvas->DockId, 0U); // docked into the dockspace

    EXPECT_TRUE(bench.run("view.panel.problems"));
    EXPECT_TRUE(bench.run("view.panel.shortcuts"));
    settle(layer, context);
    EXPECT_FALSE(panelDrawn(gfc::gui::ProblemsPanel::info()));
    EXPECT_TRUE(panelDrawn(gfc::gui::ShortcutsPanel::info()));

    EXPECT_TRUE(bench.run(gfc::gui::app_command_id::RESET_LAYOUT));
    settle(layer, context);
    EXPECT_TRUE(panelDrawn(gfc::gui::ProblemsPanel::info()));
    EXPECT_FALSE(panelDrawn(gfc::gui::ShortcutsPanel::info()));
}

TEST(EditorLayer, InspectsTheSelectedNode)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), { example() }, CAPTION_HEIGHT };
    layer.onAttach(context);
    settle(layer, context);
    gfc::gui::Workbench & bench = layer.workbench();

    for (const std::string_view node : { "food", "stand_b", "gen" })
    {
        bench.session().focus(node);
        settle(layer, context);
        EXPECT_TRUE(panelDrawn(gfc::gui::InspectorPanel::info())) << node;
    }
    bench.run(gfc::editor::command_id::SELECT_ALL);
    settle(layer, context);
    EXPECT_TRUE(panelDrawn(gfc::gui::InspectorPanel::info()));
}

TEST(EditorLayer, OpensTheCanvasContextMenuOnARightClick)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), { example() }, CAPTION_HEIGHT };
    layer.onAttach(context);
    settle(layer, context);
    const ImGuiWindow * canvas = ImGui::FindWindowByName(gfc::gui::windowName(gfc::gui::CanvasPanel::info()).c_str());
    ASSERT_NE(canvas, nullptr);
    // A point near the bottom-left corner of the view: fitting leaves a free margin around the flow.
    const ImVec2 corner{ canvas->Pos.x + 10.0F, canvas->Pos.y + canvas->Size.y - 10.0F };

    ImGui::GetIO().AddMousePosEvent(corner.x, corner.y);
    HeadlessImGui::frame(layer, context);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Right, true);
    HeadlessImGui::frame(layer, context);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Right, false);
    settle(layer, context);

    EXPECT_TRUE(dialogOpen());
    pressKey(layer, context, ImGuiKey_Escape, false);
    EXPECT_FALSE(dialogOpen());
}

/// @brief Right-clicks at a point of the editor view.
/// @param[in,out] layer    the editor layer.
/// @param[in,out] context  the application services.
/// @param[in]     point    the point in view coordinates (relative to the view's top-left corner).
void rightClickCanvas(EditorLayer & layer, AppContext & context, gfc::ui::Vec2 point)
{
    const ImGuiWindow * canvas = ImGui::FindWindowByName(gfc::gui::windowName(gfc::gui::CanvasPanel::info()).c_str());
    ASSERT_NE(canvas, nullptr);
    const ImVec2 origin = canvas->DC.CursorStartPos;
    ImGui::GetIO().AddMousePosEvent(origin.x + point.x, origin.y + point.y);
    HeadlessImGui::frame(layer, context);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Right, true);
    HeadlessImGui::frame(layer, context);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Right, false);
    settle(layer, context);
}

/// @brief Presses keys one after the other, each for one frame.
/// @param[in,out] layer    the editor layer.
/// @param[in,out] context  the application services.
/// @param[in]     keys     the keys.
void pressKeys(EditorLayer & layer, AppContext & context, std::initializer_list<ImGuiKey> keys)
{
    for (const ImGuiKey key : keys)
    {
        pressKey(layer, context, key, false);
    }
}

/// @brief Gives a panel the keyboard focus, as a click on it would.
/// @param[in,out] layer    the editor layer.
/// @param[in,out] context  the application services.
/// @param[in]     info     the panel.
void focusPanel(EditorLayer & layer, AppContext & context, const gfc::gui::PanelInfo & info)
{
    ImGui::NewFrame();
    ImGui::SetWindowFocus(gfc::gui::windowName(info).c_str());
    layer.onUi(context);
    ImGui::Render();
    settle(layer, context);
}

/// @brief The view position of a point of the flow.
/// @param[in] layer  the editor layer.
/// @param[in] point  the point in canvas coordinates.
/// @return the point in view coordinates.
[[nodiscard]] gfc::ui::Vec2 inView(const EditorLayer & layer, gfc::ui::Vec2 point)
{
    return layer.session().document().state().canvas.toView(point);
}

/// @brief The middle of a link that no node covers.
/// @param[in] layer  the editor layer.
/// @return the input pin of the link and its middle in canvas coordinates.
[[nodiscard]] std::pair<gfc::model::PinRef, gfc::ui::Vec2> freeLinkMiddle(const EditorLayer & layer)
{
    const gfc::editor::Scene scene = layer.session().document().scene();
    for (const gfc::model::Link & link : layer.session().document().flow().links)
    {
        // The links are symmetric cubic curves, so their middle is the middle of their ends.
        const gfc::ui::Vec2 middle = (*scene.pinCenter(link.from) + *scene.pinCenter(link.to)) * 0.5F;
        const auto covers = [&](std::size_t index)
        {
            return scene.rect(index).contains(middle);
        };
        if (std::ranges::none_of(std::views::iota(std::size_t{ 0 }, scene.views.size()), covers))
        {
            return { link.to, middle };
        }
    }
    ADD_FAILURE() << "every link is covered by a node";
    return {};
}

// --- File browser ---------------------------------------------------------------------------------

/// @brief Creates an empty file.
/// @param[in] path  the file.
void touch(const std::filesystem::path & path)
{
    std::ofstream{ path } << "{}";
}

TEST(FileBrowser, ListsFoldersFirstThenTheSupportedFilesByName)
{
    const TemporaryFolder folder;
    std::filesystem::create_directories(folder.path() / "zeta");
    std::filesystem::create_directories(folder.path() / "Alpha");
    std::filesystem::create_directories(folder.path() / ".git");
    for (const char * name : { "b.json", "A.json", "notes.txt", ".hidden.json" })
    {
        touch(folder.path() / name);
    }
    gfc::gui::FileBrowser browser{ { ".json" } };

    ASSERT_TRUE(browser.go(folder.path()));

    using gfc::gui::BrowserEntry;
    const std::vector<BrowserEntry> expected{
        { .name = "Alpha", .directory = true },
        { .name = "zeta", .directory = true },
        { .name = "A.json", .directory = false },
        { .name = "b.json", .directory = false },
    };
    EXPECT_TRUE(std::ranges::equal(browser.entries(), expected));
    EXPECT_EQ(browser.directory(), std::filesystem::weakly_canonical(folder.path()));
    EXPECT_EQ(browser.error(), std::nullopt);
}

TEST(FileBrowser, LeavesOutSupportedNamesThatAreNoFiles)
{
    const TemporaryFolder folder;
    touch(folder.path() / "flow.json");
    std::error_code error;
    std::filesystem::create_symlink(folder.path() / "missing.json", folder.path() / "dangling.json", error);
    if (error)
    {
        GTEST_SKIP() << "cannot create links here: " << error.message(); // e.g. GCC's standard library on Windows
    }
    gfc::gui::FileBrowser browser{ { ".json" } };

    ASSERT_TRUE(browser.go(folder.path()));

    const std::vector<gfc::gui::BrowserEntry> expected{ { .name = "flow.json", .directory = false } };
    EXPECT_TRUE(std::ranges::equal(browser.entries(), expected));
}

TEST(FileBrowser, MovesUpAndReportsFoldersItCannotShow)
{
    const TemporaryFolder folder;
    std::filesystem::create_directories(folder.path() / "inner");
    touch(folder.path() / "flow.json");
    gfc::gui::FileBrowser browser{ { ".json" } };
    ASSERT_TRUE(browser.go(folder.path() / "inner"));

    EXPECT_TRUE(browser.up());
    EXPECT_EQ(browser.directory(), std::filesystem::weakly_canonical(folder.path()));

    EXPECT_FALSE(browser.go(folder.path() / "missing"));
    EXPECT_FALSE(browser.go(folder.path() / "flow.json")); // a file is no folder
    EXPECT_TRUE(browser.error().has_value());
    EXPECT_EQ(browser.directory(), std::filesystem::weakly_canonical(folder.path())); // stays where it was
    EXPECT_EQ(browser.entries().size(), 2U);

    ASSERT_TRUE(browser.go(std::filesystem::path{ "/" }));
    EXPECT_FALSE(browser.up()); // the root has no parent
}

TEST(FileBrowser, ReportsAFolderItCannotRead)
{
#ifndef _WIN32
    // Without free file descriptors the folder cannot be opened, whatever the user's rights (CI runs as
    // root, where permissions do not lock a folder). Finding the folder needs no descriptor. Every test
    // runs in a process of its own.
    const TemporaryFolder folder;
    gfc::gui::FileBrowser browser{ { ".json" } };
    rlimit limit{};
    ASSERT_EQ(getrlimit(RLIMIT_NOFILE, &limit), 0);
    const rlimit none{ .rlim_cur = 0, .rlim_max = limit.rlim_max };
    ASSERT_EQ(setrlimit(RLIMIT_NOFILE, &none), 0);

    const bool went = browser.go(folder.path());
    setrlimit(RLIMIT_NOFILE, &limit);

    EXPECT_FALSE(went);
    ASSERT_TRUE(browser.error().has_value());
    EXPECT_TRUE(browser.error()->starts_with("Cannot read")) << *browser.error();
#else
    GTEST_SKIP() << "needs setrlimit";
#endif
}

/// A folder with a sub-folder and a flow file for the file chooser.
class Chooser : public ::testing::Test
{
protected:
    TemporaryFolder folder;
    gfc::gui::FileChooser chooser{ { ".json" } };

    /// @brief Creates the files: sub/ and flow.json.
    void SetUp() override
    {
        std::filesystem::create_directories(folder.path() / "sub");
        touch(folder.path() / "flow.json");
    }

    /// @brief The canonical path of a file in the folder.
    /// @param[in] name  the file name, may be empty for the folder itself.
    /// @return the path as the chooser shows it.
    [[nodiscard]] std::string in(const std::filesystem::path & name) const
    {
        const std::filesystem::path root = std::filesystem::weakly_canonical(folder.path());
        return name.empty() ? root.string() : (root / name).make_preferred().string();
    }
};

TEST_F(Chooser, OpensAClickedFileOrFolder)
{
    using gfc::gui::ChooserMode;
    chooser.start(ChooserMode::OPEN, folder.path(), {});
    EXPECT_EQ(chooser.address(), in({}));
    EXPECT_EQ(chooser.path(), in({}));                 // nothing chosen: the folder is opened as a whole
    ASSERT_EQ(chooser.browser().entries().size(), 2U); // sub/, flow.json

    EXPECT_FALSE(chooser.click(1, false));
    EXPECT_EQ(chooser.path(), in("flow.json"));
    EXPECT_TRUE(chooser.chosen(1));
    EXPECT_FALSE(chooser.chosen(0));     // a folder is never shown as chosen
    EXPECT_TRUE(chooser.click(1, true)); // a double click opens the file

    EXPECT_FALSE(chooser.click(0, false));
    EXPECT_EQ(chooser.path(), in("sub")); // a folder can be opened as a whole
    EXPECT_EQ(chooser.address(), in({}));
    EXPECT_FALSE(chooser.click(0, true)); // a double click enters it
    EXPECT_EQ(chooser.address(), in("sub"));
    EXPECT_TRUE(chooser.browser().entries().empty());

    chooser.up();
    EXPECT_EQ(chooser.address(), in({}));
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(chooser.click(2, false)));

    const std::filesystem::path root = std::filesystem::weakly_canonical(folder.path()).root_path(); // "/", on Windows a drive
    chooser.start(ChooserMode::OPEN, root, {});
    chooser.up(); // the root has no parent
    EXPECT_EQ(chooser.address(), root.string());
}

TEST_F(Chooser, KeepsTheFileNameWhenSavingInAnotherFolder)
{
    using gfc::gui::ChooserMode;
    chooser.start(ChooserMode::SAVE, folder.path(), (folder.path() / "stage.json").string());
    EXPECT_EQ(chooser.path(), in("stage.json"));
    EXPECT_FALSE(chooser.chosen(1)); // flow.json is listed but not the file to save to

    EXPECT_FALSE(chooser.click(0, false)); // a click on a folder does not save into a folder
    EXPECT_EQ(chooser.path(), in("stage.json"));
    EXPECT_FALSE(chooser.click(0, true));
    EXPECT_EQ(chooser.path(), in("sub/stage.json"));

    chooser.start(ChooserMode::SAVE, folder.path(), {});
    EXPECT_EQ(chooser.path(), in(gfc::gui::FileChooser::DEFAULT_FILE_NAME)); // a new flow gets a name
    EXPECT_TRUE(chooser.click(1, true));                                     // overwrite an existing file
    EXPECT_EQ(chooser.path(), in("flow.json"));
}

TEST_F(Chooser, GoesWhereTheAddressBarSays)
{
    using gfc::gui::ChooserMode;
    chooser.start(ChooserMode::OPEN, folder.path(), {});

    chooser.address() = (folder.path() / "sub").string();
    EXPECT_FALSE(chooser.submitAddress()); // a folder is entered
    EXPECT_EQ(chooser.address(), in("sub"));

    chooser.address() = (folder.path() / "missing").string();
    EXPECT_FALSE(chooser.submitAddress());
    EXPECT_TRUE(chooser.browser().error().has_value());
    EXPECT_EQ(chooser.browser().directory(), in("sub")); // stays where it was

    chooser.address() = (folder.path() / "flow.json").string();
    EXPECT_TRUE(chooser.submitAddress()); // a file is opened at once
    EXPECT_EQ(chooser.path(), (folder.path() / "flow.json").string());
}

TEST_F(Chooser, StartsWhereTheDocumentCameFrom)
{
    const gfc::editor::Document none;
    EXPECT_EQ(gfc::gui::startFolder(none, false), std::filesystem::current_path());

    const std::array opened_folder{ folder.path() };
    EXPECT_EQ(gfc::gui::startFolder(gfc::editor::Document::open(opened_folder, formats()), false), folder.path());

    const std::array opened_file{ folder.path() / "flow.json" };
    EXPECT_EQ(gfc::gui::startFolder(gfc::editor::Document::open(opened_file, formats()), false), folder.path());

    const std::array relative_file{ std::filesystem::path{ "flow.json" } };
    EXPECT_EQ(gfc::gui::startFolder(gfc::editor::Document::open(relative_file, formats()), false), std::filesystem::current_path());

    const std::array example_folder{ example() };
    const gfc::editor::Document flow = gfc::editor::Document::open(example_folder, formats());
    ASSERT_TRUE(flow.hasFlow());
    EXPECT_EQ(gfc::gui::startFolder(flow, true), flow.path().parent_path()); // Save as starts next to the flow
}

/// @brief Moves the mouse to a point of the editor view and presses or releases the left button.
/// @param[in,out] layer    the editor layer.
/// @param[in,out] context  the application services.
/// @param[in]     point    the point in view coordinates.
/// @param[in]     down     whether the button is held.
void leftButtonAt(EditorLayer & layer, AppContext & context, gfc::ui::Vec2 point, bool down)
{
    const ImGuiWindow * canvas = ImGui::FindWindowByName(gfc::gui::windowName(gfc::gui::CanvasPanel::info()).c_str());
    ASSERT_NE(canvas, nullptr);
    const ImVec2 origin = canvas->DC.CursorStartPos;
    ImGui::GetIO().AddMousePosEvent(origin.x + point.x, origin.y + point.y);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down);
    HeadlessImGui::frame(layer, context);
}

/// @brief Opens the Open (Ctrl+O) or Save as (Ctrl+Shift+S) dialog and waits until its path field takes the keys.
/// @param[in,out] layer    the editor layer.
/// @param[in,out] context  the application services.
/// @param[in]     save_as  whether to open the Save as dialog.
void openPathDialog(EditorLayer & layer, AppContext & context, bool save_as)
{
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, save_as);
    pressKey(layer, context, save_as ? ImGuiKey_S : ImGuiKey_O, true);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, false);
    HeadlessImGui::frame(layer, context); // the field is focused one frame after the dialog appears
}

/// A layer on a copy of the example in a temporary folder, attached and settled, so tests can save.
class ExampleLayer : public ::testing::Test
{
protected:
    HeadlessImGui imgui;
    TemporaryFolder folder;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT };

    /// @brief Copies the example and opens the copy.
    void SetUp() override
    {
        std::filesystem::copy(example() / "libraries", folder.path());
        std::filesystem::copy(example() / "flows", folder.path());
        const std::array paths{ folder.path() };
        layer.onAttach(context);
        layer.workbench().open(paths);
        settle(layer, context);
    }

    /// @brief The workbench.
    /// @return the layer's workbench.
    [[nodiscard]] gfc::gui::Workbench & bench()
    {
        return layer.workbench();
    }

    /// @brief The active flow.
    /// @return the flow.
    [[nodiscard]] const gfc::model::Flow & flow() const
    {
        return layer.session().document().flow();
    }
};

TEST_F(ExampleLayer, FitsTheFlowIntoTheDockedCanvas)
{
    const ImGuiWindow * canvas = ImGui::FindWindowByName(gfc::gui::windowName(gfc::gui::CanvasPanel::info()).c_str());
    ASSERT_NE(canvas, nullptr);
    const gfc::ui::Rect view = gfc::ui::Rect::fromSize({}, { .x = canvas->ContentSize.x, .y = canvas->ContentSize.y });
    const gfc::editor::Scene scene = layer.session().document().scene();

    for (std::size_t index = 0; index < scene.views.size(); ++index)
    {
        const gfc::ui::Rect rect = scene.rect(index);
        EXPECT_TRUE(view.contains(inView(layer, rect.min)) && view.contains(inView(layer, rect.max))) << scene.views.at(index).id;
    }
}

TEST_F(ExampleLayer, PlacesANodeFromTheContextMenu)
{
    const gfc::ui::Vec2 click{ .x = 10.0F, .y = 300.0F };

    rightClickCanvas(layer, context, click);
    ASSERT_TRUE(dialogOpen());
    pressKeys(layer, context, { ImGuiKey_RightArrow, ImGuiKey_RightArrow, ImGuiKey_Enter }); // Add node > consumer > first

    ASSERT_TRUE(flow().findNode("three_phase_1").has_value());
    const gfc::ui::Vec2 placed = layer.session().document().state().positions.at("three_phase_1");
    EXPECT_NEAR(inView(layer, placed).x, click.x, 1.0F);
    EXPECT_NEAR(inView(layer, placed).y, click.y, 1.0F);
}

TEST_F(ExampleLayer, RemovesALinkFromTheContextMenu)
{
    const auto [into, middle] = freeLinkMiddle(layer);
    const std::size_t links = flow().links.size();

    rightClickCanvas(layer, context, inView(layer, middle));
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_UpArrow, ImGuiKey_Enter }); // Remove link

    EXPECT_EQ(flow().links.size(), links - 1);
    EXPECT_FALSE(std::ranges::contains(flow().links, into, &gfc::model::Link::to));
}

TEST_F(ExampleLayer, DeletesTheClickedNodeFromTheContextMenu)
{
    const gfc::editor::Scene scene = layer.session().document().scene();
    const gfc::ui::Vec2 centre = scene.rect(*scene.find("light")).center();

    rightClickCanvas(layer, context, inView(layer, centre));
    EXPECT_EQ(layer.session().document().state().selection, (gfc::editor::Selection{ "light" }));
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_UpArrow, ImGuiKey_Enter }); // Remove link

    EXPECT_FALSE(flow().findNode("light").has_value());
}

TEST_F(ExampleLayer, SelectsTheNodesInADraggedBox)
{
    const gfc::editor::Scene scene = layer.session().document().scene();
    const gfc::ui::Rect light = scene.rect(*scene.find("light"));
    const gfc::ui::Vec2 margin{ .x = 4.0F, .y = 4.0F };

    holdCtrl(true); // a plain drag on the background pans
    leftButtonAt(layer, context, inView(layer, light.min - margin), true);
    leftButtonAt(layer, context, inView(layer, light.center()), true);
    leftButtonAt(layer, context, inView(layer, light.max + margin), true); // the box is drawn while dragging
    leftButtonAt(layer, context, inView(layer, light.max + margin), false);
    holdCtrl(false);

    EXPECT_EQ(layer.session().document().state().selection, (gfc::editor::Selection{ "light" }));
}

TEST_F(ExampleLayer, PansWithALeftDragOnTheBackground)
{
    const gfc::ui::Vec2 start{ .x = 5.0F, .y = 5.0F }; // a corner of the view, outside the fitted flow
    const gfc::ui::Vec2 end = start + gfc::ui::Vec2{ .x = 40.0F, .y = 30.0F };
    const gfc::editor::Canvas & canvas = layer.session().document().state().canvas;
    const gfc::ui::Vec2 before = canvas.offset();

    leftButtonAt(layer, context, start, true);
    leftButtonAt(layer, context, end, true);
    leftButtonAt(layer, context, end, false);

    EXPECT_NEAR(canvas.offset().x, before.x + 40.0F, 0.01F);
    EXPECT_NEAR(canvas.offset().y, before.y + 30.0F, 0.01F);
}

TEST_F(ExampleLayer, PansWithTheArrowKeysWhileTheFlowHasTheFocus)
{
    focusPanel(layer, context, gfc::gui::CanvasPanel::info());
    const gfc::editor::Canvas & canvas = layer.session().document().state().canvas;
    const gfc::ui::Vec2 before = canvas.offset();

    pressKey(layer, context, ImGuiKey_RightArrow, false);
    EXPECT_LT(canvas.offset().x, before.x); // the view moves right, the flow left
    EXPECT_FLOAT_EQ(canvas.offset().y, before.y);

    pressKey(layer, context, ImGuiKey_DownArrow, false);
    EXPECT_LT(canvas.offset().y, before.y);

    const gfc::ui::Vec2 moved = canvas.offset();
    pressKeys(layer, context, { ImGuiKey_LeftArrow, ImGuiKey_UpArrow });
    EXPECT_GT(canvas.offset().x, moved.x);
    EXPECT_GT(canvas.offset().y, moved.y);
}

TEST_F(ExampleLayer, LeavesTheArrowKeysToOtherPanels)
{
    focusPanel(layer, context, gfc::gui::InspectorPanel::info());
    const gfc::editor::Canvas & canvas = layer.session().document().state().canvas;
    const gfc::ui::Vec2 before = canvas.offset();

    pressKey(layer, context, ImGuiKey_RightArrow, false);

    EXPECT_EQ(canvas.offset(), before);
}

TEST_F(ExampleLayer, WrapsTheHintOfTheEmptyInspector)
{
    bench().session().clearSelection();
    settle(layer, context);

    const ImGuiWindow * inspector = ImGui::FindWindowByName(gfc::gui::windowName(gfc::gui::InspectorPanel::info()).c_str());
    ASSERT_NE(inspector, nullptr);
    EXPECT_LE(inspector->ContentSize.x, inspector->WorkRect.GetWidth());
    EXPECT_GE(inspector->ContentSize.y, 2.0F * ImGui::GetFontSize()); // the hint is longer than one line
}

TEST_F(ExampleLayer, OpensADoubleClickedNodeInTheInspector)
{
    bench().setPanelVisible("inspector", false);
    settle(layer, context);
    const gfc::editor::Scene scene = layer.session().document().scene();
    const gfc::ui::Vec2 light = inView(layer, scene.rect(*scene.find("light")).center());

    leftButtonAt(layer, context, light, true);
    leftButtonAt(layer, context, light, false);
    leftButtonAt(layer, context, light, true);
    leftButtonAt(layer, context, light, false);
    settle(layer, context);

    EXPECT_EQ(layer.session().document().state().selection, (gfc::editor::Selection{ "light" }));
    EXPECT_TRUE(bench().panelVisible("inspector"));
    EXPECT_TRUE(panelDrawn(gfc::gui::InspectorPanel::info()));
    ASSERT_NE(GImGui->NavWindow, nullptr);
    EXPECT_EQ(std::string_view{ GImGui->NavWindow->Name }, gfc::gui::windowName(gfc::gui::InspectorPanel::info()));
}

TEST_F(ExampleLayer, ActsOnTheWholeSelectionWhenASelectedNodeIsRightClicked)
{
    bench().session().selectAll();
    settle(layer, context);
    const gfc::editor::Scene scene = layer.session().document().scene();

    rightClickCanvas(layer, context, inView(layer, scene.rect(*scene.find("light")).center()));
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_UpArrow, ImGuiKey_Enter }); // Delete

    EXPECT_TRUE(flow().nodes.empty());
}

TEST_F(ExampleLayer, TellsWhyADraggedLinkIsRefused)
{
    const gfc::editor::Scene scene = layer.session().document().scene();
    const gfc::model::PinRef free_outlet{ .node = "food", .pin = "outlets", .index = 4 };
    const gfc::model::PinRef generator{ .node = "gen", .pin = "outlets", .index = 1 };
    const std::size_t links = flow().links.size();

    leftButtonAt(layer, context, inView(layer, *scene.pinCenter(free_outlet)), true);
    leftButtonAt(layer, context, inView(layer, *scene.pinCenter(generator)), true);
    HeadlessImGui::frame(layer, context);
    EXPECT_TRUE(layer.session().linkHint().has_value());
    leftButtonAt(layer, context, inView(layer, *scene.pinCenter(generator)), false);

    EXPECT_EQ(flow().links.size(), links);
    ASSERT_TRUE(layer.session().notice().has_value());
    EXPECT_EQ(layer.session().notice()->severity, gfc::core::Severity::WARNING);
}

TEST_F(ExampleLayer, OpensRecentFilesAndEveryMenu)
{
    click(layer, context, { 20.0F, CAPTION_HEIGHT * 0.5F });                          // File
    pressKeys(layer, context, { ImGuiKey_End, ImGuiKey_RightArrow, ImGuiKey_Enter }); // Open recent > first
    EXPECT_EQ(layer.session().document().sources().front(), folder.path());

    click(layer, context, { 20.0F, CAPTION_HEIGHT * 0.5F });
    pressKeys(layer, context, { ImGuiKey_RightArrow, ImGuiKey_RightArrow, ImGuiKey_Escape }); // Edit, View
    EXPECT_FALSE(dialogOpen());
}

TEST_F(ExampleLayer, ChangesShortcutsInTheShortcutsPanel)
{
    bench().setPanelVisible("library", false); // the shortcuts panel shares its place
    bench().setPanelVisible("shortcuts", true);
    settle(layer, context);
    const gfc::ui::CommandId new_flow{ std::string{ gfc::gui::app_command_id::NEW_FLOW } };

    focusPanel(layer, context, gfc::gui::ShortcutsPanel::info());
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_Enter }); // from "Reset all" to the shortcut of "New flow"
    EXPECT_EQ(bench().capturing(), new_flow);
    pressKeys(layer, context, { ImGuiKey_F8 });
    EXPECT_EQ(bench().commands().shortcut(new_flow), (gfc::ui::Shortcut{ .key = gfc::ui::Key::F8, .modifiers = {} }));

    pressKeys(layer, context, { ImGuiKey_RightArrow, ImGuiKey_Enter }); // Clear
    EXPECT_EQ(bench().commands().shortcut(new_flow), std::nullopt);

    pressKeys(layer, context, { ImGuiKey_UpArrow, ImGuiKey_Enter }); // Reset all
    EXPECT_EQ(bench().commands().shortcut(new_flow), gfc::editor::ctrl(gfc::ui::Key::N));
}

TEST_F(ExampleLayer, EditsParametersInTheInspector)
{
    bench().session().focus("light");
    settle(layer, context);

    focusPanel(layer, context, gfc::gui::InspectorPanel::info());
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_DownArrow, ImGuiKey_Enter }); // past the name into P_phase
    ImGui::GetIO().AddInputCharactersUTF8("4 kW");
    HeadlessImGui::frame(layer, context);
    pressKeys(layer, context, { ImGuiKey_Enter });
    EXPECT_EQ(flow().findNode("light")->parameters.at("P_phase").text, "4 kW");

    pressKeys(layer, context, { ImGuiKey_Enter });
    ImGui::GetIO().AddInputCharactersUTF8("lots");
    HeadlessImGui::frame(layer, context);
    pressKeys(layer, context, { ImGuiKey_Enter });
    EXPECT_EQ(flow().findNode("light")->parameters.at("P_phase").text, "4 kW"); // refused
    ASSERT_TRUE(layer.session().notice().has_value());
    EXPECT_EQ(layer.session().notice()->severity, gfc::core::Severity::WARNING);
}

TEST_F(ExampleLayer, CommitsAParameterWhenItsFieldIsLeft)
{
    bench().session().focus("light");
    settle(layer, context);

    focusPanel(layer, context, gfc::gui::InspectorPanel::info());
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_DownArrow, ImGuiKey_Enter }); // past the name into P_phase
    ImGui::GetIO().AddInputCharactersUTF8("3 kW");
    HeadlessImGui::frame(layer, context);
    pressKeys(layer, context, { ImGuiKey_Tab }); // on to the next field
    EXPECT_EQ(flow().findNode("light")->parameters.at("P_phase").text, "3 kW");

    const gfc::model::Flow before = flow();
    pressKeys(layer, context, { ImGuiKey_Enter, ImGuiKey_Enter }); // into the field and out unchanged
    EXPECT_EQ(flow(), before);
}

/// @brief Types text into the field with the cursor.
/// @param[in,out] layer    the editor layer.
/// @param[in,out] context  the application services.
/// @param[in]     text     the text (UTF-8).
void typeText(EditorLayer & layer, AppContext & context, const char * text)
{
    ImGui::GetIO().AddInputCharactersUTF8(text);
    HeadlessImGui::frame(layer, context);
}

/// @brief The view position of the middle of a node.
/// @param[in] layer  the editor layer.
/// @param[in] id     the node id.
/// @return the point in view coordinates.
[[nodiscard]] gfc::ui::Vec2 nodeCentre(const EditorLayer & layer, std::string_view id)
{
    const gfc::editor::Scene scene = layer.session().document().scene();
    return inView(layer, scene.rect(*scene.find(id)).center());
}

TEST_F(ExampleLayer, RenamesTheSelectedNodeWithTheKeyboard)
{
    bench().session().focus("light");
    settle(layer, context);
    const std::string original = flow().findNode("light")->label;

    pressKey(layer, context, ImGuiKey_F2, false);
    settle(layer, context);
    EXPECT_FALSE(bench().renaming());
    EXPECT_TRUE(ImGui::GetIO().WantTextInput);
    typeText(layer, context, "B\xC3\xBChne");             // replaces the selected old name
    EXPECT_EQ(flow().findNode("light")->label, original); // nothing changes while typing
    pressKeys(layer, context, { ImGuiKey_Enter });
    EXPECT_EQ(flow().findNode("light")->label, "B\xC3\xBChne");

    bench().session().undo();
    EXPECT_EQ(flow().findNode("light")->label, original);
    EXPECT_FALSE(layer.session().document().canUndo()); // it was one step
}

TEST_F(ExampleLayer, KeepsTheNameOnEscapeAndRemovesItWhenEmptied)
{
    bench().session().focus("light");
    settle(layer, context);
    ASSERT_TRUE(bench().session().renameNode({ .node = "light", .label = "Front" }));
    settle(layer, context);

    pressKey(layer, context, ImGuiKey_F2, false);
    settle(layer, context);
    typeText(layer, context, "Back");
    pressKeys(layer, context, { ImGuiKey_Escape });
    settle(layer, context);
    EXPECT_EQ(flow().findNode("light")->label, "Front");

    pressKey(layer, context, ImGuiKey_F2, false);
    settle(layer, context);
    pressKeys(layer, context, { ImGuiKey_Backspace, ImGuiKey_Enter });
    EXPECT_EQ(flow().findNode("light")->label, "");
}

TEST_F(ExampleLayer, RenamesTheClickedNodeFromTheContextMenu)
{
    bench().setPanelVisible("inspector", false);
    settle(layer, context);

    rightClickCanvas(layer, context, nodeCentre(layer, "light"));
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_Enter }); // Rename, below Delete
    settle(layer, context);

    EXPECT_TRUE(bench().panelVisible("inspector"));
    EXPECT_FALSE(bench().renaming());
    ASSERT_TRUE(ImGui::GetIO().WantTextInput);
    typeText(layer, context, "Front");
    pressKeys(layer, context, { ImGuiKey_Enter });
    EXPECT_EQ(flow().findNode("light")->label, "Front");
}

TEST_F(ExampleLayer, GivesATypedNameToItsNodeWhenAnotherOneIsClicked)
{
    bench().session().focus("light");
    settle(layer, context);
    const std::string sound = flow().findNode("sound")->label;
    pressKey(layer, context, ImGuiKey_F2, false);
    settle(layer, context);
    typeText(layer, context, "Front");

    const gfc::ui::Vec2 other = nodeCentre(layer, "sound");
    leftButtonAt(layer, context, other, true);
    leftButtonAt(layer, context, other, false);
    settle(layer, context);

    EXPECT_EQ(layer.session().document().state().selection, (gfc::editor::Selection{ "sound" }));
    EXPECT_EQ(flow().findNode("light")->label, "Front");
    EXPECT_EQ(flow().findNode("sound")->label, sound);
    bench().session().undo();
    EXPECT_FALSE(layer.session().document().canUndo());
}

/// @brief Puts the cursor into the first parameter field of the selected node or link and types a value.
/// @param[in,out] layer    the editor layer.
/// @param[in,out] context  the application services.
/// @param[in]     value    the value (UTF-8).
void typeFirstParameter(EditorLayer & layer, AppContext & context, const char * value)
{
    focusPanel(layer, context, gfc::gui::InspectorPanel::info());
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_DownArrow, ImGuiKey_Enter }); // past the name or the type
    typeText(layer, context, value);
}

/// @brief Types a power for the node "light", clicks another node and checks that only "light" changed.
/// @param[in,out] layer    the editor layer with the example.
/// @param[in,out] context  the application services.
/// @param[in]     other    the id of the clicked node.
void expectTypedPowerStaysWithLight(EditorLayer & layer, AppContext & context, const std::string & other)
{
    const gfc::editor::Document & document = layer.session().document();
    const gfc::model::ParameterValues untouched = document.flow().findNode(other)->parameters;
    layer.workbench().session().focus("light");
    settle(layer, context);
    typeFirstParameter(layer, context, "7 kW");

    const gfc::ui::Vec2 target = nodeCentre(layer, other);
    leftButtonAt(layer, context, target, true);
    leftButtonAt(layer, context, target, false);
    settle(layer, context);

    EXPECT_EQ(document.state().selection, (gfc::editor::Selection{ other }));
    EXPECT_EQ(document.flow().findNode("light")->parameters.at("P_phase").text, "7 kW");
    EXPECT_EQ(document.flow().findNode(other)->parameters, untouched);
    layer.workbench().session().undo();
    EXPECT_FALSE(document.canUndo()); // it was one step
}

TEST_F(ExampleLayer, GivesATypedParameterToItsNodeWhenAnotherOneIsClicked)
{
    expectTypedPowerStaysWithLight(layer, context, "sound"); // has a parameter of the same name
}

TEST_F(ExampleLayer, GivesATypedParameterToItsNodeWhenOneWithoutItIsClicked)
{
    expectTypedPowerStaysWithLight(layer, context, "food");
}

TEST_F(ExampleLayer, EditsAnItemOnlyInItsOwnFlow)
{
    const gfc::editor::Document & document = layer.session().document();
    const auto light = gfc::gui::fieldOwner(document, "light");
    EXPECT_TRUE(gfc::gui::canEdit(document, light));
    EXPECT_FALSE(gfc::gui::canEdit(document, gfc::gui::fieldOwner(document, "nobody")));
    EXPECT_FALSE(gfc::gui::canEdit(document, std::nullopt));

    bench().session().open(std::array{ example() }); // the original: the same position and node ids, another file
    ASSERT_TRUE(flow().findNode("light").has_value());
    EXPECT_FALSE(gfc::gui::canEdit(document, light));
}

TEST_F(ExampleLayer, KeepsATypedParameterWhenAnotherNodeIsDragged)
{
    bench().session().focus("light");
    settle(layer, context);
    typeFirstParameter(layer, context, "7 kW");
    const gfc::editor::Scene before = layer.session().document().scene();
    const float start = before.rect(*before.find("sound")).min.x;

    const gfc::ui::Vec2 grabbed = nodeCentre(layer, "sound");
    const gfc::ui::Vec2 dropped = grabbed + gfc::ui::Vec2{ .x = 60.0F, .y = 0.0F };
    leftButtonAt(layer, context, grabbed, true);
    leftButtonAt(layer, context, dropped, true);
    leftButtonAt(layer, context, dropped, false);
    settle(layer, context);

    const gfc::editor::Scene after = layer.session().document().scene();
    EXPECT_GT(after.rect(*after.find("sound")).min.x, start);
    EXPECT_EQ(flow().findNode("light")->parameters.at("P_phase").text, "7 kW");
    EXPECT_EQ(flow().findNode("sound")->parameters.at("P_phase").text, "3 kW");
}

TEST_F(ExampleLayer, DropsARenameWhoseNodeIsNoLongerSelected)
{
    bench().session().focus("light");
    bench().startRenaming();
    bench().session().clearSelection();
    settle(layer, context);

    EXPECT_FALSE(bench().renaming());
    EXPECT_FALSE(ImGui::GetIO().WantTextInput);
}

TEST_F(ExampleLayer, ShowsAVeryLongNameInTheInspector)
{
    constexpr std::size_t VERY_LONG = 5000;
    bench().session().focus("light");
    ASSERT_TRUE(bench().session().renameNode({ .node = "light", .label = std::string(VERY_LONG, 'x') }));
    settle(layer, context);

    const ImGuiWindow * inspector = ImGui::FindWindowByName(gfc::gui::windowName(gfc::gui::InspectorPanel::info()).c_str());
    ASSERT_NE(inspector, nullptr);
    EXPECT_LE(inspector->ContentSize.x, inspector->Size.x); // the name scrolls in its field and widens nothing
}

TEST_F(ExampleLayer, RunsNoShortcutWhileAMenuIsOpen)
{
    const std::size_t flows = layer.session().document().workspace().flows.size();
    click(layer, context, { 20.0F, CAPTION_HEIGHT * 0.5F }); // File
    pressKey(layer, context, ImGuiKey_N, true);              // New flow

    EXPECT_EQ(layer.session().document().workspace().flows.size(), flows);
    pressKeys(layer, context, { ImGuiKey_Escape });
}

TEST_F(ExampleLayer, PlacesNodesFromTheLibrary)
{
    const std::size_t nodes = flow().nodes.size();

    focusPanel(layer, context, gfc::gui::LibraryPanel::info());
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_DownArrow, ImGuiKey_DownArrow, ImGuiKey_Enter }); // first type
    EXPECT_EQ(flow().nodes.size(), nodes + 1);

    pressKeys(layer, context, { ImGuiKey_UpArrow, ImGuiKey_UpArrow, ImGuiKey_UpArrow, ImGuiKey_Enter }); // the filter
    ImGui::GetIO().AddInputCharactersUTF8("no such type");
    settle(layer, context);
    EXPECT_TRUE(panelDrawn(gfc::gui::LibraryPanel::info()));
}

TEST_F(ExampleLayer, SavesUnderAnotherNameAndCancelsDialogs)
{
    openPathDialog(layer, context, false);
    pressKeys(layer, context, { ImGuiKey_Escape }); // cancel
    EXPECT_FALSE(dialogOpen());
    openPathDialog(layer, context, false);
    pressKey(layer, context, ImGuiKey_A, true); // empty the path field
    pressKeys(layer, context, { ImGuiKey_Delete, ImGuiKey_Enter });
    EXPECT_FALSE(dialogOpen()); // an empty path opens nothing
    EXPECT_EQ(layer.session().document().sources().front(), folder.path());
    openPathDialog(layer, context, false);
    pressKeys(layer, context, { ImGuiKey_Enter }); // the dialog starts in the opened folder: opens it again
    EXPECT_EQ(layer.session().document().sources().front(), std::filesystem::weakly_canonical(folder.path()));
    EXPECT_TRUE(layer.session().document().hasFlow());

    pressKey(layer, context, ImGuiKey_S, true); // nothing changed: Save is disabled
    EXPECT_FALSE(dialogOpen());
    openPathDialog(layer, context, true); // starts from the flow's file
    pressKeys(layer, context, { ImGuiKey_End });
    ImGui::GetIO().AddInputCharactersUTF8(".copy.json");
    HeadlessImGui::frame(layer, context);
    pressKeys(layer, context, { ImGuiKey_Enter });

    EXPECT_EQ(layer.session().document().path(), folder.path() / "festival.json.copy.json");
    EXPECT_TRUE(std::filesystem::exists(folder.path() / "festival.json.copy.json"));
}

/// @brief Tells whether a dialog was drawn in the last frame.
/// @param[in] id  the title and ImGui id of the dialog.
/// @return true if its window is active.
[[nodiscard]] bool dialogDrawn(const char * id)
{
    const ImGuiWindow * window = ImGui::FindWindowByName(id);
    return window != nullptr && window->Active;
}

/// A file dialog of the system whose user answers when the test says so.
class SimulatedDialog
{
public:
    /// What the user chooses; the type of the answers of a ShowFileDialog.
    using Paths = std::vector<std::filesystem::path>;

    /// @brief The dialog as the editor gets it. It may be shown once.
    /// @return shows the dialog.
    [[nodiscard]] gfc::gui::ShowFileDialog show() const
    {
        return [state = _state](const gfc::gui::FileRequest & request)
        {
            state->request.set_value(request);
            return state->answer.get_future().get();
        };
    }

    /// @brief Waits until the dialog is shown.
    /// @return what it was asked for.
    [[nodiscard]] gfc::gui::FileRequest request() const
    {
        return _state->request.get_future().get();
    }

    /// @brief Closes the dialog.
    /// @param[in] paths  what the user chose; none: cancelled.
    void answer(Paths paths) const
    {
        _state->answer.set_value(std::move(paths));
    }

    /// @brief Lets the dialog fail.
    /// @param[in] reason  the reason.
    void fail(const std::string & reason) const
    {
        _state->answer.set_exception(std::make_exception_ptr(std::runtime_error{ reason }));
    }

private:
    /// What the test and the dialog's thread share.
    struct State
    {
        std::promise<gfc::gui::FileRequest> request; ///< Set when the dialog is shown.
        std::promise<Paths> answer;                  ///< Set when the user answers.
    };

    std::shared_ptr<State> _state = std::make_shared<State>(); ///< Shared with the dialog's thread.
};

/// @brief Draws frames until the editor has got the answer of the dialog of the system.
/// @param[in,out] layer    the editor layer.
/// @param[in,out] context  the application services.
void awaitAnswer(EditorLayer & layer, AppContext & context)
{
    constexpr int MAX_FRAMES = 5000; // far more than needed: the answer comes from another thread
    for (int frame = 0; frame < MAX_FRAMES && dialogDrawn(gfc::gui::SYSTEM_DIALOG_ID); ++frame)
    {
        HeadlessImGui::frame(layer, context);
        std::this_thread::sleep_for(std::chrono::milliseconds{ 1 });
    }
    settle(layer, context);
    ASSERT_FALSE(dialogDrawn(gfc::gui::SYSTEM_DIALOG_ID));
}

TEST_F(ExampleLayer, OpensWhatIsChosenInTheDialogOfTheSystem)
{
    const SimulatedDialog dialog;
    layer.useSystemDialog(dialog.show());

    openPathDialog(layer, context, false);
    const gfc::gui::FileRequest request = dialog.request();
    EXPECT_EQ(request.dialog, gfc::gui::FileDialog::OPEN);
    EXPECT_EQ(request.folder, folder.path());
    EXPECT_EQ(request.file_name, "");
    EXPECT_EQ(request.extensions, std::vector<std::string>{ ".json" });
    EXPECT_TRUE(dialogDrawn(gfc::gui::SYSTEM_DIALOG_ID));
    EXPECT_FALSE(dialogDrawn("Path"));

    const SimulatedDialog::Paths chosen{ folder.path() / "power.events.json", folder.path() / "festival.json" };
    dialog.answer(chosen);
    awaitAnswer(layer, context);

    EXPECT_TRUE(std::ranges::equal(layer.session().document().sources(), chosen));
    EXPECT_TRUE(layer.session().document().hasFlow());
    EXPECT_EQ(bench().recent().front(), chosen.front());
}

TEST_F(ExampleLayer, OpensAFolderChosenInTheDialogOfTheSystem)
{
    const SimulatedDialog dialog;
    layer.useSystemDialog(dialog.show());

    ASSERT_TRUE(bench().run(gfc::gui::app_command_id::OPEN_FOLDER));
    settle(layer, context);
    EXPECT_EQ(dialog.request().dialog, gfc::gui::FileDialog::OPEN_FOLDER);
    std::filesystem::create_directory(folder.path() / "empty");
    dialog.answer({ folder.path() / "empty" });
    awaitAnswer(layer, context);

    EXPECT_EQ(layer.session().document().sources().front(), folder.path() / "empty");
}

TEST_F(ExampleLayer, SavesUnderTheNameChosenInTheDialogOfTheSystem)
{
    const std::filesystem::path existing = folder.path() / "existing.json";
    std::ofstream{ existing } << "old";
    const SimulatedDialog dialog;
    layer.useSystemDialog(dialog.show());

    openPathDialog(layer, context, true);
    const gfc::gui::FileRequest request = dialog.request();
    EXPECT_EQ(request.dialog, gfc::gui::FileDialog::SAVE_AS);
    EXPECT_EQ(request.folder, folder.path());
    EXPECT_EQ(request.file_name, "festival.json");
    dialog.answer({ existing });
    awaitAnswer(layer, context);

    EXPECT_FALSE(dialogOpen()); // the dialog of the system has asked whether to replace the file
    EXPECT_EQ(layer.session().document().path(), existing);
    EXPECT_GT(std::filesystem::file_size(existing), 3U);
}

TEST_F(ExampleLayer, SuggestsANameForANewFlow)
{
    ASSERT_TRUE(bench().run(gfc::gui::app_command_id::NEW_FLOW));

    const gfc::gui::FileRequest request = gfc::gui::fileRequest(gfc::gui::FileDialog::SAVE_AS, layer.session().document(), { ".json" });

    EXPECT_EQ(request.file_name, gfc::gui::FileChooser::DEFAULT_FILE_NAME);
    EXPECT_EQ(request.folder, folder.path());
}

TEST_F(ExampleLayer, StoresChangesWhenTheGraphicsDeviceIsLostAndTellsWhenItIsBack)
{
    const std::filesystem::path recovery = folder.path() / "recovery";
    gfc::gui::SettingsStore store;
    store.recovery = recovery;
    const std::vector<std::filesystem::path> paths{ folder.path() };
    EditorLayer editing{ formats(), paths, CAPTION_HEIGHT, store };
    editing.onAttach(context);
    ASSERT_TRUE(editing.workbench().session().placeNode("consumer.three_phase", {}));
    const gfc::model::Flow edited = editing.session().document().flow();

    EXPECT_FALSE(editing.onEvent(gfc::ui::GraphicsLost{}, context));
    EXPECT_TRUE(std::filesystem::exists(recovery / "recovery-1.json")); // at once, not after the usual delay

    EXPECT_FALSE(editing.onEvent(gfc::ui::GraphicsRestored{}, context));
    const gfc::editor::Notice expected{
        .severity = gfc::core::Severity::INFO,
        .text = "The graphics driver was restarted. Your work is unchanged.",
    };
    EXPECT_EQ(editing.session().notice(), expected);
    EXPECT_EQ(editing.session().document().flow(), edited);
    EXPECT_TRUE(editing.session().document().hasUnsavedChanges());
}

TEST_F(ExampleLayer, IsLockedButStoresChangesWhileTheDialogOfTheSystemIsOpen)
{
    ASSERT_TRUE(bench().session().placeNode("consumer.three_phase", {}));
    const SimulatedDialog dialog;
    layer.useSystemDialog(dialog.show());
    openPathDialog(layer, context, true);
    EXPECT_EQ(dialog.request().dialog, gfc::gui::FileDialog::SAVE_AS);

    // Neither a shortcut, dropped files nor closing the window gets through.
    pressKey(layer, context, ImGuiKey_Z, true);
    EXPECT_TRUE(layer.onEvent(gfc::ui::FilesDropped{ .paths = { folder.path() / "missing.json" } }, context));
    EXPECT_TRUE(layer.onEvent(gfc::ui::WindowCloseRequested{}, context));
    EXPECT_FALSE(layer.onEvent(gfc::ui::WindowFocusChanged{}, context)); // of no interest to the editor
    settle(layer, context);
    EXPECT_TRUE(flow().findNode("three_phase_1").has_value());
    EXPECT_EQ(layer.session().pending(), std::nullopt);
    EXPECT_EQ(layer.session().document().sources().front(), folder.path());
    EXPECT_TRUE(dialogDrawn(gfc::gui::SYSTEM_DIALOG_ID)); // it is still drawn

    // The main loop comes back by itself, so unsaved changes are stored meanwhile.
    const auto now = gfc::ui::FrameClock::now();
    context.frames().frameDrawn(now);
    for (int frame = 0; frame < gfc::ui::FrameScheduler::SETTLE_FRAMES; ++frame)
    {
        context.frames().frameDrawn(now);
    }
    ASSERT_TRUE(context.frames().wait(now).has_value());
    EXPECT_LT(*context.frames().wait(now), std::chrono::seconds{ 1 });

    dialog.answer({}); // cancelled: nothing changes
    awaitAnswer(layer, context);
    EXPECT_TRUE(flow().findNode("three_phase_1").has_value());
    EXPECT_EQ(layer.session().document().path(), folder.path() / "festival.json");
    EXPECT_TRUE(layer.session().document().hasUnsavedChanges());
}

TEST_F(ExampleLayer, ShowsItsOwnDialogIfTheOneOfTheSystemFails)
{
    const SimulatedDialog dialog;
    layer.useSystemDialog(dialog.show());
    openPathDialog(layer, context, true);
    dialog.fail("no desktop");
    awaitAnswer(layer, context);
    ASSERT_TRUE(dialogDrawn("Path"));

    pressKeys(layer, context, { ImGuiKey_End });
    ImGui::GetIO().AddInputCharactersUTF8(".copy.json");
    HeadlessImGui::frame(layer, context);
    pressKeys(layer, context, { ImGuiKey_Enter });

    EXPECT_EQ(layer.session().document().path(), folder.path() / "festival.json.copy.json");
}

TEST(EditorLayer, SavesNothingWithoutAFlow)
{
    const HeadlessImGui imgui;
    const TemporaryFolder folder;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT };
    const SimulatedDialog dialog;
    layer.useSystemDialog(dialog.show());

    layer.workbench().showDialog(gfc::gui::FileDialog::SAVE_AS);
    settle(layer, context);
    dialog.answer({ folder.path() / "nothing.json" });
    awaitAnswer(layer, context);

    EXPECT_FALSE(std::filesystem::exists(folder.path() / "nothing.json"));
}

TEST(RunningDialog, GivesItsAnswerOnceAndDropsItWhenNobodyWaits)
{
    const SimulatedDialog dialog;
    gfc::gui::RunningDialog running{ dialog.show(), {} };
    EXPECT_EQ(running.take(), std::nullopt);
    dialog.answer({ "chosen.json" });
    std::optional<gfc::gui::FileAnswer> answer;
    while (!answer.has_value())
    {
        answer = running.take();
        std::this_thread::yield();
    }
    ASSERT_TRUE(answer->has_value());
    EXPECT_EQ(**answer, SimulatedDialog::Paths{ "chosen.json" });
    EXPECT_EQ(running.take(), std::nullopt);

    const SimulatedDialog abandoned;
    {
        const gfc::gui::RunningDialog dropped{ abandoned.show(), {} };
        EXPECT_EQ(abandoned.request().file_name, "");
    }
    abandoned.answer({}); // must not touch the destroyed object
}

/// @brief A point inside a button of the "Replace file" dialog, whose last row is "Replace" and "Cancel".
/// @param[in] cancel  whether Cancel is meant.
/// @return the screen point.
[[nodiscard]] ImVec2 replaceDialogButton(bool cancel)
{
    const ImGuiWindow * dialog = ImGui::FindWindowByName(gfc::gui::REPLACE_DIALOG_ID);
    const ImGuiStyle & style = ImGui::GetStyle();
    const float replace_width = ImGui::CalcTextSize("Replace").x + (2.0F * style.FramePadding.x) + style.ItemSpacing.x;
    const float bottom = dialog->Pos.y + dialog->Size.y - dialog->WindowPadding.y - (ImGui::GetFrameHeight() * 0.5F);
    return { dialog->DC.CursorStartPos.x + (cancel ? replace_width : 0.0F) + 5.0F, bottom };
}

TEST_F(ExampleLayer, AsksBeforeReplacingAFile)
{
    const std::filesystem::path existing = folder.path() / "existing.json";
    std::ofstream{ existing } << "precious";
    const auto size = std::filesystem::file_size(existing);
    const auto save_as_existing = [&]
    {
        pressKey(layer, context, ImGuiKey_A, true);
        ImGui::GetIO().AddInputCharactersUTF8(existing.string().c_str());
        HeadlessImGui::frame(layer, context);
        pressKeys(layer, context, { ImGuiKey_Enter });
        settle(layer, context);
    };

    openPathDialog(layer, context, true);
    save_as_existing();
    EXPECT_TRUE(dialogDrawn(gfc::gui::REPLACE_DIALOG_ID));

    pressKeys(layer, context, { ImGuiKey_Escape }); // keep the file: back to the file dialog
    settle(layer, context);
    EXPECT_FALSE(dialogDrawn(gfc::gui::REPLACE_DIALOG_ID));
    EXPECT_TRUE(dialogDrawn("Path"));
    EXPECT_EQ(std::filesystem::file_size(existing), size);

    save_as_existing();
    ASSERT_TRUE(dialogDrawn(gfc::gui::REPLACE_DIALOG_ID));
    click(layer, context, replaceDialogButton(true)); // Cancel does the same as Esc
    settle(layer, context);
    EXPECT_TRUE(dialogDrawn("Path"));
    EXPECT_EQ(std::filesystem::file_size(existing), size);

    save_as_existing();
    ASSERT_TRUE(dialogDrawn(gfc::gui::REPLACE_DIALOG_ID));
    click(layer, context, replaceDialogButton(false));
    settle(layer, context);

    EXPECT_FALSE(dialogOpen());
    EXPECT_EQ(layer.session().document().path(), existing);
    EXPECT_GT(std::filesystem::file_size(existing), size);
}

TEST_F(ExampleLayer, AsksAboutUnsavedChangesBeforeReplacing)
{
    ASSERT_TRUE(bench().session().placeNode("consumer.three_phase", {}));
    std::ofstream{ folder.path() / "existing.json" } << "{}";
    bench().session().requestSaveAs(folder.path() / "existing.json");
    settle(layer, context);
    ASSERT_TRUE(dialogDrawn(gfc::gui::REPLACE_DIALOG_ID));

    EXPECT_TRUE(layer.onEvent(gfc::ui::WindowCloseRequested{}, context));
    settle(layer, context);
    EXPECT_TRUE(dialogDrawn(gfc::gui::UNSAVED_DIALOG_ID));
    EXPECT_FALSE(dialogDrawn(gfc::gui::REPLACE_DIALOG_ID));

    pressKeys(layer, context, { ImGuiKey_Escape }); // do not quit: the first question comes back
    settle(layer, context);
    EXPECT_TRUE(dialogDrawn(gfc::gui::REPLACE_DIALOG_ID));
}

/// @brief The window of the open file dialog.
/// @return the dialog window, or nullptr if it is not open.
[[nodiscard]] const ImGuiWindow * fileDialog()
{
    return ImGui::FindWindowByName("Path");
}

/// @brief The screen position of the middle of an entry of the file dialog's listing.
/// @param[in] index  the entry index.
/// @return the position, or the origin if the listing is not shown.
[[nodiscard]] ImVec2 listingEntry(std::size_t index)
{
    const ImGuiWindow * dialog = fileDialog();
    for (const ImGuiWindow * window : GImGui->Windows)
    {
        if (window->ParentWindow == dialog && (window->Flags & ImGuiWindowFlags_ChildWindow) != 0)
        {
            // Selectables are one text line plus the item spacing apart.
            const float row = GImGui->FontSize + GImGui->Style.ItemSpacing.y;
            const ImVec2 start = window->DC.CursorStartPos;
            return { start.x + 20.0F, start.y + (row * static_cast<float>(index)) + (GImGui->FontSize * 0.5F) };
        }
    }
    ADD_FAILURE() << "the file dialog shows no listing";
    return {};
}

/// @brief The screen position of the Up button or of the address bar of the file dialog.
/// @param[in] address  whether the address bar is meant.
/// @return a point inside the widget.
[[nodiscard]] ImVec2 dialogTopRow(bool address)
{
    const ImVec2 start = fileDialog()->DC.CursorStartPos;
    const float middle = start.y + (ImGui::GetFrameHeight() * 0.5F);
    return { start.x + (address ? 200.0F : 5.0F), middle };
}

/// @brief Clicks twice at a point, as fast as a double click.
/// @param[in,out] layer     the editor layer.
/// @param[in,out] context   the application services.
/// @param[in]     position  the screen point.
void doubleClick(EditorLayer & layer, AppContext & context, ImVec2 position)
{
    click(layer, context, position);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    HeadlessImGui::frame(layer, context);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    HeadlessImGui::frame(layer, context);
}

TEST_F(ExampleLayer, OpensAFileClickedInTheFileDialog)
{
    std::filesystem::create_directories(folder.path() / "more");
    openPathDialog(layer, context, false); // lists more/, festival.json, power.events.json
    ASSERT_NE(fileDialog(), nullptr);

    doubleClick(layer, context, listingEntry(0)); // enters more/, which is empty
    click(layer, context, dialogTopRow(false));   // Up
    click(layer, context, listingEntry(2));       // chooses power.events.json
    doubleClick(layer, context, listingEntry(1)); // opens festival.json, with its library next to it
    settle(layer, context);

    EXPECT_FALSE(dialogOpen());
    EXPECT_EQ(layer.session().document().sources().front(), std::filesystem::weakly_canonical(folder.path()) / "festival.json");
    EXPECT_TRUE(layer.session().document().hasFlow());
    EXPECT_TRUE(layer.session().document().workspace().diagnostics.empty());
}

TEST_F(ExampleLayer, OpensAFileTypedIntoTheAddressBar)
{
    openPathDialog(layer, context, false);
    ASSERT_NE(fileDialog(), nullptr);

    click(layer, context, dialogTopRow(true));
    pressKey(layer, context, ImGuiKey_A, true); // select the address
    ImGui::GetIO().AddInputCharactersUTF8((folder.path() / "missing").string().c_str());
    HeadlessImGui::frame(layer, context);
    pressKeys(layer, context, { ImGuiKey_Enter }); // no such folder: the dialog says so and stays
    EXPECT_TRUE(dialogOpen());

    click(layer, context, dialogTopRow(true)); // Enter left the field
    pressKey(layer, context, ImGuiKey_A, true);
    ImGui::GetIO().AddInputCharactersUTF8((folder.path() / "festival.json").string().c_str());
    HeadlessImGui::frame(layer, context);
    pressKeys(layer, context, { ImGuiKey_Enter });
    settle(layer, context);

    EXPECT_FALSE(dialogOpen());
    EXPECT_EQ(layer.session().document().sources().front(), folder.path() / "festival.json");
}

TEST_F(ExampleLayer, SavesOrDiscardsBeforeQuitting)
{
    ASSERT_TRUE(bench().session().placeNode("consumer.three_phase", {}));
    EXPECT_TRUE(layer.onEvent(gfc::ui::WindowCloseRequested{}, context));
    settle(layer, context);
    pressKeys(layer, context, { ImGuiKey_RightArrow, ImGuiKey_LeftArrow, ImGuiKey_Enter }); // Save
    EXPECT_TRUE(context.closeRequested());
    EXPECT_FALSE(layer.session().document().hasUnsavedChanges());
}

TEST_F(ExampleLayer, KeepsWorkingWhenQuittingIsCancelled)
{
    ASSERT_TRUE(bench().session().placeNode("consumer.three_phase", {}));
    EXPECT_TRUE(layer.onEvent(gfc::ui::WindowCloseRequested{}, context));
    settle(layer, context);
    pressKeys(layer, context, { ImGuiKey_RightArrow, ImGuiKey_RightArrow, ImGuiKey_Enter }); // Cancel

    EXPECT_FALSE(context.closeRequested());
    EXPECT_FALSE(dialogOpen());
    EXPECT_TRUE(layer.session().document().hasUnsavedChanges());
}

TEST_F(ExampleLayer, HidesAPanelClosedWithItsTabButton)
{
    const ImGuiWindow * problems = ImGui::FindWindowByName(gfc::gui::windowName(gfc::gui::ProblemsPanel::info()).c_str());
    ASSERT_NE(problems, nullptr);
    ASSERT_NE(problems->DockNode, nullptr);
    ImGuiTabBar * tabs = problems->DockNode->TabBar;
    ASSERT_NE(tabs, nullptr);
    const ImGuiTabItem * tab = ImGui::TabBarFindTabByID(tabs, problems->TabId);
    ASSERT_NE(tab, nullptr);
    // The close button sits at the right end of the tab of the shown window.
    const float button_x = tabs->BarRect.Min.x + tab->Offset + tab->Width - GImGui->Style.FramePadding.x - (GImGui->FontSize * 0.5F);

    click(layer, context, { button_x, tabs->BarRect.GetCenter().y });
    settle(layer, context);

    EXPECT_FALSE(bench().panelVisible(gfc::gui::ProblemsPanel::info().id));
    EXPECT_FALSE(panelDrawn(gfc::gui::ProblemsPanel::info()));
}

TEST_F(ExampleLayer, DiscardsBeforeOpening)
{
    ASSERT_TRUE(bench().session().placeNode("consumer.three_phase", {}));
    const std::array paths{ folder.path() };
    bench().open(paths);
    settle(layer, context);
    pressKeys(layer, context, { ImGuiKey_RightArrow, ImGuiKey_Enter }); // Discard

    EXPECT_FALSE(layer.session().document().hasUnsavedChanges());
    EXPECT_FALSE(flow().findNode("three_phase_1").has_value());
}

TEST_F(ExampleLayer, DragsANodeTypeFromTheLibraryOntoTheCanvas)
{
    const std::size_t nodes = flow().nodes.size();
    focusPanel(layer, context, gfc::gui::LibraryPanel::info());
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_DownArrow, ImGuiKey_DownArrow }); // the first type
    const ImRect item = ImGui::WindowRectRelToAbs(GImGui->NavWindow, GImGui->NavWindow->NavRectRel[0]);
    const ImGuiWindow * canvas = ImGui::FindWindowByName(gfc::gui::windowName(gfc::gui::CanvasPanel::info()).c_str());
    ASSERT_NE(canvas, nullptr);
    const ImVec2 target = canvas->Rect().GetCenter();

    ImGui::GetIO().AddMousePosEvent(item.GetCenter().x, item.GetCenter().y);
    HeadlessImGui::frame(layer, context);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    HeadlessImGui::frame(layer, context);
    for (const float share : { 0.25F, 0.5F, 1.0F }) // a drag moves in steps
    {
        ImGui::GetIO().AddMousePosEvent(item.GetCenter().x + ((target.x - item.GetCenter().x) * share),
                                        item.GetCenter().y + ((target.y - item.GetCenter().y) * share));
        HeadlessImGui::frame(layer, context);
    }
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    settle(layer, context);

    ASSERT_EQ(flow().nodes.size(), nodes + 1);
    const gfc::ui::Vec2 placed = inView(layer, layer.session().document().state().positions.at(flow().nodes.back().id));
    EXPECT_NEAR(canvas->DC.CursorStartPos.x + placed.x, target.x, 1.0F);
    EXPECT_NEAR(canvas->DC.CursorStartPos.y + placed.y, target.y, 1.0F);
}

TEST_F(ExampleLayer, SwitchesFlowsInTheFlowsPanel)
{
    ASSERT_TRUE(bench().run(gfc::gui::app_command_id::NEW_FLOW));
    settle(layer, context);
    ASSERT_FALSE(layer.session().document().hasFile());

    focusPanel(layer, context, gfc::gui::FlowsPanel::info());
    pressKeys(layer, context, { ImGuiKey_UpArrow, ImGuiKey_Enter }); // the first flow

    EXPECT_EQ(layer.session().document().path(), folder.path() / "festival.json");
}

TEST_F(ExampleLayer, FocusesTheNodeOfAProblem)
{
    ASSERT_TRUE(bench().session().placeNode("consumer.three_phase", {}));
    gfc::gui::ParameterFields fields;
    fields.follow(bench().session(), "three_phase_1");
    fields.text("cos_phi", "") = "0"; // its current divides by cos_phi
    ASSERT_TRUE(fields.commit(bench().session(), "cos_phi"));
    bench().session().clearSelection();
    settle(layer, context);
    ASSERT_FALSE(layer.session().document().problems().empty());

    focusPanel(layer, context, gfc::gui::ProblemsPanel::info());
    pressKeys(layer, context, { ImGuiKey_UpArrow, ImGuiKey_Enter }); // the first problem

    EXPECT_EQ(layer.session().document().state().selection, (gfc::editor::Selection{ "three_phase_1" }));
}

/// @brief The area of the item with the keyboard focus.
/// @return the area in pixels.
[[nodiscard]] ImRect focusedItem()
{
    return ImGui::WindowRectRelToAbs(GImGui->NavWindow, GImGui->NavWindow->NavRectRel[ImGuiNavLayer_Main]);
}

/// @brief The bottom of the lowest text drawn in an area in the error colour.
/// @param[in] window  the window that draws the text.
/// @param[in] area    the area in pixels.
/// @return the vertical position in pixels; the top of the area if there is no such text.
[[nodiscard]] float errorTextBottom(const ImGuiWindow & window, const ImRect & area)
{
    const gfc::ui::Color error = gfc::ui::palette(ThemeKind::DARK).error;
    const ImU32 color = ImGui::ColorConvertFloat4ToU32(gfc::ui::imgui::toVec4(error));
    float bottom = area.Min.y;
    for (const ImDrawVert & vertex : window.DrawList->VtxBuffer)
    {
        if (vertex.col == color && area.Contains(vertex.pos))
        {
            bottom = std::max(bottom, vertex.pos.y);
        }
    }
    return bottom;
}

TEST_F(ExampleLayer, WrapsALongProblemAndTakesAClickOnItsLastLine)
{
    ASSERT_TRUE(bench().session().placeNode("consumer.three_phase", {}));
    gfc::gui::ParameterFields fields;
    fields.follow(bench().session(), "three_phase_1");
    fields.text("cos_phi", "") = "0"; // its current divides by cos_phi
    ASSERT_TRUE(fields.commit(bench().session(), "cos_phi"));
    bench().session().clearSelection();
    focusPanel(layer, context, gfc::gui::ProblemsPanel::info());
    pressKeys(layer, context, { ImGuiKey_UpArrow }); // the first problem

    const ImGuiWindow * panel = ImGui::FindWindowByName(gfc::gui::windowName(gfc::gui::ProblemsPanel::info()).c_str());
    ASSERT_NE(panel, nullptr);
    const ImRect row = focusedItem();
    const float line = ImGui::GetFontSize();
    ASSERT_GE(row.GetHeight(), 2.0F * line);
    EXPECT_LE(row.Max.x, panel->Rect().Max.x);
    EXPECT_GT(errorTextBottom(*panel, row), row.Max.y - line); // the text reaches the last line

    click(layer, context, { row.GetCenter().x, row.Max.y - (0.5F * line) });

    EXPECT_EQ(layer.session().document().state().selection, (gfc::editor::Selection{ "three_phase_1" }));
}

/// @brief The input pin of the cable to the food court in the example.
/// @return the pin.
[[nodiscard]] gfc::model::PinRef foodFeed()
{
    return { .node = "main", .pin = "outlets", .index = 1 };
}

TEST_F(ExampleLayer, SelectsAClickedLinkAndInspectsIt)
{
    const auto [into, middle] = freeLinkMiddle(layer);

    leftButtonAt(layer, context, inView(layer, middle), true);
    leftButtonAt(layer, context, inView(layer, middle), false);
    settle(layer, context);

    EXPECT_EQ(layer.session().document().state().selected_link, into);
    EXPECT_TRUE(layer.session().document().state().selection.empty());
    EXPECT_TRUE(panelDrawn(gfc::gui::InspectorPanel::info()));
}

TEST_F(ExampleLayer, OpensADoubleClickedCableLabelInTheInspector)
{
    bench().setPanelVisible("inspector", false);
    bench().run(gfc::editor::command_id::RESET_ZOOM); // labels are drawn from DETAIL_ZOOM on
    settle(layer, context);
    const gfc::editor::Scene scene = layer.session().document().scene();
    const auto label = scene.labelRect(*scene.findLink(foodFeed()));
    ASSERT_TRUE(label.has_value());
    // A corner of the label, off the curve through its middle.
    const gfc::ui::Vec2 corner = inView(layer, label->min + gfc::ui::Vec2{ .x = 3.0F, .y = 3.0F });

    leftButtonAt(layer, context, corner, true);
    leftButtonAt(layer, context, corner, false);
    settle(layer, context);
    EXPECT_EQ(layer.session().document().state().selected_link, foodFeed());

    leftButtonAt(layer, context, corner, true);
    leftButtonAt(layer, context, corner, false);
    settle(layer, context);
    EXPECT_TRUE(bench().panelVisible("inspector"));
    EXPECT_TRUE(panelDrawn(gfc::gui::InspectorPanel::info()));
}

TEST_F(ExampleLayer, EditsTheParametersOfACableInTheInspector)
{
    bench().session().focusLink(foodFeed());
    settle(layer, context);

    focusPanel(layer, context, gfc::gui::InspectorPanel::info());
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_DownArrow, ImGuiKey_Enter }); // past the type into the length
    ImGui::GetIO().AddInputCharactersUTF8("60 m");
    HeadlessImGui::frame(layer, context);
    pressKeys(layer, context, { ImGuiKey_Enter });

    EXPECT_EQ(flow().findLink(foodFeed())->parameters.at("length").text, "60 m");
}

TEST_F(ExampleLayer, GivesATypedLengthToItsCableWhenAnotherOneIsClicked)
{
    const auto [other, middle] = freeLinkMiddle(layer);
    ASSERT_NE(other, foodFeed());
    const gfc::model::ParameterValues untouched = flow().findLink(other)->parameters;
    bench().session().selectLink(foodFeed());
    settle(layer, context);
    typeFirstParameter(layer, context, "60 m");

    leftButtonAt(layer, context, inView(layer, middle), true);
    leftButtonAt(layer, context, inView(layer, middle), false);
    settle(layer, context);

    EXPECT_EQ(layer.session().document().state().selected_link, other);
    EXPECT_EQ(flow().findLink(foodFeed())->parameters.at("length").text, "60 m");
    EXPECT_EQ(flow().findLink(other)->parameters, untouched);
}

TEST_F(ExampleLayer, ChangesTheTypeOfALinkInTheInspector)
{
    bench().session().focusLink(foodFeed());
    settle(layer, context);

    focusPanel(layer, context, gfc::gui::InspectorPanel::info());
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_Enter }); // opens the choice of types
    pressKeys(layer, context, { ImGuiKey_UpArrow, ImGuiKey_Enter });   // the type before H07RN-F 5G4

    EXPECT_NE(flow().findLink(foodFeed())->type, "cable.h07rn_f.5g4");
    EXPECT_TRUE(layer.session().document().canUndo());
}

TEST_F(ExampleLayer, ChoosingTheCurrentTypeOfALinkChangesNothing)
{
    bench().session().focusLink(foodFeed());
    settle(layer, context);

    focusPanel(layer, context, gfc::gui::InspectorPanel::info());
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_Enter, ImGuiKey_Enter }); // opens the choice on the current type

    EXPECT_EQ(flow().findLink(foodFeed())->type, "cable.h07rn_f.5g4");
    EXPECT_FALSE(layer.session().document().canUndo());
}

TEST_F(ExampleLayer, MakesACableAPlainConnectionInTheInspector)
{
    bench().session().focusLink(foodFeed());
    settle(layer, context);

    focusPanel(layer, context, gfc::gui::InspectorPanel::info());
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_Enter });
    pressKeys(layer, context, { ImGuiKey_Home, ImGuiKey_Enter }); // "none" is the first choice
    settle(layer, context);

    EXPECT_FALSE(flow().findLink(foodFeed())->typed());
    EXPECT_TRUE(panelDrawn(gfc::gui::InspectorPanel::info()));
}

TEST_F(ExampleLayer, FocusesTheLinkOfAProblem)
{
    focusPanel(layer, context, gfc::gui::ProblemsPanel::info());
    pressKeys(layer, context, { ImGuiKey_DownArrow, ImGuiKey_DownArrow, ImGuiKey_Enter }); // the cable's voltage drop

    EXPECT_EQ(layer.session().document().state().selected_link, foodFeed());
}

TEST_F(ExampleLayer, ShowsWhyAShortcutIsTaken)
{
    bench().setPanelVisible("shortcuts", true);
    const gfc::ui::CommandId new_flow{ std::string{ gfc::gui::app_command_id::NEW_FLOW } };
    bench().startCapture(new_flow);
    settle(layer, context);

    pressKey(layer, context, ImGuiKey_O, true); // the shortcut of Open
    settle(layer, context);

    EXPECT_FALSE(bench().captureError().empty()); // shown in the panel until the next capture
    EXPECT_EQ(bench().capturing(), std::nullopt);
    EXPECT_EQ(bench().commands().shortcut(new_flow), gfc::editor::ctrl(gfc::ui::Key::N));
}

TEST(EditorLayer, ReportsSettingsThatCannotBeApplied)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    gfc::gui::Settings settings;
    settings.shortcuts.insert_or_assign(std::string{ gfc::gui::app_command_id::NEW_FLOW }, gfc::editor::ctrl(gfc::ui::Key::O));
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT, { .settings = settings, .file = std::nullopt, .recovery = std::nullopt } };

    layer.onAttach(context);
    settle(layer, context);

    EXPECT_EQ(layer.workbench().settingsWarnings().size(), 1U);
    layer.onDetach(); // writes nothing without a file
}

TEST(EditorLayer, ShowsTheRestoreButtonOfAMaximizedWindow)
{
    const HeadlessImGui imgui;
    AppContext context{ WindowState{ .custom_title_bar = true, .maximized = true }, ThemeKind::DARK };
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT };

    settle(layer, context);

    EXPECT_FALSE(context.closeRequested());
}

TEST(EditorLayer, RecordsANewShortcut)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), { example() }, CAPTION_HEIGHT };
    layer.onAttach(context);
    gfc::gui::Workbench & bench = layer.workbench();
    bench.setPanelVisible("shortcuts", true); // drawn behind the node library, as a tab
    settle(layer, context);
    const gfc::ui::CommandId select_all{ std::string{ gfc::editor::command_id::SELECT_ALL } };
    const gfc::ui::Shortcut f8{ .key = gfc::ui::Key::F8, .modifiers = {} };

    bench.startCapture(select_all);
    pressKey(layer, context, ImGuiKey_F8, false);
    EXPECT_EQ(bench.commands().shortcut(select_all), f8);
    EXPECT_EQ(bench.capturing(), std::nullopt);
    EXPECT_TRUE(bench.session().document().state().selection.empty()); // recording ran no command

    bench.startCapture(select_all);
    pressKey(layer, context, ImGuiKey_Escape, false);
    EXPECT_EQ(bench.capturing(), std::nullopt);

    bench.startCapture(select_all);
    pressKey(layer, context, ImGuiKey_Z, true); // taken by Undo
    EXPECT_EQ(bench.commands().shortcut(select_all), f8);
    EXPECT_EQ(bench.captureError(), "Ctrl+Z is already used by 'Undo'");

    pressKey(layer, context, ImGuiKey_F8, false);
    EXPECT_FALSE(bench.session().document().state().selection.empty()); // the new shortcut works
}

TEST(EditorLayer, SavesANewFlowUnderTheTypedPath)
{
    const HeadlessImGui imgui;
    const TemporaryFolder folder;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), { example() }, CAPTION_HEIGHT };
    layer.onAttach(context);
    settle(layer, context);
    const std::filesystem::path file = folder.path() / "new.json";

    pressKey(layer, context, ImGuiKey_N, true);
    ASSERT_FALSE(layer.session().document().hasFile());
    ASSERT_TRUE(layer.workbench().session().placeNode("consumer.three_phase", {}));
    pressKey(layer, context, ImGuiKey_S, true); // no file yet: Save asks for one
    HeadlessImGui::frame(layer, context);
    ImGui::GetIO().AddInputCharactersUTF8(file.string().c_str());
    HeadlessImGui::frame(layer, context);
    pressKey(layer, context, ImGuiKey_Enter, false);

    EXPECT_TRUE(std::filesystem::exists(file));
    EXPECT_EQ(layer.session().document().path(), file);
    EXPECT_FALSE(layer.session().document().dirty());
    EXPECT_EQ(requestedTitles(context).back(), "new.json - GenericFlowCreator");
}

TEST(EditorLayer, AppliesTheSettingsAndWritesThemWhenDetached)
{
    const HeadlessImGui imgui;
    const TemporaryFolder folder;
    AppContext context = customChromeContext();
    gfc::gui::Settings light;
    light.theme = ThemeKind::LIGHT;
    const std::filesystem::path file = folder.path() / "settings.json";
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT, { .settings = light, .file = file, .recovery = std::nullopt } };

    layer.onAttach(context);
    EXPECT_EQ(context.theme(), ThemeKind::LIGHT);
    EXPECT_TRUE(layer.workbench().run(gfc::gui::app_command_id::DARK_THEME));
    HeadlessImGui::frame(layer, context);
    EXPECT_EQ(context.theme(), ThemeKind::DARK);

    layer.onDetach();
    EXPECT_EQ(gfc::gui::loadSettings(file, formats()).settings.theme, ThemeKind::DARK);
}

TEST(EditorLayer, ReportsSettingsThatCannotBeWritten)
{
    const HeadlessImGui imgui;
    const TemporaryFolder folder;
    const std::filesystem::path file = folder.path() / "settings.ini"; // no format for .ini
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT, { .settings = {}, .file = file, .recovery = std::nullopt } };

    layer.onDetach();

    EXPECT_FALSE(std::filesystem::exists(file));
}

/// Editor layers on a copy of the example that keep their unsaved changes in one recovery folder.
class CrashRecovery : public ::testing::Test
{
protected:
    HeadlessImGui imgui;
    TemporaryFolder folder;
    AppContext context = customChromeContext();

    /// @brief Copies the example.
    void SetUp() override
    {
        std::filesystem::copy(example() / "libraries", documents());
        std::filesystem::copy(example() / "flows", documents());
    }

    /// @brief The copy of the example.
    /// @return its folder.
    [[nodiscard]] std::filesystem::path documents() const
    {
        return folder.path() / "documents";
    }

    /// @brief Starts an editor layer like the application does.
    /// @param[in] paths  the files and folders to open.
    /// @return the layer, attached and settled.
    [[nodiscard]] std::unique_ptr<EditorLayer> start(std::vector<std::filesystem::path> paths)
    {
        gfc::gui::SettingsStore store;
        store.recovery = folder.path() / "recovery";
        auto layer = std::make_unique<EditorLayer>(formats(), std::move(paths), CAPTION_HEIGHT, std::move(store));
        layer->onAttach(context);
        settle(*layer, context);
        return layer;
    }

    /// @brief Edits the flow and ends the layer without the user quitting, as an error of the GPU does.
    /// @return the edited flow.
    gfc::model::Flow editAndFail()
    {
        const auto layer = start({ documents() });
        EXPECT_FALSE(dialogDrawn(gfc::gui::RESTORE_DIALOG_ID));
        EXPECT_TRUE(layer->workbench().session().placeNode("consumer.three_phase", {}));
        HeadlessImGui::frame(*layer, context);
        gfc::model::Flow edited = layer->session().document().flow();
        layer->onDetach();
        return edited;
    }

    /// @brief A point inside a button of the "Restore unsaved changes" dialog, whose last row is "Restore" and "Discard".
    /// @param[in] discard  whether Discard is meant.
    /// @return the screen point.
    [[nodiscard]] static ImVec2 button(bool discard)
    {
        const ImGuiWindow * dialog = ImGui::FindWindowByName(gfc::gui::RESTORE_DIALOG_ID);
        const ImGuiStyle & style = ImGui::GetStyle();
        const float restore_width = ImGui::CalcTextSize("Restore").x + (2.0F * style.FramePadding.x) + style.ItemSpacing.x;
        const float bottom = dialog->Pos.y + dialog->Size.y - dialog->WindowPadding.y - (ImGui::GetFrameHeight() * 0.5F);
        const float left = dialog->Pos.x + dialog->WindowPadding.x + (discard ? restore_width : 0.0F);
        constexpr float INSIDE = 10.0F;
        return { left + INSIDE, bottom };
    }
};

TEST_F(CrashRecovery, RestoresTheChangesOnTopOfTheFiles)
{
    const gfc::model::Flow edited = editAndFail();

    const auto layer = start({});
    ASSERT_TRUE(dialogDrawn(gfc::gui::RESTORE_DIALOG_ID));
    pressKeys(*layer, context, { ImGuiKey_Escape }); // no answer
    settle(*layer, context);
    ASSERT_TRUE(dialogDrawn(gfc::gui::RESTORE_DIALOG_ID));
    click(*layer, context, button(false));
    settle(*layer, context);

    EXPECT_FALSE(dialogDrawn(gfc::gui::RESTORE_DIALOG_ID));
    const gfc::editor::Document & document = layer->session().document();
    ASSERT_TRUE(document.hasFlow());
    EXPECT_EQ(document.flow(), edited);
    EXPECT_TRUE(document.dirty()); // the file itself is unchanged
    layer->workbench().session().undo();
    EXPECT_FALSE(document.dirty());
}

TEST_F(CrashRecovery, OffersANewFlowWithoutAFile)
{
    {
        const auto layer = start({ documents() });
        layer->workbench().session().newFlow();
        ASSERT_TRUE(layer->workbench().session().placeNode("consumer.three_phase", {}));
        layer->onDetach();
    }

    const auto layer = start({});
    ASSERT_TRUE(dialogDrawn(gfc::gui::RESTORE_DIALOG_ID));
    click(*layer, context, button(false));
    settle(*layer, context);

    ASSERT_TRUE(layer->session().document().hasFlow());
    EXPECT_FALSE(layer->session().document().hasFile());
    EXPECT_EQ(layer->session().document().flow().nodes.size(), 1U);
}

TEST_F(CrashRecovery, DiscardsTheChangesOnlyWhenTheUserSaysSo)
{
    std::ignore = editAndFail();

    auto layer = start({ documents() });
    ASSERT_TRUE(dialogDrawn(gfc::gui::RESTORE_DIALOG_ID));
    EXPECT_FALSE(layer->onEvent(gfc::ui::WindowCloseRequested{}, context)); // closed without an answer
    layer->onDetach();
    layer.reset(); // ends the instance, which releases its recovery file

    layer = start({ documents() });
    ASSERT_TRUE(dialogDrawn(gfc::gui::RESTORE_DIALOG_ID)); // so it is asked again
    click(*layer, context, button(true));
    settle(*layer, context);
    EXPECT_FALSE(dialogDrawn(gfc::gui::RESTORE_DIALOG_ID));
    EXPECT_FALSE(layer->session().document().dirty());
    layer->onDetach();
    layer.reset(); // ends the instance, which releases its recovery file

    layer = start({ documents() });
    EXPECT_FALSE(dialogDrawn(gfc::gui::RESTORE_DIALOG_ID));
}

TEST_F(CrashRecovery, OffersNothingAfterTheUserQuit)
{
    auto layer = start({ documents() });
    ASSERT_TRUE(layer->workbench().session().placeNode("consumer.three_phase", {}));
    EXPECT_TRUE(layer->onEvent(gfc::ui::WindowCloseRequested{}, context));
    layer->workbench().answer(gfc::editor::Answer::DISCARD);
    HeadlessImGui::frame(*layer, context);
    ASSERT_TRUE(context.closeRequested());
    layer->onDetach();
    layer.reset(); // ends the instance, which releases its recovery file

    layer = start({});
    EXPECT_FALSE(dialogDrawn(gfc::gui::RESTORE_DIALOG_ID));
}

TEST_F(CrashRecovery, WorksWithoutAFolderForTheChanges)
{
    std::ofstream{ folder.path() / "recovery" } << "a file where the folder should be";

    const auto layer = start({ documents() });
    EXPECT_TRUE(layer->workbench().session().placeNode("consumer.three_phase", {}));
    settle(*layer, context);

    EXPECT_TRUE(layer->session().document().dirty());
    layer->onDetach();
}

TEST(Keys, MapEveryKeyToItsOwnImGuiKey)
{
    std::set<ImGuiKey> keys{ gfc::gui::IMGUI_KEYS.begin(), gfc::gui::IMGUI_KEYS.end() };
    EXPECT_EQ(keys.size(), gfc::ui::KEY_COUNT);

    const gfc::ui::Shortcut redo{ .key = gfc::ui::Key::Z, .modifiers = { .ctrl = true, .shift = true, .alt = true } };
    EXPECT_EQ(gfc::gui::chordOf(redo), ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiMod_Alt | ImGuiKey_Z);
    EXPECT_EQ(gfc::gui::imguiKey(gfc::ui::Key::PLUS), ImGuiKey_Equal);
}

/// @brief Presses F8 with a modifier key and reads the shortcut.
/// @param[in] mac       whether the keyboard is that of a Mac.
/// @param[in] modifier  the modifier key held on it.
/// @return what the application takes the keys for.
[[nodiscard]] std::optional<gfc::ui::Shortcut> shortcutOfF8(bool mac, ImGuiKey modifier)
{
    const HeadlessImGui imgui;
    ImGui::GetIO().ConfigMacOSXBehaviors = mac; // as Dear ImGui sets it on a Mac
    ImGui::NewFrame();
    EXPECT_EQ(gfc::gui::pressedShortcut(), std::nullopt);
    ImGui::Render();

    ImGui::GetIO().AddKeyEvent(modifier, true);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_F8, true);
    ImGui::NewFrame();
    const std::optional<gfc::ui::Shortcut> pressed = gfc::gui::pressedShortcut();
    ImGui::Render();
    return pressed;
}

// The same shortcuts work on every system: with Ctrl, and with Cmd on a Mac, where Ctrl is not used for them.
TEST(Keys, ReadThePressedShortcut)
{
    const gfc::ui::Shortcut with_ctrl{ .key = gfc::ui::Key::F8, .modifiers = { .ctrl = true, .shift = false, .alt = false } };
    const gfc::ui::Shortcut without{ .key = gfc::ui::Key::F8, .modifiers = {} };
    EXPECT_EQ(shortcutOfF8(false, ImGuiMod_Ctrl), with_ctrl);
    EXPECT_EQ(shortcutOfF8(true, ImGuiMod_Super), with_ctrl);
    EXPECT_EQ(shortcutOfF8(true, ImGuiMod_Ctrl), without);
}

TEST(WorkArea, IsSplitIntoDockspaceAndStatusBar)
{
    const Rect work = Rect::fromCorners({ .x = 0.0F, .y = 40.0F }, { .x = 1000.0F, .y = 800.0F });

    const gfc::gui::WorkAreaLayout layout = gfc::gui::splitWorkArea(work, 30.0F);

    EXPECT_EQ(layout.dock, Rect::fromCorners({ .x = 0.0F, .y = 40.0F }, { .x = 1000.0F, .y = 770.0F }));
    EXPECT_EQ(layout.status_bar, Rect::fromCorners({ .x = 0.0F, .y = 770.0F }, { .x = 1000.0F, .y = 800.0F }));
}

TEST(WorkArea, GivesATinyWorkAreaToTheStatusBar)
{
    const Rect work = Rect::fromCorners({ .x = 0.0F, .y = 0.0F }, { .x = 100.0F, .y = 20.0F });

    const gfc::gui::WorkAreaLayout layout = gfc::gui::splitWorkArea(work, 30.0F);

    EXPECT_EQ(layout.status_bar, work);
    EXPECT_FLOAT_EQ(layout.dock.height(), 0.0F);
}

} // namespace
