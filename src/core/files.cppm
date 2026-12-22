export module gfc.core:files;

import std;

namespace gfc::core::detail {

/// Most names tried for a temporary file; more than one is only needed if earlier ones were left behind.
inline constexpr int MAX_TEMPORARY_NAMES = 100;

/// @brief Creates a new, empty file in a folder and opens it. Existing files are never opened or changed.
/// @param[in] folder   the folder; empty for the working directory.
/// @param[out] stream  writes to the new file.
/// @return the path of the file, or std::nullopt if none can be created there.
[[nodiscard]] std::optional<std::filesystem::path> openTemporaryFile(const std::filesystem::path & folder, std::ofstream & stream)
{
    for (const int number : std::views::iota(1, MAX_TEMPORARY_NAMES + 1))
    {
        std::filesystem::path path = folder / std::format(".gfc-save-{}.tmp", number);
        stream.open(path, std::ios::binary | std::ios::noreplace);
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

} // namespace gfc::core
