#include <gtest/gtest.h>
#include <imgui.h>

import std;
import gfc.core;
import gfc.data;
import gfc.editor;
import gfc.gui.app;
import gfc.io.json;
import gfc.ui;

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
    return std::filesystem::path{ GFC_EXAMPLES_DIR } / "power";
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

TEST(EditorLayer, QuitsOnCtrlQ)
{
    const HeadlessImGui imgui;
    AppContext context = customChromeContext();
    EditorLayer layer{ formats(), {}, CAPTION_HEIGHT };
    HeadlessImGui::frame(layer, context);

    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Q, true);
    HeadlessImGui::frame(layer, context);

    EXPECT_TRUE(context.closeRequested());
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

/// @brief Presses a key chord for one frame and releases it in the next.
/// @param[in,out] layer    the editor layer.
/// @param[in,out] context  the application services.
/// @param[in]     key      the key.
/// @param[in]     ctrl     whether Ctrl is held.
void pressKey(EditorLayer & layer, AppContext & context, ImGuiKey key, bool ctrl)
{
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, ctrl);
    ImGui::GetIO().AddKeyEvent(key, true);
    HeadlessImGui::frame(layer, context);
    ImGui::GetIO().AddKeyEvent(key, false);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
    HeadlessImGui::frame(layer, context);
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

    click(layer, context, { 20.0F, CAPTION_HEIGHT * 0.5F });  // the File menu
    click(layer, context, { 40.0F, CAPTION_HEIGHT + 15.0F }); // its first item, "Open..."
    HeadlessImGui::frame(layer, context);                     // the dialog appears and focuses its field
    ImGui::GetIO().AddInputCharactersUTF8(example().string().c_str());
    HeadlessImGui::frame(layer, context);
    pressKey(layer, context, ImGuiKey_Enter, false);

    EXPECT_TRUE(layer.session().document().hasFlow());
    EXPECT_FALSE(ImGui::GetIO().WantTextInput); // the dialog closed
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

TEST(PanelLayout, CoversTheWorkAreaWithoutOverlap)
{
    const Rect work = Rect::fromCorners({ .x = 0.0F, .y = 40.0F }, { .x = 1000.0F, .y = 800.0F });
    const gfc::gui::PanelSizes sizes{ .sidebar_width = 200.0F, .status_bar_height = 30.0F };

    const gfc::gui::PanelLayout layout = gfc::gui::panelLayout(work, sizes);

    EXPECT_EQ(layout.sidebar, Rect::fromCorners({ .x = 0.0F, .y = 40.0F }, { .x = 200.0F, .y = 770.0F }));
    EXPECT_EQ(layout.canvas, Rect::fromCorners({ .x = 200.0F, .y = 40.0F }, { .x = 1000.0F, .y = 770.0F }));
    EXPECT_EQ(layout.status_bar, Rect::fromCorners({ .x = 0.0F, .y = 770.0F }, { .x = 1000.0F, .y = 800.0F }));
}

TEST(PanelLayout, CutsPanelsDownToATinyWorkArea)
{
    const Rect work = Rect::fromCorners({ .x = 0.0F, .y = 0.0F }, { .x = 100.0F, .y = 20.0F });
    const gfc::gui::PanelSizes sizes{ .sidebar_width = 300.0F, .status_bar_height = 30.0F };

    const gfc::gui::PanelLayout layout = gfc::gui::panelLayout(work, sizes);

    EXPECT_EQ(layout.status_bar, work);
    EXPECT_FLOAT_EQ(layout.canvas.width(), 0.0F);
    EXPECT_FLOAT_EQ(layout.canvas.height(), 0.0F);
}

} // namespace
