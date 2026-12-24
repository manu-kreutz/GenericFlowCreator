module;

#include "gfc/contracts.hpp"

// The option --quit-after-frames: the program opens files like a user does, draws a number of frames with the
// real window and graphics driver, and quits by itself. tools/smoke_test_gui.sh uses it to try a packaged
// program (DEV-010).
export module gfc.gui.app:frame_limit;

import std;
import gfc.core;
import gfc.editor;
import gfc.ui;

export namespace gfc::gui {

/// A layer that closes the application after a number of drawn frames. Frames that cannot be drawn do not
/// count, so a window that never shows anything stays open; whoever starts the program sets a time limit.
class FrameLimit
{
public:
    /// @brief Creates the layer.
    /// @param[in] frames  how many frames to draw.
    /// @pre @p frames is positive.
    explicit FrameLimit(int frames) GFC_PRE(frames > 0) :
        _remaining(frames)
    {}

    /// @brief The layer's name.
    /// @return "frame limit".
    [[nodiscard]] static std::string_view name() noexcept
    {
        return "frame limit";
    }

    /// @brief Counts a drawn frame, and asks for the next one or for the end.
    /// @param[in,out] context  the application services.
    void onUi(ui::AppContext & context)
    {
        --_remaining;
        if (_remaining > 0)
        {
            context.requestRedraw();
            return;
        }
        log::info("frame limit reached, quitting");
        context.requestClose();
    }

private:
    int _remaining; ///< Frames still to draw.
};

static_assert(ui::DrawsUi<FrameLimit>);

/// @brief Checks that the files given at the start were opened, for a run that nobody watches.
/// @param[in] document  the opened files.
/// @return an empty value if there is a flow and no file has an error, else what is wrong.
[[nodiscard]] std::expected<void, std::string> checkOpened(const editor::Document & document)
{
    const auto & diagnostics = document.workspace().diagnostics;
    const auto error = std::ranges::find(diagnostics, core::Severity::ERROR, &core::Diagnostic::severity);
    if (error != diagnostics.end())
    {
        return std::unexpected{ core::format(*error) };
    }
    if (!document.hasFlow())
    {
        return std::unexpected{ std::string{ "no flow was opened" } };
    }
    return {};
}

} // namespace gfc::gui
