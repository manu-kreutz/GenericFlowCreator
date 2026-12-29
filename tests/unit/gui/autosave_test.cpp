#include "contract_violation.hpp"

#include <gtest/gtest.h>

#ifndef _WIN32
#    include <signal.h> // NOLINT(modernize-deprecated-headers, hicpp-deprecated-headers): SIGKILL is POSIX
#endif

import std;
import gfc.data;
import gfc.editor;
import gfc.gui.app;
import gfc.io.json;
import gfc.model;
import gfc.ui;

namespace {

using gfc::editor::Recovery;
using gfc::editor::Session;
using gfc::gui::Autosave;
using gfc::gui::Ending;
using gfc::gui::RecoveryFile;
using gfc::gui::StoreResult;
using gfc::ui::FrameClock;

namespace fs = std::filesystem;

/// @brief The supported file formats, as in main.cpp.
/// @return JSON only.
[[nodiscard]] gfc::data::FormatSet formats()
{
    return gfc::data::FormatSet{ { gfc::io::json::format() } };
}

/// @brief Changes that can be told apart by their source.
/// @param[in] source  the source path.
/// @return changes without flows.
[[nodiscard]] Recovery changesOf(const fs::path & source)
{
    return { .sources = { source }, .flows = {} };
}

/// A session on a copy of the example, a folder for recovery files, and a clock the test moves.
class AutosaveTest : public ::testing::Test
{
public:
    AutosaveTest(const AutosaveTest &) = delete ("owns the folder");
    AutosaveTest(AutosaveTest &&) = delete ("owns the folder");
    AutosaveTest & operator=(const AutosaveTest &) = delete ("owns the folder");
    AutosaveTest & operator=(AutosaveTest &&) = delete ("owns the folder");

    /// @brief Removes the folder.
    ~AutosaveTest() override
    {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }

protected:
    /// @brief Copies the example into a fresh folder and opens the copy.
    AutosaveTest()
    {
        fs::remove_all(root);
        fs::create_directories(root);
        fs::copy(GFC_EXAMPLES_DIR "/libraries", root / "documents");
        fs::copy(GFC_EXAMPLES_DIR "/flows", root / "documents");
        const std::array paths{ root / "documents" };
        session.open(paths);
    }

    /// @brief Claims a recovery file.
    /// @return the file, or std::nullopt.
    [[nodiscard]] std::optional<RecoveryFile> claim() const
    {
        return RecoveryFile::claim(folder, formats());
    }

    /// @brief Changes the flow.
    void edit()
    {
        EXPECT_TRUE(session.placeNode("consumer.three_phase", {}));
    }

    /// @brief The files that were set aside.
    /// @return their number.
    [[nodiscard]] std::ptrdiff_t keptFiles() const
    {
        const auto kept = [](const fs::directory_entry & entry)
        {
            return entry.path().filename().string().starts_with("kept-");
        };
        return std::ranges::count_if(fs::directory_iterator{ folder }, kept);
    }

    fs::path root =
        fs::temp_directory_path() / std::format("gfc_autosave_test_{}", ::testing::UnitTest::GetInstance()->current_test_info()->name());
    fs::path folder = root / "recovery";
    Session session{ formats() };
    FrameClock::time_point now{ std::chrono::hours{ 1 } };
};

TEST_F(AutosaveTest, GivesEveryRunningInstanceItsOwnFile)
{
    std::vector<RecoveryFile> claimed;
    std::set<fs::path> paths;
    for (int instance = 0; instance < RecoveryFile::MAX_INSTANCES; ++instance)
    {
        auto file = claim();
        ASSERT_TRUE(file.has_value());
        EXPECT_FALSE(file->exists());
        paths.insert(file->path());
        claimed.push_back(std::move(*file));
    }
    EXPECT_EQ(paths.size(), claimed.size());
    EXPECT_FALSE(claim().has_value()); // all are in use

    ASSERT_TRUE(claimed.at(2).write(changesOf("lost")));
    const fs::path left_behind = claimed.at(2).path();
    claimed.erase(claimed.begin() + 2); // that instance ended without removing its file
    claimed.erase(claimed.begin());     // and one ended properly

    const auto next = claim();
    ASSERT_TRUE(next.has_value());
    EXPECT_EQ(next->path(), left_behind); // the one with lost changes comes first
    EXPECT_EQ(next->read(), changesOf("lost"));
    ASSERT_TRUE(claim().has_value());
}

TEST_F(AutosaveTest, LeavesTheChangesOfARunningInstanceAlone)
{
    const auto running = claim();
    ASSERT_TRUE(running.has_value());
    ASSERT_TRUE(running->write(changesOf("in use")));

    const auto other = claim();

    ASSERT_TRUE(other.has_value());
    EXPECT_FALSE(other->exists());
}

TEST_F(AutosaveTest, StoresAnEditAfterTheDelay)
{
    const auto observed = folder / "recovery-1.json";
    Autosave autosave{ claim() };
    EXPECT_FALSE(autosave.found().has_value());
    EXPECT_EQ(autosave.update(session, now), std::nullopt); // nothing to store: the main loop may sleep

    edit();
    EXPECT_EQ(autosave.update(session, now), Autosave::DELAY);
    now += std::chrono::seconds{ 4 };
    edit(); // more edits do not move the time
    EXPECT_EQ(autosave.update(session, now), Autosave::DELAY - std::chrono::seconds{ 4 });
    EXPECT_FALSE(fs::exists(observed));

    now += Autosave::DELAY;
    EXPECT_EQ(autosave.update(session, now), std::nullopt);
    EXPECT_TRUE(fs::exists(observed));
    fs::remove(observed);
    EXPECT_EQ(autosave.update(session, now), std::nullopt);
    EXPECT_FALSE(fs::exists(observed)); // nothing new, so nothing is written again

    session.undo(); // a change as well
    EXPECT_EQ(autosave.update(session, now), Autosave::DELAY);
}

TEST_F(AutosaveTest, RemovesTheChangesOnceTheyAreSaved)
{
    const auto observed = folder / "recovery-1.json";
    Autosave autosave{ claim() };
    edit();
    std::ignore = autosave.update(session, now);
    std::ignore = autosave.update(session, now + Autosave::DELAY);
    ASSERT_TRUE(fs::exists(observed));

    session.save();
    EXPECT_EQ(autosave.update(session, now), std::nullopt);
    EXPECT_FALSE(fs::exists(observed));
}

TEST_F(AutosaveTest, KeepsTheLatestChangesWhenTheApplicationFails)
{
    {
        Autosave autosave{ claim() };
        edit();
        autosave.end(session, Ending::UNEXPECTED); // before the delay is over
    }
    {
        Autosave autosave{ claim() };
        ASSERT_TRUE(autosave.found().has_value());
        EXPECT_EQ(*autosave.found(), session.document().unsavedChanges());
        EXPECT_EQ(autosave.update(session, now), std::nullopt); // the lost changes are not overwritten
        autosave.end(session, Ending::CONFIRMED);               // no decision: asked again
    }
    Autosave autosave{ claim() };
    ASSERT_TRUE(autosave.found().has_value());
    autosave.discard();
    EXPECT_FALSE(autosave.found().has_value());
    EXPECT_CONTRACT_VIOLATION(autosave.discard());
    EXPECT_CONTRACT_VIOLATION(autosave.restore(session));
}

TEST_F(AutosaveTest, RemovesTheChangesWhenTheUserQuits)
{
    {
        Autosave autosave{ claim() };
        edit();
        autosave.end(session, Ending::UNEXPECTED);
        autosave.end(session, Ending::CONFIRMED);
    }
    EXPECT_FALSE(Autosave{ claim() }.found().has_value());
}

TEST_F(AutosaveTest, RestoresTheChangesIntoANewSession)
{
    edit();
    const gfc::model::Flow edited = session.document().flow();
    {
        Autosave autosave{ claim() };
        autosave.end(session, Ending::UNEXPECTED);
    }
    Autosave autosave{ claim() };
    Session next{ formats() };

    autosave.restore(next);

    EXPECT_EQ(next.document().flow(), edited);
    EXPECT_EQ(next.notice()->text, "Restored 1 of 1 flow(s) with unsaved changes");
    EXPECT_EQ(autosave.update(next, now), Autosave::DELAY); // still unsaved, so stored again
    EXPECT_EQ(keptFiles(), 0);
}

TEST_F(AutosaveTest, KeepsAFileThatCannotBeRestoredCompletely)
{
    {
        Autosave autosave{ claim() };
        edit();
        autosave.end(session, Ending::UNEXPECTED);
    }
    fs::remove_all(root / "documents"); // the library is gone
    Autosave autosave{ claim() };
    Session next{ formats() };

    autosave.restore(next);

    EXPECT_EQ(next.notice()->text, "Restored 0 of 1 flow(s) with unsaved changes, see Problems");
    EXPECT_FALSE(next.document().problems().empty());
    EXPECT_EQ(keptFiles(), 1);
}

TEST_F(AutosaveTest, SetsUnreadableFilesAside)
{
    fs::create_directories(folder);
    for (const std::string_view content : { "{ damaged", R"({"format": "gfc.recovery/99", "sources": [], "flows": []})" })
    {
        std::ofstream{ folder / "recovery-1.json" } << content;
        EXPECT_FALSE(Autosave{ claim() }.found().has_value());
        EXPECT_FALSE(fs::exists(folder / "recovery-1.json"));
        std::this_thread::sleep_for(std::chrono::milliseconds{ 2 }); // the names of kept files hold the time
    }
    EXPECT_EQ(keptFiles(), 2);
}

TEST_F(AutosaveTest, NamesTheFileItselfIfItCannotBeSetAside)
{
    const auto file = claim();
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(file->setAside(), file->path()); // there is nothing to move
}

TEST_F(AutosaveTest, StoresAtOnceWhenAsked)
{
    Autosave autosave{ claim() };
    EXPECT_EQ(autosave.storeNow(session), StoreResult::NOTHING_UNSAVED);
    EXPECT_FALSE(fs::exists(folder / "recovery-1.json"));

    edit();
    EXPECT_EQ(autosave.storeNow(session), StoreResult::STORED);
    EXPECT_TRUE(fs::exists(folder / "recovery-1.json"));
    EXPECT_EQ(autosave.update(session, now), std::nullopt); // the changes are stored already
}

TEST_F(AutosaveTest, ReportsChangesThatCannotBeStored)
{
    edit();
    EXPECT_EQ(Autosave{ std::nullopt }.storeNow(session), StoreResult::FAILED);

    Autosave{ claim() }.end(session, Ending::UNEXPECTED);
    Autosave autosave{ claim() };
    ASSERT_TRUE(autosave.found().has_value());
    EXPECT_EQ(autosave.storeNow(session), StoreResult::FAILED); // the lost changes are not overwritten
}

TEST(UnexpectedEndMessage, TellsWhatBecameOfTheChanges)
{
    using gfc::gui::unexpectedEndMessage;
    EXPECT_EQ(unexpectedEndMessage("reason", StoreResult::NOTHING_UNSAVED), "reason");
    EXPECT_EQ(unexpectedEndMessage("reason", StoreResult::STORED),
              "reason\n\nYour unsaved changes are stored. The next start offers to restore them.");
    EXPECT_EQ(unexpectedEndMessage("reason", StoreResult::FAILED), "reason\n\nYour unsaved changes could not be stored.");
}

TEST_F(AutosaveTest, WorksWithoutARecoveryFile)
{
    Autosave autosave{ std::nullopt };
    edit();
    EXPECT_EQ(autosave.update(session, now), std::nullopt);
    autosave.end(session, Ending::UNEXPECTED);
    EXPECT_FALSE(fs::exists(folder));
}

TEST_F(AutosaveTest, SurvivesAFolderThatDisappears)
{
#ifdef _WIN32
    GTEST_SKIP() << "Windows does not remove a folder with an open file, and the lock file is open";
#else
    Autosave autosave{ claim() };
    edit();
    std::ignore = autosave.update(session, now);
    fs::remove_all(folder);

    EXPECT_EQ(autosave.update(session, now + Autosave::DELAY), std::nullopt); // logged, the editor goes on
    EXPECT_TRUE(session.document().dirty());
#endif
}

TEST_F(AutosaveTest, FindsTheChangesOfAKilledInstance)
{
#ifndef _WIN32
    ::testing::GTEST_FLAG(death_test_style) = "fast"; // the killed process is a copy of this one
    const auto work_until_killed = [this]
    {
        Autosave autosave{ claim() };
        edit();
        std::ignore = autosave.update(session, now);
        std::ignore = autosave.update(session, now + Autosave::DELAY);
        std::ignore = ::raise(SIGKILL);
    };
    EXPECT_EXIT(work_until_killed(), ::testing::KilledBySignal(SIGKILL), "");

    const Autosave autosave{ claim() };
    ASSERT_TRUE(autosave.found().has_value());
    EXPECT_EQ(autosave.found()->flows.size(), 1U);
#else
    GTEST_SKIP() << "needs POSIX signals";
#endif
}

} // namespace
