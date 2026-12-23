// Fuzz target: the file with unsaved changes that a crash left behind (TST-004, GUI-006, GUI-010). The input is
// read as a recovery file in JSON, and its flows are restored into the power example. The paths in the input are
// never opened. Invariants: what was read is written and read back unchanged; a restored flow evaluates; every
// flow that cannot be restored is reported as a problem.
#include "fuzz_input.hpp"

#include <cstdint>

import std;
import gfc.data;
import gfc.editor;
import gfc.io.json;

namespace {

/// @brief The power example, loaded once.
/// @return the document.
[[nodiscard]] const gfc::editor::Document & powerExample()
{
    static const gfc::editor::Document s_DOCUMENT = []
    {
        const std::array paths{ std::filesystem::path{ GFC_EXAMPLES_DIR } / "power" };
        return gfc::editor::Document::open(paths, gfc::data::FormatSet{ { gfc::io::json::format() } });
    }();
    return s_DOCUMENT;
}

} // namespace

/// @brief Fuzz entry point (libFuzzer interface): reads the input as a recovery file and restores its flows.
/// @param[in] data  the input bytes (C interface, converted to a string_view at once).
/// @param[in] size  the number of input bytes.
/// @return always 0; a bug aborts the process.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t * data, std::size_t size)
{
    using gfc::io::json::Json;
    const auto input = Json::parse(gfc::fuzz::asText(data, size), "recovery.json");
    if (!input.has_value())
    {
        return 0;
    }
    const auto recovery = gfc::editor::decodeRecovery(*input);
    if (!recovery.has_value())
    {
        return 0;
    }
    const auto written = Json::parse(Json::write(gfc::editor::encodeRecovery(*recovery)), "recovery.json");
    if (!written.has_value() || gfc::editor::decodeRecovery(*written) != recovery)
    {
        std::abort();
    }
    gfc::editor::Document document = powerExample();
    const std::size_t problems = document.workspace().diagnostics.size();
    const std::size_t restored = document.restore(recovery->flows);
    const bool complete = restored == recovery->flows.size();
    const bool explained = document.workspace().diagnostics.size() > problems;
    if (!document.evaluation().has_value() || complete == explained)
    {
        std::abort();
    }
    return 0;
}
