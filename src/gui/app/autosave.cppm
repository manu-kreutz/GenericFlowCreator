module;

#include "gfc/contracts.hpp"

// Unsaved changes survive a crash (GUI-010): while the user works they are stored in a recovery file in the
// configuration folder, never in the user's own files. The file is removed when nothing is unsaved any more or
// the user quits; one that is still there at the next start holds changes that were lost, and the user is asked
// what to do with them. This partition uses no GUI library, so all of it is tested without a window.
export module gfc.gui.app:autosave;

import std;
import gfc.app;
import gfc.core;
import gfc.data;
import gfc.editor;
import gfc.ui;

export namespace gfc::gui {

/// The recovery file of this running instance. Several instances never share one: each holds the lock of its
/// own, which the operating system releases even after a crash.
class RecoveryFile
{
public:
    static constexpr int MAX_INSTANCES = 16; ///< Most instances with a recovery file at the same time.

    /// @brief Claims a recovery file that no running instance uses, first of all one with changes left behind.
    /// @param[in] folder   the folder of the recovery files; created if needed.
    /// @param[in] formats  the supported file formats.
    /// @return the file, or std::nullopt if none can be used (e.g. the folder cannot be written).
    [[nodiscard]] static std::optional<RecoveryFile> claim(const std::filesystem::path & folder, const data::FormatSet & formats)
    {
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        std::vector<std::filesystem::path> files;
        for (const int number : std::views::iota(1, MAX_INSTANCES + 1))
        {
            files.push_back(folder / std::format("recovery-{}.json", number));
        }
        const auto left_behind = [&error](const std::filesystem::path & file)
        {
            return std::filesystem::exists(file, error);
        };
        std::ranges::stable_partition(files, left_behind);
        for (const std::filesystem::path & file : files)
        {
            if (auto claimed = lock(file, formats); claimed.has_value())
            {
                return claimed;
            }
        }
        return std::nullopt;
    }

    /// @brief The file.
    /// @return its path; it exists only while something is stored.
    [[nodiscard]] const std::filesystem::path & path() const noexcept
    {
        return _path;
    }

    /// @brief Tells whether changes are stored.
    /// @return true if the file exists.
    [[nodiscard]] bool exists() const
    {
        std::error_code error;
        return std::filesystem::exists(_path, error);
    }

    /// @brief Reads the stored changes.
    /// @return the changes, or why they cannot be read.
    [[nodiscard]] std::expected<editor::Recovery, std::string> read() const
    {
        const auto decode = [this](const app::Document & document) -> std::expected<editor::Recovery, std::string>
        {
            auto recovery = editor::decodeRecovery(document.content);
            if (!recovery.has_value())
            {
                return std::unexpected{ std::format("{}: not a recovery file of this version", _path.string()) };
            }
            return std::move(*recovery);
        };
        return app::readDocument(_path, _formats).transform_error(core::format).and_then(decode);
    }

    /// @brief Stores changes, replacing the ones stored before.
    /// @param[in] recovery  the changes.
    /// @return true if they were stored.
    [[nodiscard]] bool write(const editor::Recovery & recovery) const
    {
        const auto format = _formats.forPath(_path);
        return format.has_value() && core::replaceFile(_path, format->write(editor::encodeRecovery(recovery)));
    }

    /// @brief Removes the stored changes.
    void remove() const
    {
        std::error_code error;
        std::filesystem::remove(_path, error);
    }

    /// @brief Moves the stored changes to another name, where no instance overwrites them.
    /// @return the new path; the old one if moving failed.
    [[nodiscard]] std::filesystem::path setAside() const
    {
        const auto now = std::chrono::system_clock::now().time_since_epoch();
        const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
        std::filesystem::path kept = _path.parent_path() / std::format("kept-{}.json", stamp);
        std::error_code error;
        std::filesystem::rename(_path, kept, error);
        if (error)
        {
            return _path;
        }
        return kept;
    }

private:
    /// @brief Creates the recovery file of the instance that holds its lock.
    /// @param[in] path     the file.
    /// @param[in] held     the lock.
    /// @param[in] formats  the supported file formats.
    RecoveryFile(std::filesystem::path path, core::FileLock held, data::FormatSet formats) :
        _path(std::move(path)),
        _lock(std::move(held)),
        _formats(std::move(formats))
    {}

    /// @brief Claims one recovery file.
    /// @param[in] file     the file.
    /// @param[in] formats  the supported file formats.
    /// @return the file, or std::nullopt if another instance uses it.
    [[nodiscard]] static std::optional<RecoveryFile> lock(const std::filesystem::path & file, const data::FormatSet & formats)
    {
        std::filesystem::path lock_file = file;
        lock_file.replace_extension(".lock"); // a file of its own: replacing the recovery file would lose the lock
        auto held = core::FileLock::acquire(lock_file);
        if (!held.has_value())
        {
            return std::nullopt;
        }
        return RecoveryFile{ file, std::move(*held), formats };
    }

    std::filesystem::path _path; ///< The recovery file.
    core::FileLock _lock;        ///< Keeps other instances away from it.
    data::FormatSet _formats;    ///< The supported file formats.
};

/// Whether the application ends as the user wanted.
enum class Ending : std::uint8_t
{
    CONFIRMED,  ///< The user quit and saved or gave up the unsaved changes.
    UNEXPECTED, ///< Something else ended it, e.g. an error of the graphics driver.
};

/// What became of the unsaved changes when they were to be stored.
enum class StoreResult : std::uint8_t
{
    NOTHING_UNSAVED, ///< There are none.
    STORED,          ///< They are in the recovery file.
    FAILED,          ///< They could not be stored: there is no recovery file, or it cannot be written.
};

/// @brief Completes the reason for an unexpected end by what the user wants to know next: what became of the
/// unsaved changes.
/// @param[in] reason   why the application ends.
/// @param[in] changes  what became of the unsaved changes.
/// @return the message as plain text.
[[nodiscard]] std::string unexpectedEndMessage(std::string_view reason, StoreResult changes)
{
    switch (changes)
    {
    case StoreResult::STORED:
        return std::format("{}\n\nYour unsaved changes are stored. The next start offers to restore them.", reason);
    case StoreResult::FAILED:
        return std::format("{}\n\nYour unsaved changes could not be stored.", reason);
    case StoreResult::NOTHING_UNSAVED:
        break;
    }
    return std::string{ reason };
}

/// Stores the unsaved changes of a session from time to time and offers the ones a crash left behind.
class Autosave
{
public:
    static constexpr std::chrono::seconds DELAY{ 10 }; ///< Longest time between an edit and storing it.

    /// @brief Stores nothing.
    Autosave() = default;

    /// @brief Uses a recovery file and reads what a crash left in it. One that cannot be read is set aside.
    /// @param[in] file  the recovery file; std::nullopt: nothing is stored.
    explicit Autosave(std::optional<RecoveryFile> file) :
        _file(std::move(file))
    {
        if (!_file.has_value() || !_file->exists())
        {
            return;
        }
        auto left = _file->read();
        if (!left.has_value())
        {
            log::warn("recovery: {}; kept as {}", left.error(), _file->setAside().string());
            return;
        }
        _found = std::move(*left);
    }

    /// @brief The changes a crash left behind, while they wait for the user's decision.
    /// @return the changes, or std::nullopt if nothing waits.
    [[nodiscard]] const std::optional<editor::Recovery> & found() const noexcept
    {
        return _found;
    }

    /// @brief Restores the changes that were found. If not all of them can be restored, their file is kept.
    /// @param[in,out] session  the session; its document is replaced.
    /// @pre changes were found.
    void restore(editor::Session & session) GFC_PRE(found().has_value())
    {
        const editor::Recovery recovery = *std::exchange(_found, std::nullopt);
        if (!session.restore(recovery))
        {
            log::warn("recovery: not everything could be restored; kept as {}", _file->setAside().string());
        }
    }

    /// @brief Gives up the changes that were found.
    /// @pre changes were found.
    void discard() GFC_PRE(found().has_value())
    {
        _found.reset();
        _file->remove();
    }

    /// @brief Stores the unsaved changes when it is time to, and removes them when nothing is unsaved. To be
    /// called in every frame. Does nothing while found changes wait for the user's decision.
    /// @param[in] session  the session.
    /// @param[in] now      the time.
    /// @return when to call it again although nothing happens.
    [[nodiscard]] ui::FrameWait update(const editor::Session & session, ui::FrameClock::time_point now)
    {
        if (!_file.has_value() || _found.has_value())
        {
            return std::nullopt;
        }
        const editor::Document & document = session.document();
        if (!document.hasUnsavedChanges())
        {
            forget();
            return std::nullopt;
        }
        if (_stored == document.revision())
        {
            return std::nullopt;
        }
        if (!_due.has_value())
        {
            _due = now + DELAY;
        }
        if (now < *_due)
        {
            return *_due - now;
        }
        static_cast<void>(store(document));
        return std::nullopt;
    }

    /// @brief Stores the unsaved changes at once, because the application may end soon.
    /// @param[in] session  the session.
    /// @return what became of them.
    [[nodiscard]] StoreResult storeNow(const editor::Session & session)
    {
        const editor::Document & document = session.document();
        if (!document.hasUnsavedChanges())
        {
            return StoreResult::NOTHING_UNSAVED;
        }
        const bool usable = _file.has_value() && !_found.has_value(); // found changes are never overwritten
        return usable && store(document) ? StoreResult::STORED : StoreResult::FAILED;
    }

    /// @brief Ends the session: removes the stored changes, or stores the latest ones if the application did not
    /// end as the user wanted. Found changes without a decision stay for the next start.
    /// @param[in] session  the session.
    /// @param[in] ending   how the application ends.
    void end(const editor::Session & session, Ending ending)
    {
        if (!_file.has_value() || _found.has_value())
        {
            return;
        }
        if (ending == Ending::UNEXPECTED && storeNow(session) != StoreResult::NOTHING_UNSAVED)
        {
            return;
        }
        _file->remove();
    }

private:
    /// @brief Removes the stored changes, because nothing is unsaved.
    void forget()
    {
        _due.reset();
        if (_file->exists())
        {
            _file->remove();
        }
        _stored.reset();
    }

    /// @brief Stores the unsaved changes. If that fails, it is tried again after the next change.
    /// @param[in] document  the document.
    /// @return true if they were stored.
    [[nodiscard]] bool store(const editor::Document & document)
    {
        _due.reset();
        _stored = document.revision();
        const bool written = _file->write(document.unsavedChanges());
        if (!written)
        {
            log::warn("recovery: cannot write {}", _file->path().string());
        }
        return written;
    }

    std::optional<RecoveryFile> _file;              ///< Where the changes are stored.
    std::optional<editor::Recovery> _found;         ///< Changes left behind by a crash, waiting for a decision.
    std::optional<std::size_t> _stored;             ///< Revision of the document that was stored last.
    std::optional<ui::FrameClock::time_point> _due; ///< When the changes made since then are stored.
};

} // namespace gfc::gui
