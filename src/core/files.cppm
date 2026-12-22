export module gfc.core:files;

import std;

namespace gfc::core::detail {

/// Most names tried for a temporary file; more than one is only needed if earlier ones were left behind.
inline constexpr int MAX_TEMPORARY_NAMES = 100;

/// A new file that is open for writing.
struct TemporaryFile
{
    std::filesystem::path path; ///< The file.
    std::ofstream stream;       ///< Writes to it.
};

/// @brief Creates a new, empty file in a folder. Existing files are never opened or changed.
/// @param[in] folder  the folder; empty for the working directory.
/// @return the file, or std::nullopt if none can be created there.
[[nodiscard]] std::optional<TemporaryFile> createTemporaryFile(const std::filesystem::path & folder)
{
    for (const int number : std::views::iota(1, MAX_TEMPORARY_NAMES + 1))
    {
        std::filesystem::path path = folder / std::format(".gfc-save-{}.tmp", number);
        std::ofstream stream{ path, std::ios::binary | std::ios::noreplace };
        if (stream.is_open())
        {
            return TemporaryFile{ .path = std::move(path), .stream = std::move(stream) };
        }
    }
    return std::nullopt;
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
    // Renaming would replace a read-only file; opening it to append tells whether it may be written.
    if (exists && !std::ofstream{ target, std::ios::binary | std::ios::app }.is_open())
    {
        return false;
    }
    auto temporary = detail::createTemporaryFile(target.parent_path());
    if (!temporary.has_value())
    {
        return false;
    }
    if (exists)
    {
        std::filesystem::permissions(temporary->path, std::filesystem::status(target, error).permissions(), error);
    }
    temporary->stream << content;
    temporary->stream.close();
    if (temporary->stream.good())
    {
        std::filesystem::rename(temporary->path, target, error);
        if (!error)
        {
            return true;
        }
    }
    std::filesystem::remove(temporary->path, error);
    return false;
}

} // namespace gfc::core
