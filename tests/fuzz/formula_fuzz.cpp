// Fuzz target: formula parsing, checking and evaluation (TST-004). Invariant: no crash, every error
// points into the formula.
#include "fuzz_input.hpp"

#include <cstdint>

import std;
import gfc.expr;
import gfc.units;

/// @brief Fuzz entry point (libFuzzer interface): parses, checks and evaluates the input as a formula.
/// @param[in] data  the input bytes (C interface, converted to a string_view at once).
/// @param[in] size  the number of input bytes.
/// @return always 0; a bug aborts the process.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t * data, std::size_t size)
{
    static const gfc::units::Registry s_REGISTRY = gfc::units::Registry::builtin();
    static const gfc::expr::Scope s_SCOPE = []
    {
        gfc::expr::Scope scope;
        scope.index_sets.emplace("phases", std::vector<std::string>{ "L1", "L2", "L3" });
        gfc::expr::Type power = gfc::expr::quantityType(s_REGISTRY, *s_REGISTRY.findKind("power"));
        scope.symbols.emplace("P", gfc::expr::Symbol{ .type = power, .group_size = std::nullopt });
        power.index_set = "phases";
        power.size = 3;
        scope.symbols.emplace("in.P", gfc::expr::Symbol{ .type = power, .group_size = std::nullopt });
        scope.symbols.emplace("out[*].P", gfc::expr::Symbol{ .type = power, .group_size = 2 });
        return scope;
    }();
    static const gfc::expr::Environment s_ENVIRONMENT = []
    {
        gfc::expr::Environment environment;
        environment.values.emplace("P", gfc::expr::Value{ { 2.0 } });
        environment.values.emplace("in.P",
                                   gfc::expr::Value{
                                       { 1.0, 0.0, -1.0 },
                                   });
        environment.groups.emplace("out[*].P", gfc::expr::GroupValue{ gfc::expr::Value{ { 1.0, 2.0, 3.0 } }, std::nullopt });
        return environment;
    }();

    const std::string_view input = gfc::fuzz::asText(data, size);
    const auto checked = gfc::expr::compile(input, s_SCOPE, s_REGISTRY);
    if (!checked.has_value())
    {
        if (checked.error().column == 0 || checked.error().column > input.size() + 1)
        {
            std::abort();
        }
        return 0;
    }
    const auto value = gfc::expr::evaluate(*checked, s_ENVIRONMENT);
    if (value.has_value() && value->elements.size() != checked->type().size)
    {
        std::abort();
    }
    return 0;
}
