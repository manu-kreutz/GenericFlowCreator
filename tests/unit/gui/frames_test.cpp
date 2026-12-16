#include <gtest/gtest.h>
#include <imgui.h>

import std;
import gfc.ui.imgui;

namespace {

using gfc::ui::imgui::cursorBlinkChangeIn;
using gfc::ui::imgui::interactionHeld;

/// A Dear ImGui context without a window, for the helpers that read ImGui's input state.
class HeadlessContext
{
public:
    /// @brief Creates the context.
    HeadlessContext()
    {
        ImGui::CreateContext();
        ImGuiIO & io = ImGui::GetIO();
        io.DisplaySize = ImVec2{ 800.0F, 600.0F };
        io.DeltaTime = 1.0F / 60.0F;
        io.IniFilename = nullptr;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures; // font textures are requested, never uploaded
    }

    HeadlessContext(const HeadlessContext &) = delete ("the ImGui context is unique");
    HeadlessContext(HeadlessContext &&) = delete ("the ImGui context is unique");
    HeadlessContext & operator=(const HeadlessContext &) = delete ("the ImGui context is unique");
    HeadlessContext & operator=(HeadlessContext &&) = delete ("the ImGui context is unique");

    /// @brief Destroys the context.
    ~HeadlessContext()
    {
        ImGui::DestroyContext();
    }

    /// @brief Runs an empty frame, so queued input takes effect.
    static void frame()
    {
        ImGui::NewFrame();
        ImGui::Render();
    }
};

TEST(CursorBlink, ChangesAtTheEndOfTheVisibleAndTheHiddenPart)
{
    EXPECT_FLOAT_EQ(cursorBlinkChangeIn(-0.3F), 1.1F) << "after input: the pause, then the visible part";
    EXPECT_FLOAT_EQ(cursorBlinkChangeIn(0.5F), 0.3F);
    EXPECT_NEAR(cursorBlinkChangeIn(1.0F), 0.2F, 1e-5F) << "hidden until the period ends";
    EXPECT_NEAR(cursorBlinkChangeIn(1.3F), 0.7F, 1e-5F) << "visible again in the second period";
}

TEST(InteractionHeld, CountsHeldButtonsAndKeysButNotModifiers)
{
    const HeadlessContext context;
    HeadlessContext::frame();
    EXPECT_FALSE(interactionHeld());

    ImGui::GetIO().AddKeyEvent(ImGuiKey_LeftCtrl, true);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    HeadlessContext::frame();
    EXPECT_FALSE(interactionHeld()) << "a held modifier alone keeps nothing running";

    ImGui::GetIO().AddKeyEvent(ImGuiKey_RightArrow, true);
    HeadlessContext::frame();
    EXPECT_TRUE(interactionHeld()) << "arrow keys pan while held";

    ImGui::GetIO().AddKeyEvent(ImGuiKey_RightArrow, false);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    HeadlessContext::frame();
    EXPECT_TRUE(interactionHeld()) << "a held button drags";
}

} // namespace
