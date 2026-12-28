#include <gtest/gtest.h>

#ifndef _WIN32
#    include <signal.h>       // NOLINT(modernize-deprecated-headers, hicpp-deprecated-headers): SIGXFSZ is POSIX
#    include <sys/resource.h> // setrlimit: a folder that cannot be opened, even as root
#    include <unistd.h>       // geteuid
#endif

import std;
import gfc.app;
import gfc.core;
import gfc.data;
import gfc.io.json;
import gfc.model;

namespace {

namespace fs = std::filesystem;

/// Fixture for workspace tests: a temporary directory with a copy of the power example.
class AppTest : public ::testing::Test
{
public:
    AppTest(const AppTest &) = delete;
    AppTest & operator=(const AppTest &) = delete;
    AppTest(AppTest &&) = delete;
    AppTest & operator=(AppTest &&) = delete;

    /// @brief Removes the temporary directory.
    ~AppTest() override
    {
        std::error_code ignored;
        fs::remove_all(directory, ignored);
    }

protected:
    /// @brief Creates a temporary directory holding the example library (nested) and flow.
    AppTest()
    {
        fs::remove_all(directory);
        fs::create_directories(directory / "nested");
        fs::copy_file(GFC_EXAMPLES_DIR "/libraries/power.events.json", directory / "nested" / "library.json");
        fs::copy_file(GFC_EXAMPLES_DIR "/flows/festival.json", directory / "festival.json");
    }

    /// @brief Creates or overwrites a file in the temporary directory.
    /// @param[in] name     the file name, relative to the temporary directory.
    /// @param[in] content  the file content.
    void write(const fs::path & name, std::string_view content) const
    {
        std::ofstream{ directory / name } << content;
    }

    /// @brief Writes a library with one pin type, which is called like the library.
    /// @param[in] name      the file name, relative to the temporary directory.
    /// @param[in] id        the id of the library.
    /// @param[in] needed    further members, e.g. "requires", with a comma at the end.
    void writeLibrary(const fs::path & name, std::string_view id, std::string_view needed = "") const
    {
        write(name,
              std::format(R"({{"format": "gfc.library/1", "library": {{"id": "{0}", "version": "1.0.0"}}, {1}
                              "pin_types": [{{"id": "{0}", "fields": [{{"name": "P", "kind": "power"}}]}}]}})",
                          id,
                          needed));
    }

    /// @brief The ids of the loaded libraries.
    /// @param[in] workspace  the loaded workspace.
    /// @return the ids, in the order in which they were loaded.
    [[nodiscard]] static std::vector<std::string> libraryIds(const gfc::app::Workspace & workspace)
    {
        return workspace.catalog.libraries | std::views::transform(&gfc::model::Library::id) | std::ranges::to<std::vector<std::string>>();
    }

    /// @brief Collects the diagnostic messages of a workspace.
    /// @param[in] workspace  the loaded workspace.
    /// @return the messages, in order.
    [[nodiscard]] static std::vector<std::string> messages(const gfc::app::Workspace & workspace)
    {
        return workspace.diagnostics | std::views::transform(&gfc::core::Diagnostic::message) | std::ranges::to<std::vector<std::string>>();
    }

    /// The temporary directory, one per test (tests run in parallel).
    fs::path directory =
        fs::temp_directory_path() / std::format("gfc_app_test_{}", ::testing::UnitTest::GetInstance()->current_test_info()->name());
    gfc::data::FormatSet formats{ { gfc::io::json::format() } }; ///< The supported formats (JSON).
};

TEST_F(AppTest, LoadsDirectoriesRecursively)
{
    write("notes.txt", "ignored, unsupported extension");
    const std::vector<fs::path> paths{ directory };
    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);
    EXPECT_TRUE(workspace.diagnostics.empty());
    EXPECT_EQ(workspace.library_count, 1U);
    EXPECT_EQ(workspace.flow_count, 1U);
    ASSERT_EQ(workspace.flows.size(), 1U);
    EXPECT_EQ(workspace.flows.front().second.nodes.size(), 10U);
}

TEST_F(AppTest, FindsTheLibraryOfAFlowOpenedAloneInItsFolder)
{
    fs::create_directories(directory / "alone");
    fs::copy_file(GFC_EXAMPLES_DIR "/libraries/power.events.json", directory / "alone" / "power.json");
    fs::copy_file(GFC_EXAMPLES_DIR "/flows/festival.json", directory / "alone" / "festival.json");
    write("alone/broken.json", "{");                              // not reported: the user did not name it
    write("alone/other.json", R"({"format": "something else"})"); // nor this one

    const std::vector<fs::path> flow_only{ directory / "alone" / "festival.json" };
    const gfc::app::Workspace workspace = gfc::app::load(flow_only, formats);
    EXPECT_TRUE(workspace.diagnostics.empty()) << messages(workspace).front();
    EXPECT_EQ(workspace.library_count, 1U);
    ASSERT_EQ(workspace.flows.size(), 1U);

    // A library that was named as well is not loaded twice.
    const std::vector<fs::path> both{ directory / "alone" / "festival.json", directory / "alone" / "power.json" };
    const gfc::app::Workspace named = gfc::app::load(both, formats);
    EXPECT_TRUE(named.diagnostics.empty());
    EXPECT_EQ(named.library_count, 1U);
}

TEST_F(AppTest, LoadsOnlyTheNamedLibraryFromTheFlowsFolder)
{
    fs::create_directories(directory / "mixed");
    fs::copy_file(GFC_EXAMPLES_DIR "/libraries/power.events.json", directory / "mixed" / "power.json");
    write("mixed/no_id.json", R"({"format": "gfc.library/1", "library": {}})");
    write("mixed/other.json", R"({"format": "gfc.library/1", "library": {"id": "other"}})");
    write("mixed/a_flow.json", R"({"format": "gfc.flow/1", "libraries": [1, "power.events"], "nodes": []})");

    write("mixed/no_libraries.json", R"({"format": "gfc.flow/1", "nodes": []})");

    const std::vector<fs::path> flows{ directory / "mixed" / "a_flow.json", directory / "mixed" / "no_libraries.json" };
    const gfc::app::Workspace workspace = gfc::app::load(flows, formats);

    ASSERT_EQ(workspace.catalog.libraries.size(), 1U); // neither the library without id nor the other one
    EXPECT_EQ(workspace.catalog.libraries.front().id, "power.events");
    EXPECT_EQ(workspace.library_count, 1U);
    EXPECT_FALSE(workspace.diagnostics.empty()); // the number in "libraries" is reported by the flow decoder
}

TEST_F(AppTest, FindsTheLibraryOfAFlowNamedRelativeToTheWorkingDirectory)
{
    fs::create_directories(directory / "here");
    fs::copy_file(GFC_EXAMPLES_DIR "/libraries/power.events.json", directory / "here" / "power.json");
    fs::copy_file(GFC_EXAMPLES_DIR "/flows/festival.json", directory / "here" / "festival.json");
    const fs::path previous = fs::current_path();
    fs::current_path(directory / "here"); // every test runs in a process of its own

    const std::vector<fs::path> relative{ "festival.json" };
    const gfc::app::Workspace workspace = gfc::app::load(relative, formats);
    fs::current_path(previous);

    EXPECT_TRUE(workspace.diagnostics.empty());
    EXPECT_EQ(workspace.flows.size(), 1U);
}

TEST_F(AppTest, SkipsFoldersOtherFilesAndTheRestOnceTheLibraryIsFound)
{
    fs::create_directories(directory / "busy" / "folder.json"); // a folder, even with a supported extension
    fs::copy_file(GFC_EXAMPLES_DIR "/libraries/power.events.json", directory / "busy" / "a_power.json");
    fs::copy_file(GFC_EXAMPLES_DIR "/flows/festival.json", directory / "busy" / "festival.json");
    write("busy/notes.txt", "not a document");
    write("busy/z_broken.json", "{"); // after the library: no longer read

    const std::vector<fs::path> flow_only{ directory / "busy" / "festival.json" };
    const gfc::app::Workspace workspace = gfc::app::load(flow_only, formats);

    EXPECT_TRUE(workspace.diagnostics.empty()) << messages(workspace).front();
    EXPECT_EQ(workspace.library_count, 1U);
    EXPECT_EQ(workspace.flows.size(), 1U);
}

TEST_F(AppTest, FindsTheLibraryOfAFlowInTheLibrariesFolderNextToItsFolder)
{
    fs::copy(GFC_EXAMPLES_DIR "/libraries", directory / "libraries");
    fs::copy(GFC_EXAMPLES_DIR "/flows", directory / "flows");
    write("libraries/broken.json", "{"); // not reported: the user did not name it

    const std::vector<fs::path> flow_only{ directory / "flows" / "festival.json" };
    const gfc::app::Workspace workspace = gfc::app::load(flow_only, formats);

    EXPECT_TRUE(workspace.diagnostics.empty()) << messages(workspace).front();
    EXPECT_EQ(workspace.library_count, 1U);
    EXPECT_EQ(workspace.flows.size(), 1U);
}

TEST_F(AppTest, FindsTheLibrariesFolderFromTheFolderOfTheFlow)
{
    fs::copy(GFC_EXAMPLES_DIR "/libraries", directory / "libraries");
    fs::copy(GFC_EXAMPLES_DIR "/flows", directory / "flows");
    const fs::path previous = fs::current_path();
    fs::current_path(directory / "flows"); // every test runs in a process of its own

    const std::vector<fs::path> relative{ "festival.json" };
    const gfc::app::Workspace workspace = gfc::app::load(relative, formats);
    fs::current_path(previous);

    EXPECT_TRUE(workspace.diagnostics.empty());
    EXPECT_EQ(workspace.flows.size(), 1U);
}

TEST_F(AppTest, PrefersTheLibraryInTheFlowsOwnFolder)
{
    fs::copy(GFC_EXAMPLES_DIR "/libraries", directory / "flows");
    fs::copy(GFC_EXAMPLES_DIR "/flows", directory / "flows");
    fs::create_directories(directory / "libraries");
    write("libraries/power.json", R"({"format": "gfc.library/1", "library": {"id": "power.events"}})"); // invalid: no version

    const std::vector<fs::path> flow_only{ directory / "flows" / "festival.json" };
    const gfc::app::Workspace workspace = gfc::app::load(flow_only, formats);

    EXPECT_TRUE(workspace.diagnostics.empty()) << messages(workspace).front();
    EXPECT_EQ(workspace.library_count, 1U);
}

TEST_F(AppTest, FindsTheLibrariesOfSeveralFlowsInOneFolder)
{
    fs::create_directories(directory / "plans");
    writeLibrary("plans/a.json", "a"); // looked at for the first flow already, but only needed by the second one
    writeLibrary("plans/z.json", "z");
    write("plans/first.json", R"({"format": "gfc.flow/1", "libraries": ["z"], "nodes": []})");
    write("plans/second.json", R"({"format": "gfc.flow/1", "libraries": ["a"], "nodes": []})");

    const std::vector<fs::path> flows{ directory / "plans" / "first.json", directory / "plans" / "second.json" };
    const gfc::app::Workspace workspace = gfc::app::load(flows, formats);

    EXPECT_EQ(messages(workspace), std::vector<std::string>{});
    EXPECT_EQ(workspace.flows.size(), 2U);
}

TEST_F(AppTest, LoadsLibrariesAfterThoseTheyRequire)
{
    fs::create_directories(directory / "set");
    writeLibrary("set/1.json", "plugs", R"("requires": ["cables", {"id": "phases", "version": "1.0.0"}],)");
    writeLibrary("set/2.json", "alone");
    writeLibrary("set/3.json", "phases");
    writeLibrary("set/4.json", "cables", R"("requires": ["phases"],)");

    const std::vector<fs::path> paths{ directory / "set" };
    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);

    EXPECT_EQ(messages(workspace), std::vector<std::string>{});
    EXPECT_EQ(libraryIds(workspace), (std::vector<std::string>{ "phases", "cables", "plugs", "alone" }));
    EXPECT_EQ(workspace.library_count, 4U);
}

TEST_F(AppTest, FindsTheLibrariesThatALibraryRequires)
{
    fs::create_directories(directory / "flows");
    fs::create_directories(directory / "libraries");
    writeLibrary("libraries/a.json", "plugs", R"("requires": ["cables"],)");
    writeLibrary("libraries/b.json", "cables", R"("requires": ["phases"],)");
    writeLibrary("libraries/c.json", "phases");
    writeLibrary("libraries/d.json", "unused");
    write("flows/plan.json", R"({"format": "gfc.flow/1", "libraries": ["plugs"], "nodes": []})");

    for (const fs::path & opened : { fs::path{ "flows/plan.json" }, fs::path{ "libraries/a.json" } })
    {
        const std::vector<fs::path> paths{ directory / opened };
        const gfc::app::Workspace workspace = gfc::app::load(paths, formats);

        EXPECT_EQ(messages(workspace), std::vector<std::string>{}) << opened;
        EXPECT_EQ(libraryIds(workspace), (std::vector<std::string>{ "phases", "cables", "plugs" })) << opened;
    }
}

TEST_F(AppTest, ReportsARequiredLibraryThatIsMissing)
{
    fs::create_directories(directory / "set");
    writeLibrary("set/a.json", "plugs", R"("requires": [{"id": "cables", "version": "1.2.0"}],)");
    writeLibrary("set/b.json", "phases");

    const std::vector<fs::path> paths{ directory / "set" };
    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);

    EXPECT_EQ(messages(workspace), std::vector<std::string>{ "library 'cables' 1.2.0 is required but not loaded" });
    EXPECT_EQ(libraryIds(workspace), std::vector<std::string>{ "phases" });
}

TEST_F(AppTest, ReportsLibrariesThatRequireEachOther)
{
    fs::create_directories(directory / "set");
    writeLibrary("set/1.json", "outside", R"("requires": ["a"],)"); // needs the circle, but is not part of it
    writeLibrary("set/2.json", "a", R"("requires": ["free", "b"],)");
    writeLibrary("set/3.json", "b", R"("requires": ["c"],)");
    writeLibrary("set/4.json", "c", R"("requires": ["a"],)");
    writeLibrary("set/5.json", "itself", R"("requires": ["itself"],)");
    writeLibrary("set/6.json", "free");

    const std::vector<fs::path> paths{ directory / "set" };
    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);

    EXPECT_EQ(messages(workspace),
              (std::vector<std::string>{
                  "libraries require each other: a -> b -> c -> a",
                  "library 'a' is required but not loaded",
                  "libraries require each other: itself -> itself",
              }));
    EXPECT_EQ(workspace.diagnostics.front().location.source, (directory / "set" / "2.json").string());
    EXPECT_EQ(workspace.diagnostics.front().location.pointer, "/requires");
    EXPECT_EQ(libraryIds(workspace), std::vector<std::string>{ "free" });
    EXPECT_EQ(workspace.library_count, 6U);
}

TEST_F(AppTest, DoesNotLookForTheLibraryOfAFlowInOtherFolders)
{
    const std::vector<fs::path> flow_only{ directory / "festival.json" }; // the library is in nested/
    const gfc::app::Workspace workspace = gfc::app::load(flow_only, formats);

    EXPECT_TRUE(std::ranges::contains(messages(workspace), std::string{ "library 'power.events' 0.2.0 is not loaded" }));
    EXPECT_TRUE(workspace.flows.empty());
}

TEST_F(AppTest, ReportsBrokenDocuments)
{
    write("broken.json", "{");
    write("other.json", R"({"format": "something else"})");
    write("bad_library.json", R"({"format": "gfc.library/1"})");
    write("bad_flow.json", R"({"format": "gfc.flow/1", "libraries": [], "nodes": [{"id": "x", "type": "nope"}]})");
    const std::vector<fs::path> paths{ directory, directory / "missing" };
    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);
    const std::vector<std::string> found = messages(workspace);
    EXPECT_TRUE(std::ranges::contains(found, std::string{ "no such file or directory" }));
    EXPECT_TRUE(std::ranges::contains(found, std::string{ "not a GFC document: 'format' must be 'gfc.library/1' or 'gfc.flow/1'" }));
    EXPECT_TRUE(std::ranges::contains(found, std::string{ "missing member 'library'" }));
    EXPECT_TRUE(std::ranges::contains(found, std::string{ "unknown node type 'nope'" }));
    EXPECT_EQ(workspace.flows.size(), 1U);
    EXPECT_EQ(workspace.library_count, 2U);
}

TEST_F(AppTest, ReadsFilesSafely)
{
    EXPECT_FALSE(gfc::app::readFile(directory / "missing.json").has_value());
    const fs::path huge = directory / "huge.json";
    std::ofstream{ huge }.put(' ');
    fs::resize_file(huge, gfc::app::MAX_FILE_SIZE + 1);
    EXPECT_TRUE(gfc::app::readFile(huge).error().message.starts_with("file is larger than"));
    EXPECT_EQ(gfc::app::readDocument(directory / "a.yaml", formats).error().message, "unsupported file extension");
    EXPECT_EQ(gfc::app::readDocument(directory / "festival.json", formats)->kind(), gfc::app::DocumentKind::FLOW);
}

TEST_F(AppTest, SavesFlowsThatLoadAgain)
{
    const std::vector<fs::path> paths{ directory };
    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);
    const auto & [path, flow] = workspace.flows.front();

    const fs::path saved = directory / "saved.json";
    ASSERT_TRUE(gfc::app::saveFlow(saved, workspace.catalog, flow, formats).has_value());
    const auto document = gfc::app::readDocument(saved, formats);
    ASSERT_TRUE(document.has_value());
    EXPECT_EQ(gfc::model::decodeFlow(workspace.catalog, document->content, saved.string()), flow);

    EXPECT_EQ(gfc::app::saveFlow(directory / "saved.yaml", workspace.catalog, flow, formats).error().message, "unsupported file extension");
    EXPECT_EQ(gfc::app::saveFlow(directory / "nested", workspace.catalog, flow, gfc::data::FormatSet{ { gfc::io::json::format() } })
                  .error()
                  .message,
              "unsupported file extension");
    EXPECT_EQ(gfc::app::saveFlow(directory / "no_such_dir" / "x.json", workspace.catalog, flow, formats).error().message,
              "cannot write file");
}

TEST_F(AppTest, OpensAndSavesFilesNamedInOtherLanguages)
{
    const fs::path folder = directory / "B\u00FChne \u6F14\u51FA";
    fs::create_directories(folder);
    fs::rename(directory / "festival.json", folder / "Gr\u00F6\u00DFe.json");
    const std::vector<fs::path> paths{ directory };

    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);
    EXPECT_TRUE(workspace.diagnostics.empty());
    ASSERT_EQ(workspace.flows.size(), 1U);
    const auto & [path, flow] = workspace.flows.front();
    EXPECT_EQ(path.filename(), fs::path{ "Gr\u00F6\u00DFe.json" });

    const fs::path saved = folder / "\u6F14\u51FA.json";
    ASSERT_TRUE(gfc::app::saveFlow(saved, workspace.catalog, flow, formats).has_value());
    const auto document = gfc::app::readDocument(saved, formats);
    ASSERT_TRUE(document.has_value());
    EXPECT_EQ(gfc::model::decodeFlow(workspace.catalog, document->content, saved.string()), flow);
}

TEST_F(AppTest, KeepsTheFlowFileWhenSavingFails)
{
    const std::vector<fs::path> paths{ directory };
    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);
    const auto & [path, flow] = workspace.flows.front();
    const auto before = gfc::app::readFile(path);
    ASSERT_TRUE(before.has_value());

#ifndef _WIN32
    // A limit on the file size fails the write halfway, like a full disk. Every test runs in a process of its
    // own.
    constexpr rlim_t MAX_SIZE = 1024;
    ASSERT_GT(before->size(), MAX_SIZE);
    rlimit limit{};
    ASSERT_EQ(getrlimit(RLIMIT_FSIZE, &limit), 0);
    const rlimit small{ .rlim_cur = MAX_SIZE, .rlim_max = limit.rlim_max };
    ASSERT_NE(std::signal(SIGXFSZ, SIG_IGN), SIG_ERR); // the write fails instead of ending the process
    ASSERT_EQ(setrlimit(RLIMIT_FSIZE, &small), 0);
    const auto saved = gfc::app::saveFlow(path, workspace.catalog, flow, formats);
    setrlimit(RLIMIT_FSIZE, &limit);

    ASSERT_FALSE(saved.has_value());
    EXPECT_EQ(saved.error().message, "cannot write file");
    EXPECT_EQ(gfc::app::readFile(path), before);
#else
    GTEST_SKIP() << "needs setrlimit";
#endif
}

TEST_F(AppTest, WarnsAboutALibraryThatAFlowUsesButDoesNotList)
{
    write("unlisted.json", R"({"format": "gfc.flow/1", "libraries": [], "nodes": [{"id": "x", "type": "distributor.sub_32a"}]})");
    const std::vector<fs::path> paths{ directory / "nested", directory / "unlisted.json" };

    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);

    ASSERT_EQ(workspace.diagnostics.size(), 1U);
    const gfc::core::Diagnostic & warning = workspace.diagnostics.front();
    EXPECT_EQ(warning.severity, gfc::core::Severity::WARNING);
    EXPECT_EQ(warning.message, "library 'power.events' is used but not listed");
    EXPECT_EQ(warning.location.pointer, "/libraries");
    ASSERT_EQ(workspace.flows.size(), 1U); // it still opens, and saving it lists the library
    EXPECT_EQ(workspace.flows.front().second.libraries, std::vector<std::string>{ "power.events" });
}

TEST_F(AppTest, WarnsAboutAFlowMadeWithAnotherVersionOfItsLibrary)
{
    write("old.json", R"({"format": "gfc.flow/1", "libraries": [{"id": "power.events", "version": "0.1.0"}], "nodes": []})");
    // The library has changed so much that the flow does not load any more: the warning comes first and says why.
    write("older.json",
          R"({"format": "gfc.flow/1", "libraries": [{"id": "power.events", "version": "0.0.1"}], "nodes": [{"id": "x", "type": "gone"}]})");
    const std::vector<fs::path> paths{ directory / "nested", directory / "old.json", directory / "older.json" };

    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);

    EXPECT_EQ(messages(workspace),
              (std::vector<std::string>{
                  "the flow was made with library 'power.events' 0.1.0, but 0.2.0 is loaded: check the results",
                  "the flow was made with library 'power.events' 0.0.1, but 0.2.0 is loaded: check the results",
                  "unknown node type 'gone'",
              }));
    ASSERT_EQ(workspace.flows.size(), 1U);
}

TEST_F(AppTest, ReportsAFolderItCannotRead)
{
#ifndef _WIN32
    // Without free file descriptors no folder can be opened, whatever the user's rights (CI runs as root).
    const std::vector<fs::path> paths{ directory };
    rlimit limit{};
    ASSERT_EQ(getrlimit(RLIMIT_NOFILE, &limit), 0);
    const rlimit none{ .rlim_cur = 0, .rlim_max = limit.rlim_max };
    ASSERT_EQ(setrlimit(RLIMIT_NOFILE, &none), 0);
    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);
    const auto unopened = gfc::app::readFile(directory / "festival.json");
    setrlimit(RLIMIT_NOFILE, &limit);

    ASSERT_EQ(workspace.diagnostics.size(), 1U);
    EXPECT_TRUE(workspace.diagnostics.front().message.starts_with("cannot read folder: ")) << workspace.diagnostics.front().message;
    EXPECT_EQ(workspace.diagnostics.front().location.source, directory.string());
    EXPECT_TRUE(gfc::core::hasErrors(workspace.diagnostics)); // so gfc-cli fails (CLI-003)
    ASSERT_FALSE(unopened.has_value());
    EXPECT_EQ(unopened.error().message, "cannot open file for reading");
#else
    GTEST_SKIP() << "needs setrlimit";
#endif
}

TEST_F(AppTest, DoesNotFollowLinksToFolders)
{
    std::error_code error;
    fs::create_directory_symlink(directory, directory / "loop", error);
    if (error)
    {
        GTEST_SKIP() << "cannot create links here: " << error.message(); // e.g. Windows without the right to
    }
    const std::vector<fs::path> paths{ directory };

    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);

    EXPECT_TRUE(workspace.diagnostics.empty());
    EXPECT_EQ(workspace.library_count, 1U); // each file once, not again through the link
    EXPECT_EQ(workspace.flows.size(), 1U);
}

TEST_F(AppTest, LoadsTheReadableFoldersNextToAnUnreadableOne)
{
#ifndef _WIN32
    if (::geteuid() == 0)
    {
        GTEST_SKIP() << "permissions do not lock a folder for root";
    }
    fs::create_directories(directory / "locked");
    fs::permissions(directory / "locked", fs::perms::none);
    const std::vector<fs::path> paths{ directory };
    const gfc::app::Workspace workspace = gfc::app::load(paths, formats);
    fs::permissions(directory / "locked", fs::perms::owner_all);

    ASSERT_EQ(workspace.diagnostics.size(), 1U);
    EXPECT_EQ(workspace.diagnostics.front().location.source, (directory / "locked").string());
    EXPECT_EQ(workspace.library_count, 1U);
    EXPECT_EQ(workspace.flows.size(), 1U);
#else
    GTEST_SKIP() << "needs POSIX permissions";
#endif
}

TEST_F(AppTest, RecognisesDocumentKinds)
{
    const auto kind = [](std::string_view text)
    {
        return gfc::app::Document{ .path = {}, .content = *gfc::io::json::format().parse(text, "x") }.kind();
    };
    EXPECT_EQ(kind(R"({"format": "gfc.library/1"})"), gfc::app::DocumentKind::LIBRARY);
    EXPECT_EQ(kind(R"({"format": "gfc.flow/1"})"), gfc::app::DocumentKind::FLOW);
    EXPECT_EQ(kind(R"({"format": 1})"), gfc::app::DocumentKind::UNKNOWN);
    EXPECT_EQ(kind(R"({})"), gfc::app::DocumentKind::UNKNOWN);
    EXPECT_EQ(kind("[]"), gfc::app::DocumentKind::UNKNOWN);
}

} // namespace
