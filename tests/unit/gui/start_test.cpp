#include "contract_violation.hpp"

#include <gtest/gtest.h>

import std;
import gfc.data;
import gfc.editor;
import gfc.gui.app;
import gfc.io.json;
import gfc.ui;

namespace {

using gfc::gui::FrameLimit;
using gfc::gui::OpenEditor;
using gfc::gui::parseStartArguments;
using gfc::gui::ProgramCall;
using gfc::gui::ShowHelp;
using gfc::gui::ShowVersion;
using gfc::gui::StartCommand;

namespace fs = std::filesystem;

/// @brief Parses arguments that must be right.
/// @param[in] args  the arguments without the program name.
/// @return the command.
[[nodiscard]] StartCommand parsed(const std::vector<std::string_view> & args)
{
    return parseStartArguments(args).value();
}

/// @brief Opens files of the examples in a new session.
/// @param[in] path  the path in the folder of the examples.
/// @return the session.
[[nodiscard]] gfc::editor::Session sessionWith(const fs::path & path)
{
    gfc::editor::Session session{ gfc::data::FormatSet{ { gfc::io::json::format() } } };
    const std::vector<fs::path> paths{ fs::path{ GFC_EXAMPLES_DIR } / path };
    session.open(paths);
    return session;
}

// Without options, all arguments are files and folders to open; none opens an empty editor.
TEST(StartOptions, OpensPaths)
{
    const OpenEditor nothing;
    const OpenEditor two{ .paths = { "examples", "my flow.json" } };
    EXPECT_EQ(parsed({}), StartCommand{ nothing });
    EXPECT_EQ(parsed({ "examples", "my flow.json" }), StartCommand{ two });
}

// The number of frames may stand before or after the paths.
TEST(StartOptions, ReadsTheFrameLimit)
{
    const OpenEditor expected{ .paths = { "examples" }, .frame_limit = 10 };
    EXPECT_EQ(parsed({ "--quit-after-frames", "10", "examples" }), StartCommand{ expected });
    EXPECT_EQ(parsed({ "examples", "--quit-after-frames", "10" }), StartCommand{ expected });
}

// Without a usable number, the program would run forever or end at once.
TEST(StartOptions, RejectsAWrongFrameLimit)
{
    const std::vector<std::string_view> no_value{ "--quit-after-frames" };
    EXPECT_EQ(parseStartArguments(no_value).error(), "'--quit-after-frames' needs a positive number");
    for (const std::string_view value : { "", "0", "-1", "ten", "10x", "99999999999" })
    {
        const std::vector<std::string_view> args{ "--quit-after-frames", value };
        EXPECT_FALSE(parseStartArguments(args).has_value()) << value;
    }
}

// Help and version need no window and win over what follows, even if that is wrong.
TEST(StartOptions, AnswersHelpAndVersion)
{
    EXPECT_EQ(parsed({ "-h" }), StartCommand{ ShowHelp{} });
    EXPECT_EQ(parsed({ "--help", "--wrong" }), StartCommand{ ShowHelp{} });
    EXPECT_EQ(parsed({ "-v" }), StartCommand{ ShowVersion{} });
    EXPECT_EQ(parsed({ "examples", "--version" }), StartCommand{ ShowVersion{} });
}

// After "--", an argument is a path whatever it looks like.
TEST(StartOptions, TakesEverythingAfterTheSeparatorAsPath)
{
    const OpenEditor expected{ .paths = { "--help", "--", "-x.json" } };
    EXPECT_EQ(parsed({ "--", "--help", "--", "-x.json" }), StartCommand{ expected });
}

// A mistyped option is an error and not a file that does not exist.
TEST(StartOptions, RejectsUnknownOptions)
{
    const std::vector<std::string_view> args{ "examples", "--quit" };
    EXPECT_EQ(parseStartArguments(args).error(), "unknown option '--quit'");
}

// The usage text names every option.
TEST(StartOptions, DescribesEveryOption)
{
    for (const std::string_view option : { "--quit-after-frames", "--help", "--version", "-h", "-v", "--  " })
    {
        EXPECT_TRUE(gfc::gui::START_USAGE.contains(option)) << option;
    }
}

// Each drawn frame asks for the next one, so the program does not wait for input; the last one closes.
TEST(FrameLimit, ClosesAfterItsFrames)
{
    gfc::ui::AppContext context{ gfc::ui::WindowState{}, gfc::ui::ThemeKind::DARK };
    constexpr int FRAMES = 3;
    FrameLimit layer{ FRAMES };
    EXPECT_EQ(FrameLimit::name(), "frame limit");
    for (int frame = 1; frame < FRAMES; ++frame)
    {
        layer.onUi(context);
        ASSERT_FALSE(context.closeRequested()) << "frame " << frame;
    }
    layer.onUi(context);
    EXPECT_TRUE(context.closeRequested());
}

// Zero frames cannot be drawn.
TEST(FrameLimit, NeedsAFrame)
{
    EXPECT_CONTRACT_VIOLATION(FrameLimit{ 0 });
}

// The examples pass; warnings do not count as errors.
TEST(CheckOpened, AcceptsTheExamples)
{
    const auto session = sessionWith("");
    EXPECT_TRUE(gfc::gui::checkOpened(session.document()).has_value());
}

// A library alone shows no flow, so the canvas would stay empty.
TEST(CheckOpened, NeedsAFlow)
{
    const auto session = sessionWith("libraries");
    EXPECT_EQ(gfc::gui::checkOpened(session.document()).error(), "no flow was opened");
}

// A path that does not exist is the reason of the failure, not only a missing flow.
TEST(CheckOpened, ReportsAFileError)
{
    const auto session = sessionWith("missing.json");
    const auto result = gfc::gui::checkOpened(session.document());
    ASSERT_FALSE(result.has_value());
    EXPECT_TRUE(result.error().contains("missing.json")) << result.error();
}

// Every program gets the title and the message; a program is never called through a shell, so characters
// with a meaning for a shell stay as they are.
TEST(ErrorDialog, PassesTitleAndMessage)
{
    const auto calls = gfc::gui::errorDialogCalls("Title", "no driver: $(x) <b>");
    ASSERT_FALSE(calls.empty());
    for (const ProgramCall & call : calls)
    {
        const std::string joined = call | std::views::join_with(' ') | std::ranges::to<std::string>();
        EXPECT_TRUE(joined.contains("Title")) << joined;
        EXPECT_TRUE(joined.contains("no driver: $(x) <b>")) << joined;
    }
}

#ifdef __unix__
// Programs that are not installed are skipped, and only the first installed one runs.
TEST(ErrorDialog, RunsTheFirstInstalledProgram)
{
    const fs::path folder = fs::temp_directory_path() / std::format("gfc_error_dialog_{}", std::random_device{}());
    const fs::path first = folder / "first";
    const fs::path second = folder / "second";
    const std::vector<ProgramCall> calls{
        { "gfc-program-that-is-not-installed" },
        { "mkdir", "-p", first.string() },
        { "mkdir", "-p", second.string() },
    };
    EXPECT_TRUE(gfc::gui::runFirstInstalled(calls));
    EXPECT_TRUE(fs::exists(first)); // it also waited until the program ended
    EXPECT_FALSE(fs::exists(second));
    fs::remove_all(folder);
}
#endif

// Without any of the programs, the message is only on the error output and in the log.
TEST(ErrorDialog, ReportsThatNoProgramIsInstalled)
{
    EXPECT_FALSE(gfc::gui::runFirstInstalled({ { "gfc-program-that-is-not-installed" } }));
    EXPECT_FALSE(gfc::gui::runFirstInstalled({}));
}

// A call without a program's name is a mistake of the caller.
TEST(ErrorDialog, NeedsAProgram)
{
    EXPECT_CONTRACT_VIOLATION(static_cast<void>(gfc::gui::runProgram({})));
}

} // namespace
