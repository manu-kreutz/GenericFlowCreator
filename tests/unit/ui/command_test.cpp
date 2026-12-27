#include "contract_violation.hpp"

#include <gtest/gtest.h>

import std;
import gfc.ui;

namespace {

using gfc::ui::Command;
using gfc::ui::CommandId;
using gfc::ui::CommandInfo;
using gfc::ui::CommandRegistry;
using gfc::ui::Key;
using gfc::ui::Shortcut;

/// What the test commands work on.
struct Counter
{
    int value{};   ///< Changed by the commands.
    bool locked{}; ///< Disables the commands.
    bool flag{};   ///< Changed by the toggle.
};

/// Adds a fixed step to the counter while it is not locked.
struct AddStep
{
    int step{}; ///< The step: a parameter of the command, held as a member.

    /// @brief Tells whether the counter may change.
    /// @param[in] counter  the counter.
    /// @return true if it is not locked.
    [[nodiscard]] static bool enabled(const Counter & counter)
    {
        return !counter.locked;
    }

    /// @brief Adds the step.
    /// @param[in,out] counter  the counter.
    void run(Counter & counter) const
    {
        counter.value += step;
    }
};

/// Flips the counter's flag; shown with a check mark.
struct ToggleFlag
{
    /// @brief The toggle is always available.
    /// @param[in] counter  the counter (unused).
    /// @return true.
    [[nodiscard]] static bool enabled([[maybe_unused]] const Counter & counter)
    {
        return true;
    }

    /// @brief Shows the flag.
    /// @param[in] counter  the counter.
    /// @return the flag.
    [[nodiscard]] static bool checked(const Counter & counter)
    {
        return counter.flag;
    }

    /// @brief Flips the flag.
    /// @param[in,out] counter  the counter.
    static void run(Counter & counter)
    {
        counter.flag = !counter.flag;
    }
};

static_assert(gfc::ui::CommandAction<AddStep, Counter>);
static_assert(!gfc::ui::Checkable<AddStep, Counter>);
static_assert(gfc::ui::Checkable<ToggleFlag, Counter>);

/// @brief A shortcut.
/// @param[in] key   the key.
/// @param[in] ctrl  whether Ctrl is held.
/// @return the shortcut.
[[nodiscard]] Shortcut keys(Key key, bool ctrl = false)
{
    return { .key = key, .modifiers = { .ctrl = ctrl, .shift = false, .alt = false } };
}

/// @brief The presentation of a test command.
/// @param[in] id        the command id.
/// @param[in] menu      the main menu, or empty.
/// @param[in] shortcut  the default shortcut.
/// @return the info.
[[nodiscard]] CommandInfo info(std::string id, std::string menu, std::optional<Shortcut> shortcut)
{
    std::string label = id;
    return { .id = CommandId{ std::move(id) }, .label = std::move(label), .menu = std::move(menu), .group = {}, .shortcut = shortcut };
}

/// A registry with three commands: "add" (Ctrl+A, menu Edit), "add_ten" (no shortcut, menu View) and the
/// toggle "flag" (F2, menu Edit).
class Registry : public ::testing::Test
{
protected:
    CommandRegistry<Counter> registry;
    Counter counter;

    /// @brief Registers the three commands.
    void SetUp() override
    {
        ASSERT_TRUE(registry.add({ info("add", "Edit", keys(Key::A, true)), AddStep{ .step = 1 } }).has_value());
        ASSERT_TRUE(registry.add({ info("add_ten", "View", std::nullopt), AddStep{ .step = 10 } }).has_value());
        ASSERT_TRUE(registry.add({ info("flag", "Edit", keys(Key::F2)), ToggleFlag{} }).has_value());
    }
};

// --- Shortcuts ------------------------------------------------------------------------------------

TEST(Shortcut, IsWrittenWithModifiersInAFixedOrder)
{
    const Shortcut redo{ .key = Key::Z, .modifiers = { .ctrl = true, .shift = true, .alt = true } };

    EXPECT_EQ(gfc::ui::toString(redo), "Ctrl+Shift+Alt+Z");
    EXPECT_EQ(gfc::ui::toString(keys(Key::DEL)), "Delete");
    EXPECT_EQ(gfc::ui::toString(keys(Key::PLUS, true)), "Ctrl+Plus");
}

TEST(Shortcut, IsShownWithTheNamesOnTheKeyboard)
{
    const Shortcut shortcut{ .key = Key::S, .modifiers = { .ctrl = true, .shift = true, .alt = true } };
    EXPECT_EQ(gfc::ui::toString(shortcut, gfc::ui::MAC_MODIFIER_NAMES), "Cmd+Shift+Option+S");
}

TEST(Shortcut, IsReadInAnyCaseAndModifierOrder)
{
    const Shortcut expected{ .key = Key::Z, .modifiers = { .ctrl = true, .shift = true, .alt = false } };

    EXPECT_EQ(gfc::ui::parseShortcut("shift+CTRL+z"), expected);
    EXPECT_EQ(gfc::ui::parseShortcut("F5"), keys(Key::F5));
    EXPECT_EQ(gfc::ui::parseShortcut("Ctrl++"), keys(Key::PLUS, true));
    EXPECT_EQ(gfc::ui::parseShortcut("+"), keys(Key::PLUS));
    EXPECT_EQ(gfc::ui::parseShortcut("pagedown"), keys(Key::PAGE_DOWN));
}

TEST(Shortcut, RoundTripsEveryKey)
{
    for (std::size_t index = 0; index < gfc::ui::KEY_COUNT; ++index)
    {
        const Shortcut shortcut{ .key = static_cast<Key>(index), .modifiers = { .ctrl = true, .shift = false, .alt = true } };
        EXPECT_EQ(gfc::ui::parseShortcut(gfc::ui::toString(shortcut)), shortcut) << gfc::ui::toString(shortcut);
    }
}

TEST(Shortcut, RejectsWhatIsNoShortcut)
{
    for (const std::string_view text : {
             "",
             "Ctrl+",
             "Ctrl+Ctrl+A",
             "Hyper+A",
             "AB",
             "Ctrl+Shift",
             "\xff",
             "Ctrl+Shift+Alt+Ctrl+Shift+Alt+Ctrl+Shift+Alt+Ctrl+Shift+Alt+Ctrl+Shift+Alt+A",
         })
    {
        EXPECT_FALSE(gfc::ui::parseShortcut(text).has_value()) << text;
    }
    EXPECT_EQ(gfc::ui::parseShortcut("Meta+A").error(), "'Meta' is not a modifier (Ctrl, Shift, Alt) or is given twice");
    EXPECT_EQ(gfc::ui::parseShortcut("Ctrl+Nope").error(), "'Nope' is not a key");
}

// --- Commands and the registry --------------------------------------------------------------------

TEST(Command, RunsItsActionWhileEnabled)
{
    const Command<Counter> command{ info("add", "", std::nullopt), AddStep{ .step = 3 } };
    Counter counter;

    command.run(counter);
    EXPECT_EQ(counter.value, 3);
    EXPECT_EQ(command.checked(counter), std::nullopt);

    counter.locked = true;
    EXPECT_FALSE(command.enabled(counter));
    EXPECT_CONTRACT_VIOLATION(command.run(counter));
}

TEST(Command, CopiesShareTheAction)
{
    const Command<Counter> original{ info("flag", "", std::nullopt), ToggleFlag{} };
    const Command<Counter> copy = original; // NOLINT(performance-unnecessary-copy-initialization): copying is the point
    Counter counter;

    copy.run(counter);

    EXPECT_EQ(original.checked(counter), true);
    EXPECT_EQ(copy.info().id, CommandId{ "flag" });
}

TEST_F(Registry, RunsCommandsByIdWhileEnabled)
{
    EXPECT_TRUE(registry.run(CommandId{ "add_ten" }, counter));
    EXPECT_EQ(counter.value, 10);

    counter.locked = true;
    EXPECT_FALSE(registry.run(CommandId{ "add" }, counter));
    EXPECT_FALSE(registry.run(CommandId{ "missing" }, counter));
    EXPECT_EQ(counter.value, 10);
}

TEST_F(Registry, FindsCommandsByShortcut)
{
    ASSERT_TRUE(registry.boundTo(keys(Key::F2)).has_value());
    EXPECT_EQ(registry.boundTo(keys(Key::F2))->info().id, CommandId{ "flag" });
    EXPECT_FALSE(registry.boundTo(keys(Key::A)).has_value()); // Ctrl+A, not A
    EXPECT_EQ(registry.shortcut(CommandId{ "add" }), keys(Key::A, true));
    EXPECT_EQ(registry.shortcut(CommandId{ "add_ten" }), std::nullopt);
}

TEST_F(Registry, RefusesDuplicateIdsAndShortcuts)
{
    const auto same_id = registry.add({ info("add", "", std::nullopt), AddStep{} });
    const auto same_shortcut = registry.add({ info("other", "", keys(Key::A, true)), AddStep{} });

    EXPECT_EQ(same_id.error(), "a command 'add' exists already");
    EXPECT_EQ(same_shortcut.error(), "Ctrl+A is already used by 'add'");
    EXPECT_EQ(std::ranges::distance(registry.commands()), 3);
}

TEST_F(Registry, RebindsShortcutsAndResetsThem)
{
    ASSERT_TRUE(registry.bind(CommandId{ "add_ten" }, keys(Key::T, true)).has_value());
    EXPECT_EQ(registry.boundTo(keys(Key::T, true))->info().id, CommandId{ "add_ten" });

    EXPECT_EQ(registry.bind(CommandId{ "add_ten" }, keys(Key::F2)).error(), "F2 is already used by 'flag'");
    EXPECT_EQ(registry.bind(CommandId{ "missing" }, std::nullopt).error(), "there is no command 'missing'");
    EXPECT_TRUE(registry.bind(CommandId{ "add" }, keys(Key::A, true)).has_value()); // its own shortcut again
    ASSERT_TRUE(registry.bind(CommandId{ "flag" }, std::nullopt).has_value());
    EXPECT_FALSE(registry.boundTo(keys(Key::F2)).has_value());

    registry.resetShortcuts();
    EXPECT_EQ(registry.shortcut(CommandId{ "flag" }), keys(Key::F2));
    EXPECT_EQ(registry.shortcut(CommandId{ "add_ten" }), std::nullopt);
}

TEST_F(Registry, ListsMenusInTheOrderOfTheirFirstCommand)
{
    EXPECT_EQ(registry.menus(), (std::vector<std::string>{ "Edit", "View" }));
    EXPECT_TRUE(registry.add({ info("hidden", "", std::nullopt), AddStep{} }).has_value());
    EXPECT_EQ(registry.menus().size(), 2U);
}

TEST_F(Registry, GroupsAMenuIntoSectionsInTheOrderOfTheirFirstCommand)
{
    const auto grouped = [](std::string id, std::string group)
    {
        return CommandInfo{
            .id = CommandId{ std::move(id) },
            .label = {},
            .menu = "Edit",
            .group = std::move(group),
            .shortcut = std::nullopt,
        };
    };
    ASSERT_TRUE(registry.add({ grouped("later", "late"), AddStep{} }).has_value());
    ASSERT_TRUE(registry.add({ grouped("joins", ""), AddStep{} }).has_value()); // the section of "add" and "flag"

    const auto sections = registry.sections("Edit");
    const auto id_of = [](const Command<Counter> & command)
    {
        return command.info().id.get();
    };
    const auto ids = [&id_of](const std::vector<Command<Counter>> & section)
    {
        return section | std::views::transform(id_of) | std::ranges::to<std::vector>();
    };

    ASSERT_EQ(sections.size(), 2U);
    EXPECT_EQ(ids(sections.at(0)), (std::vector<std::string>{ "add", "flag", "joins" }));
    EXPECT_EQ(ids(sections.at(1)), (std::vector<std::string>{ "later" }));
    EXPECT_TRUE(registry.sections("Missing").empty());
}

TEST_F(Registry, ShowsTheStateOfToggles)
{
    const auto toggle = registry.find(CommandId{ "flag" });
    ASSERT_TRUE(toggle.has_value());

    EXPECT_EQ(toggle->checked(counter), false);
    registry.run(CommandId{ "flag" }, counter);
    EXPECT_EQ(toggle->checked(counter), true);
}

} // namespace
