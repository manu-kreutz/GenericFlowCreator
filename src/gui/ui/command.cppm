module;

#include "gfc/contracts.hpp"

// Commands: what a user can do, with a label, a place in the menus and a keyboard shortcut (ARC-004,
// ARC-007). A command's behaviour is any value type with `enabled` and `run` (the CommandAction concept);
// the registry keeps them type-erased, so menus, context menus, shortcuts and the settings are built from
// one table, and a front-end adds a command by registering it - no switch over all commands exists.
// Shortcuts use GFC's own key names, so no UI library leaks into the commands and they can be stored.
export module gfc.ui:command;

import std;
import gfc.core;

export namespace gfc::ui {

// --- Keys and shortcuts ---------------------------------------------------------------------------

/// The keys a shortcut can use, independent of any UI library.
enum class Key : std::uint8_t
{
    A,
    B,
    C,
    D,
    E,
    F,
    G,
    H,
    I,
    J,
    K,
    L,
    M,
    N,
    O,
    P,
    Q,
    R,
    S,
    T,
    U,
    V,
    W,
    X,
    Y,
    Z,
    DIGIT_0,
    DIGIT_1,
    DIGIT_2,
    DIGIT_3,
    DIGIT_4,
    DIGIT_5,
    DIGIT_6,
    DIGIT_7,
    DIGIT_8,
    DIGIT_9,
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
    ESCAPE,
    ENTER,
    TAB,
    SPACE,
    BACKSPACE,
    DEL, ///< The Delete key (not DELETE, which is a macro on Windows).
    INSERT,
    HOME,
    END,
    PAGE_UP,
    PAGE_DOWN,
    LEFT,
    RIGHT,
    UP,
    DOWN,
    PLUS,
    MINUS,
};

/// Number of Key values.
inline constexpr std::size_t KEY_COUNT = static_cast<std::size_t>(Key::MINUS) + 1;

/// The names of the keys, in Key order, as shown in menus and written in settings.
inline constexpr std::array<std::string_view, KEY_COUNT> KEY_NAMES{
    "A",         "B",      "C",      "D",    "E",   "F",      "G",        "H",    "I",     "J",   "K",     "L",    "M",
    "N",         "O",      "P",      "Q",    "R",   "S",      "T",        "U",    "V",     "W",   "X",     "Y",    "Z",
    "0",         "1",      "2",      "3",    "4",   "5",      "6",        "7",    "8",     "9",   "F1",    "F2",   "F3",
    "F4",        "F5",     "F6",     "F7",   "F8",  "F9",     "F10",      "F11",  "F12",   "Esc", "Enter", "Tab",  "Space",
    "Backspace", "Delete", "Insert", "Home", "End", "PageUp", "PageDown", "Left", "Right", "Up",  "Down",  "Plus", "Minus",
};

/// @brief Names a key.
/// @param[in] key  the key.
/// @return its name, e.g. "F5" or "Delete".
[[nodiscard]] constexpr std::string_view toString(Key key) noexcept
{
    return KEY_NAMES.at(static_cast<std::size_t>(key));
}

/// The modifier keys held with a shortcut's key.
struct Modifiers
{
    bool ctrl{};  ///< Ctrl (Cmd on macOS).
    bool shift{}; ///< Shift.
    bool alt{};   ///< Alt (Option on macOS).

    /// @brief Compares all modifiers.
    /// @return true if both are equal.
    [[nodiscard]] constexpr bool operator==(const Modifiers &) const = default;
};

/// A key with modifiers, e.g. Ctrl+Shift+Z.
struct Shortcut
{
    Key key{};           ///< The key.
    Modifiers modifiers; ///< The modifiers held with it.

    /// @brief Compares key and modifiers.
    /// @return true if both shortcuts are pressed the same way.
    [[nodiscard]] constexpr bool operator==(const Shortcut &) const = default;
};

/// @brief Writes a shortcut as shown in menus and stored in settings: modifiers in the order Ctrl, Shift,
/// Alt, then the key, joined by '+'.
/// @param[in] shortcut  the shortcut.
/// @return e.g. "Ctrl+Shift+Z".
[[nodiscard]] std::string toString(const Shortcut & shortcut)
{
    std::string text;
    const auto add = [&text](std::string_view part)
    {
        text += part;
        text += '+';
    };
    if (shortcut.modifiers.ctrl)
    {
        add("Ctrl");
    }
    if (shortcut.modifiers.shift)
    {
        add("Shift");
    }
    if (shortcut.modifiers.alt)
    {
        add("Alt");
    }
    text += toString(shortcut.key);
    return text;
}

namespace detail {

/// @brief Compares two names without regard to ASCII case.
/// @param[in] lhs  the first name.
/// @param[in] rhs  the second name.
/// @return true if both are equal apart from case.
[[nodiscard]] constexpr bool equalIgnoringCase(std::string_view lhs, std::string_view rhs) noexcept
{
    const auto lower = [](char character)
    {
        return character >= 'A' && character <= 'Z' ? static_cast<char>(character - 'A' + 'a') : character;
    };
    return std::ranges::equal(lhs, rhs, {}, lower, lower);
}

/// @brief Finds a key by its name.
/// @param[in] name  the name, in any case.
/// @return the key, or std::nullopt if no key has this name.
[[nodiscard]] constexpr std::optional<Key> keyNamed(std::string_view name) noexcept
{
    const auto named = [name](std::string_view key_name)
    {
        return equalIgnoringCase(key_name, name);
    };
    const auto found = std::ranges::find_if(KEY_NAMES, named);
    if (found == KEY_NAMES.end())
    {
        return std::nullopt;
    }
    return static_cast<Key>(found - KEY_NAMES.begin());
}

/// @brief Sets the modifier a name stands for.
/// @param[in]     name       the name: Ctrl, Shift or Alt, in any case.
/// @param[in,out] modifiers  the modifiers so far.
/// @return true if @p name is a modifier that was not given before.
[[nodiscard]] constexpr bool addModifier(std::string_view name, Modifiers & modifiers) noexcept
{
    const auto take = [](bool & modifier)
    {
        return !std::exchange(modifier, true);
    };
    if (equalIgnoringCase(name, "Ctrl"))
    {
        return take(modifiers.ctrl);
    }
    if (equalIgnoringCase(name, "Shift"))
    {
        return take(modifiers.shift);
    }
    if (equalIgnoringCase(name, "Alt"))
    {
        return take(modifiers.alt);
    }
    return false;
}

/// The two parts of a shortcut text: the modifiers and the key.
struct ShortcutText
{
    std::string_view modifiers; ///< "Ctrl+Shift" in "Ctrl+Shift+Z"; empty without modifiers.
    std::string_view key;       ///< "Z" in "Ctrl+Shift+Z".
};

/// @brief Splits a shortcut text at its last '+'. A '+' that is the key itself ("+", "Ctrl++") becomes
/// the key "Plus".
/// @param[in] text  the shortcut text.
/// @return the modifier and key parts.
[[nodiscard]] constexpr ShortcutText splitShortcut(std::string_view text) noexcept
{
    constexpr std::string_view PLUS_KEY = "Plus";
    constexpr std::string_view SEPARATOR_AND_PLUS = "++";
    if (text == "+")
    {
        return { .modifiers = {}, .key = PLUS_KEY };
    }
    if (text.ends_with(SEPARATOR_AND_PLUS))
    {
        return { .modifiers = text.substr(0, text.size() - SEPARATOR_AND_PLUS.size()), .key = PLUS_KEY };
    }
    const std::size_t separator = text.rfind('+');
    if (separator == std::string_view::npos)
    {
        return { .modifiers = {}, .key = text };
    }
    return { .modifiers = text.substr(0, separator), .key = text.substr(separator + 1) };
}

/// @brief Reads the modifier part of a shortcut text.
/// @param[in] text  e.g. "Ctrl+Shift"; empty for none.
/// @return the modifiers, or why the text names no modifiers.
[[nodiscard]] std::expected<Modifiers, std::string> parseModifiers(std::string_view text)
{
    Modifiers modifiers;
    if (text.empty())
    {
        return modifiers;
    }
    for (const auto part : text | std::views::split('+'))
    {
        const std::string_view name{ part.begin(), part.end() };
        if (!detail::addModifier(name, modifiers))
        {
            return std::unexpected{ std::format("'{}' is not a modifier (Ctrl, Shift, Alt) or is given twice", name) };
        }
    }
    return modifiers;
}

} // namespace detail

/// @brief Reads a shortcut such as "Ctrl+Shift+Z" or "f5": modifiers in any order and case, then one key.
/// The text is untrusted (it comes from settings files and text fields, GUI-006).
/// @param[in] text  the shortcut text.
/// @return the shortcut, or why the text is not one.
[[nodiscard]] std::expected<Shortcut, std::string> parseShortcut(std::string_view text)
{
    constexpr std::size_t MAX_LENGTH = 64; // far longer than any valid shortcut; keeps messages short
    if (text.empty() || text.size() > MAX_LENGTH || !core::isUtf8(text))
    {
        return std::unexpected{ std::string{ "a shortcut is a key with optional modifiers, e.g. Ctrl+Shift+Z" } };
    }
    const detail::ShortcutText parts = detail::splitShortcut(text);
    const std::optional<Key> key = detail::keyNamed(parts.key);
    if (!key.has_value())
    {
        return std::unexpected{ std::format("'{}' is not a key", parts.key) };
    }
    const auto to_shortcut = [&key](Modifiers modifiers)
    {
        return Shortcut{ .key = *key, .modifiers = modifiers };
    };
    return detail::parseModifiers(parts.modifiers).transform(to_shortcut);
}

// --- Commands -------------------------------------------------------------------------------------

/// Tag of CommandId.
struct CommandIdTag
{};

/// The stable name of a command, e.g. "edit.undo"; used in settings, so it never changes once released.
using CommandId = core::StrongType<std::string, CommandIdTag>;

/// How a command is presented.
struct CommandInfo
{
    CommandId id;                     ///< Stable name.
    std::string label;                ///< Menu label, e.g. "Undo".
    std::string menu;                 ///< Main menu it appears in, e.g. "Edit"; empty: in no main menu.
    std::string group;                ///< Section within the menu; a separator goes between sections.
    std::optional<Shortcut> shortcut; ///< Default shortcut.
};

/// What a command does on a target (e.g. the editor workbench): `bool enabled(const Target &) const` and
/// `void run(Target &) const`. Optionally `bool checked(const Target &) const` for commands shown as a
/// check mark (toggles). Actions are copyable values; parameters are their members.
/// @tparam A       the action type.
/// @tparam Target  what the command works on.
template<typename A, typename Target>
concept CommandAction = std::copy_constructible<A> && requires(const A & action, const Target & observed, Target & target) {
    { action.enabled(observed) } -> std::same_as<bool>;
    { action.run(target) } -> std::same_as<void>;
};

/// An action that shows a check mark: `bool checked(const Target &) const`.
/// @tparam A       the action type.
/// @tparam Target  what the command works on.
template<typename A, typename Target>
concept Checkable = requires(const A & action, const Target & observed) {
    { action.checked(observed) } -> std::same_as<bool>;
};

/// A command for a target: its presentation and its action of any type. A copyable value; copies share
/// the immutable action.
/// @tparam Target  what the command works on.
template<typename Target>
class Command
{
public:
    /// @brief Creates a command.
    /// @tparam A  the action type.
    /// @param[in] info    presentation.
    /// @param[in] action  behaviour.
    template<CommandAction<Target> A>
    Command(CommandInfo info, A action) :
        _info(std::move(info)),
        _action(std::make_shared<const Holder<A>>(std::move(action)))
    {}

    /// @brief The presentation.
    /// @return label, menu and default shortcut.
    [[nodiscard]] const CommandInfo & info() const noexcept
    {
        return _info;
    }

    /// @brief Tells whether the command can run now (menus grey it out otherwise).
    /// @param[in] target  the target.
    /// @return true if run() may be called.
    [[nodiscard]] bool enabled(const Target & target) const
    {
        return _action->enabled(target);
    }

    /// @brief Tells whether a toggle is on.
    /// @param[in] target  the target.
    /// @return the state of a toggle, or std::nullopt for an ordinary command.
    [[nodiscard]] std::optional<bool> checked(const Target & target) const
    {
        return _action->checked(target);
    }

    /// @brief Runs the command.
    /// @param[in,out] target  the target.
    /// @pre the command is enabled.
    void run(Target & target) const
    {
        GFC_ASSERT(enabled(target)); // precondition; GFC_PRE is not checked in templates (gfc/contracts.hpp)
        _action->run(target);
    }

private:
    /// The type-erased action; an implementation detail of Command, not an interface to derive from.
    class Erased
    {
    public:
        Erased() = default;
        Erased(const Erased &) = delete ("shared behind a pointer and never copied");
        Erased(Erased &&) = delete ("shared behind a pointer and never moved");
        Erased & operator=(const Erased &) = delete ("shared behind a pointer and never copied");
        Erased & operator=(Erased &&) = delete ("shared behind a pointer and never moved");
        /// @brief Destroys the action.
        virtual ~Erased() = default;
        /// @brief Forwards enabled.
        /// @param[in] target  the target.
        /// @return the action's answer.
        [[nodiscard]] virtual bool enabled(const Target & target) const = 0;
        /// @brief Forwards checked, if the action has it.
        /// @param[in] target  the target.
        /// @return the action's answer, or std::nullopt.
        [[nodiscard]] virtual std::optional<bool> checked(const Target & target) const = 0;
        /// @brief Forwards run.
        /// @param[in,out] target  the target.
        virtual void run(Target & target) const = 0;
    };

    /// Holds an action of type A.
    /// @tparam A  the action type.
    template<CommandAction<Target> A>
    class Holder final : public Erased
    {
    public:
        /// @brief Takes over the action.
        /// @param[in] held  the action.
        explicit Holder(A held) :
            _held(std::move(held))
        {}

        /// @brief Asks the action.
        /// @param[in] target  the target.
        /// @return whether it can run.
        [[nodiscard]] bool enabled(const Target & target) const override
        {
            return _held.enabled(target);
        }

        /// @brief Asks the action for its check mark.
        /// @param[in] target  the target.
        /// @return the state, or std::nullopt if the action is no toggle.
        [[nodiscard]] std::optional<bool> checked(const Target & target) const override
        {
            if constexpr (Checkable<A, Target>)
            {
                return _held.checked(target);
            }
            else
            {
                return std::nullopt;
            }
        }

        /// @brief Runs the action.
        /// @param[in,out] target  the target.
        void run(Target & target) const override
        {
            _held.run(target);
        }

    private:
        A _held; ///< The action.
    };

    CommandInfo _info;                     ///< Presentation.
    std::shared_ptr<const Erased> _action; ///< Behaviour, shared by copies.
};

/// All commands of a front-end with their current shortcuts. Menus, context menus, the shortcut handler and
/// the settings read this table.
/// @tparam Target  what the commands work on.
template<typename Target>
class CommandRegistry
{
public:
    /// @brief Adds a command with its default shortcut.
    /// @param[in] command  the command.
    /// @return nothing, or why it was refused: its id or its shortcut is taken.
    std::expected<void, std::string> add(Command<Target> command)
    {
        if (find(command.info().id).has_value())
        {
            return std::unexpected{ std::format("a command '{}' exists already", command.info().id.get()) };
        }
        if (const auto conflict = conflictWith(command.info().shortcut); !conflict.empty())
        {
            return std::unexpected{ std::move(conflict) };
        }
        std::optional<Shortcut> shortcut = command.info().shortcut;
        _entries.push_back({ .command = std::move(command), .shortcut = shortcut });
        return {};
    }

    /// @brief Finds a command.
    /// @param[in] id  the command id.
    /// @return the command, or std::nullopt.
    [[nodiscard]] core::OptionalRef<Command<Target>> find(const CommandId & id) const
    {
        const auto entry = entryOf(id);
        if (entry == _entries.end())
        {
            return std::nullopt;
        }
        return entry->command;
    }

    /// @brief Lists the commands in the order they were added.
    /// @return a view of the commands.
    [[nodiscard]] auto commands() const
    {
        return _entries | std::views::transform(&Entry::command);
    }

    /// @brief The current shortcut of a command.
    /// @param[in] id  the command id.
    /// @return the shortcut, or std::nullopt if the command has none or does not exist.
    [[nodiscard]] std::optional<Shortcut> shortcut(const CommandId & id) const
    {
        const auto entry = entryOf(id);
        return entry == _entries.end() ? std::nullopt : entry->shortcut;
    }

    /// @brief Finds the command a shortcut runs.
    /// @param[in] shortcut  the pressed shortcut.
    /// @return the command, or std::nullopt if the shortcut is free.
    [[nodiscard]] core::OptionalRef<Command<Target>> boundTo(const Shortcut & shortcut) const
    {
        const auto entry = std::ranges::find(_entries, std::optional{ shortcut }, &Entry::shortcut);
        if (entry == _entries.end())
        {
            return std::nullopt;
        }
        return entry->command;
    }

    /// @brief Changes or removes the shortcut of a command (configurable shortcuts).
    /// @param[in] id        the command id.
    /// @param[in] shortcut  the new shortcut, or std::nullopt for none.
    /// @return nothing, or why it was refused: unknown command, or the shortcut belongs to another command.
    std::expected<void, std::string> bind(const CommandId & id, std::optional<Shortcut> shortcut)
    {
        const auto entry = std::ranges::find(_entries, id, &Entry::id);
        if (entry == _entries.end())
        {
            return std::unexpected{ std::format("there is no command '{}'", id.get()) };
        }
        const auto holder = shortcut.and_then(
            [this](const Shortcut & wanted)
            {
                return boundTo(wanted);
            });
        if (holder.has_value() && holder->info().id != id)
        {
            return std::unexpected{ std::format("{} is already used by '{}'", toString(*shortcut), holder->info().label) };
        }
        entry->shortcut = shortcut;
        return {};
    }

    /// @brief Gives every command its default shortcut again.
    void resetShortcuts()
    {
        for (Entry & entry : _entries)
        {
            entry.shortcut = entry.command.info().shortcut;
        }
    }

    /// @brief Runs a command if it exists and is enabled.
    /// @param[in]     id      the command id.
    /// @param[in,out] target  the target.
    /// @return true if the command ran.
    bool run(const CommandId & id, Target & target) const
    {
        const auto command = find(id);
        if (!command.has_value() || !command->enabled(target))
        {
            return false;
        }
        command->run(target);
        return true;
    }

    /// @brief Lists the main menus, in the order their first command was added.
    /// @return the menu names.
    [[nodiscard]] std::vector<std::string> menus() const
    {
        std::vector<std::string> names;
        for (const Entry & entry : _entries)
        {
            const std::string & menu = entry.command.info().menu;
            if (!menu.empty() && !std::ranges::contains(names, menu))
            {
                names.push_back(menu);
            }
        }
        return names;
    }

    /// @brief The commands of one main menu, in sections: the sections in the order their first command was
    /// added, the commands of a section in the order they were added. A front-end draws a separator between
    /// sections, so commands added later (e.g. by another module) join their section instead of starting a
    /// new one at the end.
    /// @param[in] menu  the menu name.
    /// @return the sections; empty if the menu has no commands.
    [[nodiscard]] std::vector<std::vector<Command<Target>>> sections(std::string_view menu) const
    {
        std::vector<std::string_view> groups;
        std::vector<std::vector<Command<Target>>> result;
        for (const Entry & entry : _entries)
        {
            const CommandInfo & info = entry.command.info();
            if (info.menu != menu)
            {
                continue;
            }
            const auto group = std::ranges::find(groups, std::string_view{ info.group });
            const auto index = static_cast<std::size_t>(group - groups.begin());
            if (group == groups.end())
            {
                groups.emplace_back(info.group);
                result.emplace_back();
            }
            result.at(index).push_back(entry.command);
        }
        return result;
    }

private:
    /// A command and its current shortcut.
    struct Entry
    {
        Command<Target> command;          ///< The command.
        std::optional<Shortcut> shortcut; ///< Its current shortcut.

        /// @brief The command's id, for lookups.
        /// @param[in] entry  the entry.
        /// @return the id.
        [[nodiscard]] static const CommandId & id(const Entry & entry) noexcept
        {
            return entry.command.info().id;
        }
    };

    /// @brief Finds the entry of a command.
    /// @param[in] id  the command id.
    /// @return the entry, or end().
    [[nodiscard]] auto entryOf(const CommandId & id) const
    {
        return std::ranges::find(_entries, id, &Entry::id);
    }

    /// @brief Explains why a new command may not take a shortcut.
    /// @param[in] shortcut  the wanted shortcut, if any.
    /// @return the reason, or an empty string if the shortcut is free.
    [[nodiscard]] std::string conflictWith(const std::optional<Shortcut> & shortcut) const
    {
        const auto holder = shortcut.and_then(
            [this](const Shortcut & wanted)
            {
                return boundTo(wanted);
            });
        return holder.has_value() ? std::format("{} is already used by '{}'", toString(*shortcut), holder->info().label) : std::string{};
    }

    std::vector<Entry> _entries; ///< The commands, in the order they were added.
};

} // namespace gfc::ui
