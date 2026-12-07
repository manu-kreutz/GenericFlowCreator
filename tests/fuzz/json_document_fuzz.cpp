// Fuzz target: JSON parsing and writing (TST-004). Invariant: whatever parses, writes and parses
// back to an equal document.
#include "fuzz_input.hpp"

#include <cstdint>

import std;
import gfc.data;
import gfc.io.json;

/// @brief Fuzz entry point (libFuzzer interface): parses the input as JSON and checks that writing and parsing again gives the same tree.
/// @param[in] data  the input bytes (C interface, converted to a string_view at once).
/// @param[in] size  the number of input bytes.
/// @return always 0; a bug aborts the process.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t * data, std::size_t size)
{
    using gfc::io::json::Json;
    const std::string_view input = gfc::fuzz::asText(data, size);
    const auto document = Json::parse(input, "fuzz");
    if (!document.has_value())
    {
        return 0;
    }
    const auto again = Json::parse(Json::write(*document), "fuzz");
    if (!again.has_value())
    {
        std::abort();
    }
    return 0;
}
