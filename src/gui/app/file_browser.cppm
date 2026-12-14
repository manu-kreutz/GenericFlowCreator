module;

#include "gfc/contracts.hpp"

// The logic of the file dialogs, without ImGui so that it is unit-tested: the folder listing (where the
// user is, what is in it, moving between folders) and the chooser on top of it (address bar, path field,
// clicks on entries). Paths are untrusted input (GUI-006): a folder that cannot be read is reported,
// never thrown.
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
        std::filesystem::directory_iterator found{ absolute, error };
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
        return parent != _directory && go(parent);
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

    /// @brief One entry of the listing.
    /// @param[in] index  the index into entries().
    /// @return the entry.
    /// @pre @p index < entries().size().
    [[nodiscard]] const BrowserEntry & entry(std::size_t index) const GFC_PRE(index < _entries.size())
    {
        return _entries.at(index);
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

/// What a file chooser picks.
enum class ChooserMode : std::uint8_t
{
    OPEN, ///< A file or a folder to open.
    SAVE, ///< A file to save to.
};

/// The state of a file dialog: the browsed folder, the address bar and the path field, and what clicks and
/// Enter do with them. The dialog only draws it.
///
/// - Going to a folder shows it in the address bar. To open, the path becomes the folder (a folder with
///   libraries and flows is opened as a whole); to save, the path keeps its file name in the new folder.
/// - A click on a file puts it into the path field; a double click also confirms it.
/// - A click on a folder puts it into the path field (to open only); a double click enters it.
/// - Enter in the address bar goes to the typed folder; a typed file is put into the path and confirmed.
class FileChooser
{
public:
    static constexpr std::string_view DEFAULT_FILE_NAME = "flow.json"; ///< Saved under this name if no name is given.

    /// @brief Creates a chooser.
    /// @param[in] extensions  the file extensions to list, with the dot.
    explicit FileChooser(std::vector<std::string> extensions) :
        _browser(std::move(extensions))
    {}

    /// @brief Starts choosing.
    /// @param[in] mode    open or save.
    /// @param[in] folder  the folder to show first.
    /// @param[in] path    the path to show first (e.g. the flow's file when saving), may be empty.
    void start(ChooserMode mode, const std::filesystem::path & folder, std::string path)
    {
        _mode = mode;
        _path = std::move(path);
        _address = folder.string();
        goTo(folder);
    }

    /// @brief Goes to a folder (see the class).
    /// @param[in] folder  the folder.
    /// @return true if the browser is in @p folder now; otherwise the browser tells why and nothing else changes.
    bool goTo(const std::filesystem::path & folder)
    {
        if (!_browser.go(folder))
        {
            return false;
        }
        _address = _browser.directory().string();
        if (_mode == ChooserMode::OPEN)
        {
            _path = _address;
            return true;
        }
        const std::filesystem::path name = std::filesystem::path{ _path }.filename();
        _path = (_browser.directory() / (name.empty() ? std::filesystem::path{ DEFAULT_FILE_NAME } : name)).string();
        return true;
    }

    /// @brief Goes to the parent folder.
    void up()
    {
        if (_browser.up())
        {
            goTo(_browser.directory());
        }
    }

    /// @brief Handles Enter in the address bar (see the class).
    /// @return true if a typed file is to be opened or saved.
    bool submitAddress()
    {
        const std::filesystem::path typed{ _address };
        std::error_code error;
        if (std::filesystem::is_regular_file(typed, error))
        {
            _path = typed.string();
            return true;
        }
        goTo(typed);
        return false;
    }

    /// @brief Handles a click on an entry of the listing (see the class).
    /// @param[in] index         the index into entries().
    /// @param[in] double_click  whether it was a double click.
    /// @return true if a file is to be opened or saved.
    /// @pre @p index < entries().size().
    bool click(std::size_t index, bool double_click) GFC_PRE(index < browser().entries().size())
    {
        const BrowserEntry entry = _browser.entry(index);
        const std::filesystem::path full = _browser.directory() / entry.name;
        if (!entry.directory)
        {
            _path = full.string();
            return double_click;
        }
        if (double_click)
        {
            goTo(full);
        }
        else if (_mode == ChooserMode::OPEN)
        {
            _path = full.string();
        }
        return false;
    }

    /// @brief Tells whether an entry is the chosen file.
    /// @param[in] index  the index into entries().
    /// @return true if it is a file and the path field names it.
    /// @pre @p index < entries().size().
    [[nodiscard]] bool chosen(std::size_t index) const GFC_PRE(index < browser().entries().size())
    {
        const BrowserEntry & entry = _browser.entry(index);
        return !entry.directory && (_browser.directory() / entry.name).string() == _path;
    }

    /// @brief The browsed folder and its listing.
    /// @return the browser.
    [[nodiscard]] const FileBrowser & browser() const noexcept
    {
        return _browser;
    }

    /// @brief What the chooser picks.
    /// @return open or save.
    [[nodiscard]] ChooserMode mode() const noexcept
    {
        return _mode;
    }

    /// @brief The text of the address bar, for editing.
    /// @return the text.
    [[nodiscard]] std::string & address() noexcept
    {
        return _address;
    }

    /// @brief The text of the path field, for editing.
    /// @return the text.
    [[nodiscard]] std::string & path() noexcept
    {
        return _path;
    }

private:
    ChooserMode _mode{ ChooserMode::OPEN }; ///< What is chosen.
    FileBrowser _browser;                   ///< The browsed folder.
    std::string _address;                   ///< The text of the address bar.
    std::string _path;                      ///< The text of the path field.
};

} // namespace gfc::gui
