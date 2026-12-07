// Keeps the fuzzing dictionaries (tests/fuzz/dictionaries, TST-004) in step with the unit registry: a new
// unit or kind that is missing there would never be tried - nor its typos - by the fuzz targets.
#include <gtest/gtest.h>

import std;
import gfc.units;

namespace {

/// @brief Reads the tokens of an AFL++ dictionary: every quoted value, with \\, \" and \xNN unescaped.
/// @param[in] name  the file name below GFC_FUZZ_DICTIONARY_DIR (set by CMake).
/// @return the set of tokens; empty if the file cannot be read.
[[nodiscard]] std::set<std::string, std::less<>> readDictionary(std::string_view name)
{
    constexpr int HEX_BASE = 16;
    std::ifstream file{ std::filesystem::path{ GFC_FUZZ_DICTIONARY_DIR } / name };
    std::set<std::string, std::less<>> tokens;
    for (std::string line; std::getline(file, line);)
    {
        if (!line.starts_with('"') || !line.ends_with('"') || line.size() < 2)
        {
            continue;
        }
        const std::string_view quoted = std::string_view{ line }.substr(1, line.size() - 2);
        std::string token;
        for (std::size_t index = 0; index < quoted.size(); ++index)
        {
            if (quoted.at(index) != '\\' || index + 1 >= quoted.size())
            {
                token.push_back(quoted.at(index));
            }
            else if (quoted.at(index + 1) == 'x' && index + 3 < quoted.size())
            {
                const std::string hex{ quoted.substr(index + 2, 2) };
                token.push_back(static_cast<char>(std::stoi(hex, nullptr, HEX_BASE)));
                index += 3;
            }
            else
            {
                token.push_back(quoted.at(++index));
            }
        }
        tokens.insert(std::move(token));
    }
    return tokens;
}

TEST(FuzzDictionaries, CoverTheRegistry)
{
    const auto quantity = readDictionary("quantity.dict");
    const auto documents = readDictionary("documents.dict");
    ASSERT_FALSE(quantity.empty()) << "run tools/make_fuzz_dictionaries.py";
    ASSERT_FALSE(documents.empty()) << "run tools/make_fuzz_dictionaries.py";

    const gfc::units::Registry registry = gfc::units::Registry::builtin();
    for (const gfc::units::Unit & unit : registry.units())
    {
        EXPECT_TRUE(quantity.contains(unit.symbol)) << "unit '" << unit.symbol << "' is missing, run tools/make_fuzz_dictionaries.py";
    }
    for (const gfc::units::Kind & kind : registry.kinds())
    {
        EXPECT_TRUE(documents.contains(kind.name)) << "kind '" << kind.name << "' is missing, run tools/make_fuzz_dictionaries.py";
    }
}

TEST(FuzzDictionaries, ContainTypicalTypos)
{
    const auto quantity = readDictionary("quantity.dict");
    for (const std::string_view typo : { "kw", "KW", "k W", "2 kw", "2,5", "Ω" })
    {
        EXPECT_TRUE(quantity.contains(typo)) << "'" << typo << "' is missing";
    }
}

/// @brief Checks the outcome of parsing one text: an error must say what is wrong and point into the text,
/// an accepted quantity must be finite.
/// @param[in] text      the parsed text.
/// @param[in] registry  the units used for parsing.
/// @return true if the text was accepted, false if it was rejected.
[[nodiscard]] bool parsedSoundly(const std::string & text, const gfc::units::Registry & registry)
{
    const auto quantity = gfc::units::parseQuantity(text, registry);
    if (!quantity.has_value())
    {
        EXPECT_FALSE(quantity.error().message.empty()) << "'" << text << "'";
        EXPECT_GE(quantity.error().column, 1U) << "'" << text << "'";
        EXPECT_LE(quantity.error().column, text.size() + 1) << "'" << text << "'";
        return false;
    }
    EXPECT_TRUE(std::isfinite(quantity->value)) << "'" << text << "'";
    return true;
}

// Deterministic sweep over every right and wrong token of the quantity dictionary (units, typos such as
// "kw" or "k W", look-alike characters, odd numbers), so typical user mistakes are checked in every
// build, not only when the fuzzer happens to pick them: each is rejected with a located error or parses
// to a finite value - and after a number, a typo is never silently taken for another unit.
TEST(FuzzDictionaries, TyposAreRejectedOrExact)
{
    const gfc::units::Registry registry = gfc::units::Registry::builtin();
    const auto tokens = readDictionary("quantity.dict");
    ASSERT_FALSE(tokens.empty());
    for (const std::string & token : tokens)
    {
        static_cast<void>(parsedSoundly(token, registry));
        static_cast<void>(parsedSoundly("2" + token, registry));
        const bool whitespace = std::ranges::all_of(token,
                                                    [](char character)
                                                    {
                                                        return std::isspace(static_cast<unsigned char>(character)) != 0;
                                                    });
        if (parsedSoundly("2 " + token, registry))
        {
            EXPECT_TRUE(registry.findUnit(token).has_value() || whitespace)
                << "'2 " << token << "' was accepted although '" << token << "' is no unit";
        }
    }
}

} // namespace
