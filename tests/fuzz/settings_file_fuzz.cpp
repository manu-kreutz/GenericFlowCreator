// Fuzz target: the GUI settings file (TST-004, GUI-006). The input is read as a settings file in JSON.
// Invariants: reading never fails or throws, whatever the input; the settings read are written and read
// back unchanged and without warnings, so the application never stores settings it cannot read.
#include "fuzz_input.hpp"

#include <cstdint>

import std;
import gfc.data;
import gfc.gui.settings;
import gfc.io.json;

/// @brief Fuzz entry point (libFuzzer interface): reads the input as a settings file and checks the round
/// trip of what was read.
/// @param[in] data  the input bytes (C interface, converted to a string_view at once).
/// @param[in] size  the number of input bytes.
/// @return always 0; a bug aborts the process.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t * data, std::size_t size)
{
    using gfc::io::json::Json;
    const std::string_view input = gfc::fuzz::asText(data, size);
    const auto document = Json::parse(input, "settings.json");
    if (!document.has_value())
    {
        return 0;
    }
    const gfc::gui::LoadedSettings loaded = gfc::gui::decodeSettings(*document);
    const auto written = Json::parse(Json::write(gfc::gui::encodeSettings(loaded.settings)), "settings.json");
    if (!written.has_value())
    {
        std::abort();
    }
    const gfc::gui::LoadedSettings again = gfc::gui::decodeSettings(*written);
    if (again.settings != loaded.settings || !again.warnings.empty())
    {
        std::abort();
    }
    return 0;
}
