#include <gtest/gtest.h>
#include <imgui.h>

import std;
import gfc.core;
import gfc.data;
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
