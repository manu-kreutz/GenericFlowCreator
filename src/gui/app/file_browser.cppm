// The folder listing of the file dialogs: where the user is, what is in it, and moving between folders.
// Only std::filesystem, so it is unit-tested without ImGui. Paths are untrusted input (GUI-006): a folder
// that cannot be read is reported, never thrown.
export module gfc.gui.app:file_browser;

import std;

export namespace gfc::gui {

/// One entry of a folder listing.
struct BrowserEntry
{
    std::string name; ///< The file or folder name.
    bool directory{}; ///< Whether it is a folder.

    /// @brief Compares the entries.
    /// @return true if both entries are equal.
    [[nodiscard]] bool operator==(const BrowserEntry &) const = default;
};

/// @brief Compares two names without regard to ASCII letter case.
/// @param[in] left   a name.
/// @param[in] right  another name.
/// @return true if @p left sorts before @p right.
[[nodiscard]] bool lessIgnoringCase(std::string_view left, std::string_view right)
{
    const auto lower = [](char letter)
    {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(letter)));
    };
    return std::ranges::lexicographical_compare(left, right, std::less{}, lower, lower);
}

/// A folder and its listing: the sub-folders and the files of the supported formats, folders first,
/// each by name ignoring case. Hidden entries (names starting with a dot) are left out.
class FileBrowser
{
public:
    /// @brief Creates a browser that lists nothing until it goes to a folder.
    /// @param[in] extensions  the file extensions to list, with the dot (e.g. ".json").
    explicit FileBrowser(std::vector<std::string> extensions) :
        _extensions(std::move(extensions))
    {}

    /// @brief Goes to a folder and lists it. A folder that does not exist or cannot be read leaves the
    /// browser where it was and sets the error.
    /// @param[in] directory  the folder (absolute or relative to the working directory).
    /// @return true if the browser is in @p directory now.
    bool go(const std::filesystem::path & directory)
    {
        std::error_code error;
        const std::filesystem::path absolute = std::filesystem::weakly_canonical(std::filesystem::absolute(directory, error), error);
        if (error || !std::filesystem::is_directory(absolute, error))
        {
            _error = std::format("Not a folder: {}", directory.string());
            return false;
        }
        std::vector<BrowserEntry> entries;
        std::filesystem::directory_iterator found{ absolute, std::filesystem::directory_options::skip_permission_denied, error };
        for (; !error && found != std::filesystem::directory_iterator{}; found.increment(error))
        {
            if (auto entry = entryOf(*found); entry.has_value())
            {
                entries.push_back(*std::move(entry));
            }
        }
        if (error)
        {
            _error = std::format("Cannot read {}: {}", absolute.string(), error.message());
            return false;
        }
        const auto order = [](const BrowserEntry & left, const BrowserEntry & right)
        {
            if (left.directory != right.directory)
            {
                return left.directory; // folders first
            }
            return lessIgnoringCase(left.name, right.name);
        };
        std::ranges::sort(entries, order);
        _directory = absolute;
        _entries = std::move(entries);
        _error.reset();
        return true;
    }

    /// @brief Goes to the parent folder (nothing happens at the root).
    /// @return true if the browser moved.
    bool up()
    {
        const std::filesystem::path parent = _directory.parent_path();
        return parent != _directory && !parent.empty() && go(parent);
    }

    /// @brief Lists the current folder again (e.g. after files were saved).
    void refresh()
    {
        if (!_directory.empty())
        {
            go(_directory);
        }
    }

    /// @brief The current folder.
    /// @return its absolute path; empty before the first go().
    [[nodiscard]] const std::filesystem::path & directory() const noexcept
    {
        return _directory;
    }

    /// @brief The listing of the current folder.
    /// @return folders first, then files, each by name.
    [[nodiscard]] std::span<const BrowserEntry> entries() const noexcept
    {
        return _entries;
    }

    /// @brief Why the last go() failed.
    /// @return the message, or std::nullopt if it succeeded.
    [[nodiscard]] const std::optional<std::string> & error() const noexcept
    {
        return _error;
    }

private:
    /// @brief The listing entry of a folder entry.
    /// @param[in] entry  the folder entry.
    /// @return the entry, or std::nullopt for hidden entries and files of other formats.
    [[nodiscard]] std::optional<BrowserEntry> entryOf(const std::filesystem::directory_entry & entry) const
    {
        std::string name = entry.path().filename().string();
        if (name.starts_with('.'))
        {
            return std::nullopt;
        }
        std::error_code error;
        if (entry.is_directory(error))
        {
            return BrowserEntry{ .name = std::move(name), .directory = true };
        }
        const bool supported = std::ranges::contains(_extensions, entry.path().extension().string());
        if (!supported || !entry.is_regular_file(error))
        {
            return std::nullopt;
        }
        return BrowserEntry{ .name = std::move(name), .directory = false };
    }

    std::vector<std::string> _extensions; ///< The listed file extensions, with the dot.
    std::filesystem::path _directory;     ///< The current folder (absolute).
    std::vector<BrowserEntry> _entries;   ///< Its listing.
    std::optional<std::string> _error;    ///< Why the last go() failed.
};

} // namespace gfc::gui
