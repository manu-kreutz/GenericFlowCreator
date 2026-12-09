#pragma once

/// @file
/// The editor's fonts, compiled into the program with C++26 `#embed` (no font files to ship or find at
/// run time). Inter (interface) and JetBrains Mono (values), both under the SIL Open Font License 1.1.
/// Kept out of the module interface so that the font data does not end up in every importer's BMI.

#include <cstddef>
#include <span>

namespace gfc::ui::imgui::fonts {

/// @brief Inter Regular (interface text).
/// @return the TTF file contents.
[[nodiscard]] std::span<const std::byte> interRegular() noexcept;

/// @brief Inter SemiBold (titles).
/// @return the TTF file contents.
[[nodiscard]] std::span<const std::byte> interSemiBold() noexcept;

/// @brief JetBrains Mono Regular (values and numbers).
/// @return the TTF file contents.
[[nodiscard]] std::span<const std::byte> jetBrainsMono() noexcept;

} // namespace gfc::ui::imgui::fonts
