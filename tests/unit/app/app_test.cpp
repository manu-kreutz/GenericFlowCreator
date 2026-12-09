#include <gtest/gtest.h>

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
        fs::copy_file(GFC_EXAMPLES_DIR "/power/power.events.json", directory / "nested" / "library.json");
        fs::copy_file(GFC_EXAMPLES_DIR "/power/festival.json", directory / "festival.json");
    }

    /// @brief Creates or overwrites a file in the temporary directory.
    /// @param[in] name     the file name, relative to the temporary directory.
    /// @param[in] content  the file content.
    void write(const fs::path & name, std::string_view content) const
    {
        std::ofstream{ directory / name } << content;
    }

    /// @brief Collects the diagnostic messages of a workspace.
    /// @param[in] workspace  the loaded workspace.
    /// @return the messages, in order.
    [[nodiscard]] static std::vector<std::string> messages(const gfc::app::Workspace & workspace)
    {
        return workspace.diagnostics | std::views::transform(&gfc::core::Diagnostic::message) | std::ranges::to<std::vector<std::string>>();
    }

    /// The temporary directory, unique per test run.
    fs::path directory = fs::temp_directory_path() / std::format("gfc_app_test_{}", ::testing::UnitTest::GetInstance()->random_seed());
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
