// Fuzz target: quantity and unit parsing (TST-004). Invariant: parsed values are finite.
#include "fuzz_input.hpp"

#include <cstdint>

import std;
import gfc.units;

/// @brief Fuzz entry point (libFuzzer interface): parses the input as a quantity and checks that the result is finite and can be formatted.
/// @param[in] data  the input bytes (C interface, converted to a string_view at once).
/// @param[in] size  the number of input bytes.
/// @return always 0; a bug aborts the process.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t * data, std::size_t size)
{
    static const gfc::units::Registry s_REGISTRY = gfc::units::Registry::builtin();
    const std::string_view input = gfc::fuzz::asText(data, size);
    const auto quantity = gfc::units::parseQuantity(input, s_REGISTRY);
    if (quantity.has_value())
    {
        if (!std::isfinite(quantity->value))
        {
            std::abort();
        }
        static_cast<void>(gfc::units::formatQuantity(*quantity, s_REGISTRY));
    }
    static_cast<void>(gfc::units::parseUnit(input, s_REGISTRY));
    return 0;
}
