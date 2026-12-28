// Fuzz target: flow files written by users (TST-004). The input is decoded as a flow against the power
// library of the examples, evaluated, and saved and loaded again.
// Invariants: a rejected flow reports an error located in the input; an accepted flow always evaluates
// (loading uses the same rules as editing, so it has no cycles or dangling links); saving and loading
// gives back an equal flow (GUI-005), whose libraries have the loaded versions (GEN-007).
#include "fuzz_input.hpp"

#include <cstdint>

import std;
import gfc.app;
import gfc.core;
import gfc.data;
import gfc.engine;
import gfc.io.json;
import gfc.model;

namespace {

/// Source name of the fuzz input in diagnostics.
constexpr std::string_view SOURCE = "fuzz";

/// @brief Loads the power library of the examples once (GFC_EXAMPLES_DIR, set by CMake).
/// @return the catalog with the power library; aborts if the examples do not load.
[[nodiscard]] const gfc::model::Catalog & powerCatalog()
{
    static const gfc::model::Catalog s_CATALOG = []
    {
        const gfc::data::FormatSet formats{ { gfc::io::json::format() } };
        const std::vector<std::filesystem::path> paths{ GFC_EXAMPLES_DIR };
        auto workspace = gfc::app::load(paths, formats);
        if (!workspace.diagnostics.empty() || workspace.catalog.libraries.empty())
        {
            std::abort();
        }
        return std::move(workspace.catalog);
    }();
    return s_CATALOG;
}

/// @brief Checks the diagnostics of a rejected flow.
/// @param[in] diagnostics  the diagnostics returned by `decodeFlow`.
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

} // namespace

/// @brief Fuzz entry point (libFuzzer interface): loads the input as a flow, evaluates it and checks the save/load round trip.
/// @param[in] data  the input bytes (C interface, converted to a string_view at once).
/// @param[in] size  the number of input bytes.
/// @return always 0; a bug aborts the process.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t * data, std::size_t size)
{
    using gfc::io::json::Json;
    const gfc::model::Catalog & catalog = powerCatalog();

    const auto document = Json::parse(gfc::fuzz::asText(data, size), SOURCE);
    if (!document.has_value())
    {
        return 0;
    }
    const gfc::core::Diagnostics warnings = gfc::model::versionWarnings(catalog, *document, SOURCE);
    if (gfc::core::hasErrors(warnings)) // another version alone does not keep a flow from being opened
    {
        std::abort();
    }
    const auto flow = gfc::model::decodeFlow(catalog, *document, SOURCE);
    if (!flow.has_value())
    {
        if (!wellReported(flow.error()))
        {
            std::abort();
        }
        return 0;
    }
    if (!gfc::engine::evaluate(catalog, *flow).has_value())
    {
        std::abort();
    }

    const auto saved = Json::parse(Json::write(gfc::model::encodeFlow(catalog, *flow)), SOURCE);
    if (!saved.has_value() || !gfc::model::versionWarnings(catalog, *saved, SOURCE).empty())
    {
        std::abort();
    }
    const auto reloaded = gfc::model::decodeFlow(catalog, *saved, SOURCE);
    if (!reloaded.has_value() || *reloaded != *flow)
    {
        std::abort();
    }
    return 0;
}
