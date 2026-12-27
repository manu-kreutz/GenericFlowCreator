#include <gtest/gtest.h>

#ifdef __unix__
#    include <signal.h>       // NOLINT(modernize-deprecated-headers, hicpp-deprecated-headers): SIGXFSZ is POSIX
#    include <sys/resource.h> // setrlimit: a write that fails halfway, like on a full disk
#    include <unistd.h>       // geteuid
#endif

import std;
import gfc.core;

namespace {

namespace fs = std::filesystem;

/// A fresh temporary folder for the files written by a test.
class ReplaceFile : public ::testing::Test
{
public:
    ReplaceFile(const ReplaceFile &) = delete;
    ReplaceFile & operator=(const ReplaceFile &) = delete;
    ReplaceFile(ReplaceFile &&) = delete;
    ReplaceFile & operator=(ReplaceFile &&) = delete;

    /// @brief Removes the folder.
    ~ReplaceFile() override
    {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }

protected:
    /// @brief Creates the folder with one file.
    ReplaceFile()
    {
        fs::remove_all(folder);
        fs::create_directories(folder);
        std::ofstream{ file } << "old";
    }

    /// @brief Reads a file.
    /// @param[in] path  the file.
    /// @return its content.
    [[nodiscard]] static std::string read(const fs::path & path)
    {
        std::ifstream stream{ path, std::ios::binary };
        return { std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };
    }

    /// @brief Counts what the folder contains, to find temporary files left behind.
    /// @return the number of entries.
    [[nodiscard]] std::ptrdiff_t entryCount() const
    {
        return std::ranges::distance(fs::directory_iterator{ folder });
    }

    /// The folder, one per test (tests run in parallel).
    fs::path folder =
        fs::temp_directory_path() / std::format("gfc_files_test_{}", ::testing::UnitTest::GetInstance()->current_test_info()->name());
    fs::path file = folder / "file.txt"; ///< An existing file with the content "old".
};

TEST_F(ReplaceFile, CreatesAndReplacesFiles)
{
    EXPECT_TRUE(gfc::core::replaceFile(file, "new"));
    EXPECT_EQ(read(file), "new");
    EXPECT_TRUE(gfc::core::replaceFile(folder / "other.txt", "other"));
    EXPECT_EQ(read(folder / "other.txt"), "other");
    EXPECT_EQ(entryCount(), 2);
}

TEST_F(ReplaceFile, WritesIntoTheWorkingDirectory)
{
    const fs::path previous = fs::current_path();
    fs::current_path(folder); // every test runs in a process of its own
    const bool written = gfc::core::replaceFile("relative.txt", "new");
    fs::current_path(previous);

    EXPECT_TRUE(written);
    EXPECT_EQ(read(folder / "relative.txt"), "new");
}

TEST_F(ReplaceFile, KeepsTheFileWhenWritingFails)
{
#ifdef __unix__
    constexpr rlim_t MAX_SIZE = 1024;
    rlimit limit{};
    ASSERT_EQ(getrlimit(RLIMIT_FSIZE, &limit), 0);
    const rlimit small{ .rlim_cur = MAX_SIZE, .rlim_max = limit.rlim_max };
    ASSERT_NE(std::signal(SIGXFSZ, SIG_IGN), SIG_ERR); // the write fails instead of ending the process
    ASSERT_EQ(setrlimit(RLIMIT_FSIZE, &small), 0);
    const bool written = gfc::core::replaceFile(file, std::string(2 * MAX_SIZE, 'x'));
    setrlimit(RLIMIT_FSIZE, &limit);

    EXPECT_FALSE(written);
    EXPECT_EQ(read(file), "old");
    EXPECT_EQ(entryCount(), 1);
#else
    GTEST_SKIP() << "needs setrlimit";
#endif
}

TEST_F(ReplaceFile, FailsWhereNoFileCanBe)
{
    fs::create_directories(folder / "folder" / "content");

    EXPECT_FALSE(gfc::core::replaceFile(folder / "folder", "new"));
    EXPECT_FALSE(gfc::core::replaceFile(folder / "missing" / "file.txt", "new"));
    EXPECT_FALSE(gfc::core::replaceFile({}, "new"));
    EXPECT_TRUE(fs::is_directory(folder / "folder" / "content"));
    EXPECT_EQ(entryCount(), 2);
}

TEST_F(ReplaceFile, NeverTouchesAnotherTemporaryFile)
{
    std::ofstream{ folder / ".gfc-save-1.tmp" } << "from another save";

    EXPECT_TRUE(gfc::core::replaceFile(file, "new"));

    EXPECT_EQ(read(file), "new");
    EXPECT_EQ(read(folder / ".gfc-save-1.tmp"), "from another save");
}

TEST_F(ReplaceFile, KeepsLinksAndPermissions)
{
#ifdef __unix__
    constexpr fs::perms PRIVATE = fs::perms::owner_read | fs::perms::owner_write;
    fs::permissions(file, PRIVATE);
    const fs::path link = folder / "link.txt";
    fs::create_symlink(file, link);

    EXPECT_TRUE(gfc::core::replaceFile(link, "new"));

    EXPECT_TRUE(fs::is_symlink(link));
    EXPECT_EQ(read(file), "new");
    EXPECT_EQ(fs::status(file).permissions(), PRIVATE);
#else
    GTEST_SKIP() << "needs POSIX permissions";
#endif
}

TEST_F(ReplaceFile, DoesNotReplaceAReadOnlyFile)
{
#ifdef __unix__
    if (::geteuid() == 0)
    {
        GTEST_SKIP() << "root may write every file";
    }
#endif
    fs::permissions(file, fs::perms::owner_read);

    EXPECT_FALSE(gfc::core::replaceFile(file, "new"));

    EXPECT_EQ(read(file), "old");
    EXPECT_EQ(entryCount(), 1);
    fs::permissions(file, fs::perms::owner_all); // Windows deletes no read-only file
}

TEST_F(ReplaceFile, WritesNamesInOtherLanguages)
{
    const fs::path named = folder / "B\u00FChne \u6F14\u51FA" / "Gr\u00F6\u00DFe \u03A9.txt";
    fs::create_directories(named.parent_path());

    EXPECT_TRUE(gfc::core::replaceFile(named, "new"));
    EXPECT_TRUE(gfc::core::replaceFile(named, "newer"));

    EXPECT_EQ(read(named), "newer");
    EXPECT_EQ(fs::path{ named.string() }, named); // as text it is UTF-8 on every system
    EXPECT_TRUE(gfc::core::FileLock::acquire(named).has_value());
}

TEST(FileLock, HasOneOwnerUntilItIsReleased)
{
    const fs::path file = fs::temp_directory_path() / "gfc_file_lock_test.lock";
    std::optional<gfc::core::FileLock> first = gfc::core::FileLock::acquire(file);
    ASSERT_TRUE(first.has_value());
    EXPECT_FALSE(gfc::core::FileLock::acquire(file).has_value());

    std::optional<gfc::core::FileLock> moved{ std::move(first) };
    first.reset(); // the lock moved on, so nothing is released
    EXPECT_FALSE(gfc::core::FileLock::acquire(file).has_value());

    moved.reset();
    std::optional<gfc::core::FileLock> second = gfc::core::FileLock::acquire(file);
    ASSERT_TRUE(second.has_value());

    const fs::path other_file = fs::temp_directory_path() / "gfc_file_lock_test_2.lock";
    std::optional<gfc::core::FileLock> other = gfc::core::FileLock::acquire(other_file);
    ASSERT_TRUE(other.has_value());
    *second = std::move(*other); // takes over the other lock
    other.reset();               // and gives its own one up
    EXPECT_FALSE(gfc::core::FileLock::acquire(other_file).has_value());
    EXPECT_TRUE(gfc::core::FileLock::acquire(file).has_value());

    second.reset();
    fs::remove(file);
    fs::remove(other_file);
}

TEST(FileLock, NeedsAFileThatCanBeOpened)
{
    EXPECT_FALSE(gfc::core::FileLock::acquire(fs::temp_directory_path() / "gfc_missing_folder" / "a.lock").has_value());
}

} // namespace
