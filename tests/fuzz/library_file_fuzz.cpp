// Fuzz target: library files written by users (TST-004). The input is decoded as a library and every
// node type it defines is placed once and evaluated, so the user's formulas and checks really run.
// Invariants: a rejected library reports an error located in the input; every node type of an accepted
// library can be placed with its default parameters; a flow without links always evaluates.
#include "fuzz_input.hpp"

#include <cstdint>

import std;
import gfc.core;
import gfc.engine;
import gfc.io.json;
import gfc.model;

namespace {

/// Source name of the fuzz input in diagnostics.
constexpr std::string_view SOURCE = "fuzz";

/// @brief Checks the diagnostics of a rejected library.
/// @param[in] diagnostics  the diagnostics returned by `addLibrary`.
/// @return true if there is at least one error and every diagnostic points into the input.
[[nodiscard]] bool wellReported(const gfc::core::Diagnostics & diagnostics)
{
    return gfc::core::hasErrors(diagnostics)
           && std::ranges::all_of(diagnostics,
                                  [](const gfc::core::Diagnostic & diagnostic)
                                  {
                                      return diagnostic.location.source == SOURCE;
                                  });
}

/// @brief Builds a flow with one node of every node type of a catalog, all with default parameters.
/// @param[in] catalog  the catalog with the fuzzed library.
/// @return the flow; aborts if a node type cannot be placed.
[[nodiscard]] gfc::model::Flow everyNodeType(const gfc::model::Catalog & catalog)
{
    gfc::model::Flow flow;
    std::size_t count = 0;
    for (const auto & library : catalog.libraries)
    {
        flow.libraries.push_back(library.id);
        for (const auto & type : library.node_types)
        {
            auto added =
                gfc::model::addNode(catalog, flow, { .id = std::format("n{}", count++), .type = type.id, .label = {}, .parameters = {} });
            if (!added.has_value())
            {
                std::abort();
            }
            flow = std::move(*added);
        }
    }
    return flow;
}

} // namespace

/// @brief Fuzz entry point (libFuzzer interface): loads the input as a library and evaluates every node type it defines.
/// @param[in] data  the input bytes (C interface, converted to a string_view at once).
/// @param[in] size  the number of input bytes.
/// @return always 0; a bug aborts the process.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t * data, std::size_t size)
{
    const auto document = gfc::io::json::Json::parse(gfc::fuzz::asText(data, size), SOURCE);
    if (!document.has_value())
    {
        return 0;
    }
    const auto catalog = gfc::model::addLibrary(gfc::model::Catalog{}, *document, SOURCE);
    if (!catalog.has_value())
    {
        if (!wellReported(catalog.error()))
        {
            std::abort();
        }
        return 0;
    }
    if (!gfc::engine::evaluate(*catalog, everyNodeType(*catalog)).has_value())
    {
        std::abort();
    }
    return 0;
}
