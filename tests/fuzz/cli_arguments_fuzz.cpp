// Fuzz target: command line parsing of gfc-cli (TST-004, CLI-003).
// The input is split at '\n' into individual arguments. Only the parser is exercised, so fuzzing
// never touches the file system. Any crash, sanitizer report or contract violation is a finding.
#include "fuzz_input.hpp"

#include <cstdint>

import std;
import gfc.cli;

/// @brief Fuzz entry point (libFuzzer interface): runs the command line parser on the input, split into arguments at newlines.
/// @param[in] data  the input bytes (C interface, converted to a string_view at once).
/// @param[in] size  the number of input bytes.
/// @return always 0; a bug aborts the process.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t * data, std::size_t size)
{
    constexpr std::size_t MAX_ARGUMENTS = 16;

    const std::string_view input = gfc::fuzz::asText(data, size);

    std::vector<std::string_view> args;
    for (const auto part : input | std::views::split('\n') | std::views::take(MAX_ARGUMENTS))
    {
        args.emplace_back(part.begin(), part.end());
    }

    const auto command = gfc::cli::parseArguments(args);

    // Invariant: a rejected command line always comes with a message.
    if (!command.has_value() && command.error().message.empty())
    {
        std::abort();
    }
    return 0;
}
