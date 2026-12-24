module;

// Locking files is not part of the `std` module.
#ifdef _WIN32
#    include <fcntl.h>
#    include <io.h>
#    include <share.h>
#    include <sys/stat.h>
#else
#    include <fcntl.h>
#    include <sys/file.h>
#    include <unistd.h>
#endif

export module gfc.core:files;

import std;

namespace gfc::core::detail {

/// Most names tried for a temporary file; more than one is only needed if earlier ones were left behind.
inline constexpr int MAX_TEMPORARY_NAMES = 100;

/// @brief Creates a new, empty file and opens it. An existing file is not opened.
/// @param[in] path     the file to create.
/// @param[out] stream  writes to the new file; not open if the file exists or cannot be created.
void openNewFile(const std::filesystem::path & path, std::ofstream & stream)
{
#ifdef _WIN32
    // libstdc++ refuses `noreplace` for the wide file names of Windows, so the file is created before it is opened.
    int descriptor = -1;
    if (::_wsopen_s(&descriptor, path.c_str(), _O_CREAT | _O_EXCL | _O_WRONLY, _SH_DENYNO, _S_IREAD | _S_IWRITE) != 0)
    {
        return;
    }
    ::_close(descriptor);
    stream.open(path, std::ios::binary);
#else
    stream.open(path, std::ios::binary | std::ios::noreplace);
#endif
}

/// @brief Creates a new, empty file in a folder and opens it. Existing files are never opened or changed.
/// @param[in] folder   the folder; empty for the working directory.
/// @param[out] stream  writes to the new file.
/// @return the path of the file, or std::nullopt if none can be created there.
[[nodiscard]] std::optional<std::filesystem::path> openTemporaryFile(const std::filesystem::path & folder, std::ofstream & stream)
{
    for (const int number : std::views::iota(1, MAX_TEMPORARY_NAMES + 1))
    {
        std::filesystem::path path = folder / std::format(".gfc-save-{}.tmp", number);
        openNewFile(path, stream);
        if (stream.is_open())
        {
            return path;
        }
    }
    return std::nullopt;
}

/// @brief Tells whether an existing file may be written, without changing it.
/// @param[in] path  the file.
/// @return false for a read-only file and for a folder.
[[nodiscard]] bool isWritable(const std::filesystem::path & path)
{
    const std::ofstream stream{ path, std::ios::binary | std::ios::app };
    return stream.is_open();
}

} // namespace gfc::core::detail

export namespace gfc::core {

/// @brief Writes a file completely or not at all: the content goes into a temporary file in the same
/// folder, which then replaces the file. If anything fails (disk full, no permission), an existing file
/// keeps its old content. A symbolic link stays a link and its file is replaced; an existing file keeps
/// its permissions, and one that is read-only is not replaced.
/// @param[in] path     the file to create or replace.
/// @param[in] content  the new content.
/// @return true if the file has the new content, false if it is unchanged.
[[nodiscard]] bool replaceFile(const std::filesystem::path & path, std::string_view content)
{
    std::error_code error;
    const std::filesystem::path target = std::filesystem::weakly_canonical(path, error);
    const bool exists = std::filesystem::exists(target, error);
    if (exists && !detail::isWritable(target)) // renaming would replace a read-only file, too
    {
        return false;
    }
    std::ofstream stream;
    const auto temporary = detail::openTemporaryFile(target.parent_path(), stream);
    if (!temporary.has_value())
    {
        return false;
    }
    if (exists)
    {
        std::filesystem::permissions(*temporary, std::filesystem::status(target, error).permissions(), error);
    }
    stream << content;
    stream.close();
    if (stream.good())
    {
        std::filesystem::rename(*temporary, target, error);
        if (!error)
        {
            return true;
        }
    }
    std::filesystem::remove(*temporary, error);
    return false;
}

/// An exclusive lock on a file, so that of several running programs only one uses what belongs to it. The
/// operating system releases the lock when the program ends, also when it crashes; the file itself stays.
class FileLock
{
public:
    /// @brief Locks a file, which is created if it does not exist. Does not wait.
    /// @param[in] path  the file; use one that serves only as the lock, as replacing it would lose the lock.
    /// @return the lock, or std::nullopt if another lock holds the file or it cannot be opened.
    [[nodiscard]] static std::optional<FileLock> acquire(const std::filesystem::path & path)
    {
#ifdef _WIN32
        int descriptor = NO_FILE;
        // Opening without sharing is the lock.
        if (::_wsopen_s(&descriptor, path.c_str(), _O_CREAT | _O_RDWR | _O_NOINHERIT, _SH_DENYRW, _S_IREAD | _S_IWRITE) != 0)
        {
            return std::nullopt;
        }
        return FileLock{ descriptor };
#else
        constexpr int OWNER_ONLY = 0600;
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg, hicpp-vararg): the POSIX interface
        const int descriptor = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, OWNER_ONLY);
        if (descriptor == NO_FILE)
        {
            return std::nullopt;
        }
        FileLock lock{ descriptor };
        if (::flock(descriptor, LOCK_EX | LOCK_NB) != 0)
        {
            return std::nullopt;
        }
        return lock;
#endif
    }

    FileLock(const FileLock &) = delete ("a lock has one owner");
    FileLock & operator=(const FileLock &) = delete ("a lock has one owner");

    /// @brief Takes over a lock.
    /// @param[in,out] other  the lock; holds nothing afterwards.
    FileLock(FileLock && other) noexcept :
        _descriptor(std::exchange(other._descriptor, NO_FILE))
    {}

    /// @brief Takes over a lock; the one held before is released.
    /// @param[in,out] other  the lock; receives the one held before and releases it when destroyed.
    /// @return this lock.
    FileLock & operator=(FileLock && other) noexcept
    {
        std::swap(_descriptor, other._descriptor);
        return *this;
    }

    /// @brief Releases the lock.
    ~FileLock()
    {
        if (_descriptor != NO_FILE)
        {
#ifdef _WIN32
            ::_close(_descriptor);
#else
            ::close(_descriptor);
#endif
        }
    }

private:
    static constexpr int NO_FILE = -1; ///< The descriptor of no file.

    /// @brief Owns an open file.
    /// @param[in] descriptor  its descriptor.
    explicit FileLock(int descriptor) noexcept :
        _descriptor(descriptor)
    {}

    int _descriptor; ///< The locked file.
};

} // namespace gfc::core
