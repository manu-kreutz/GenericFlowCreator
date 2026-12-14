#include "fonts.hpp"

// The font directories are passed with --embed-dir (cmake/Dependencies.cmake: GFC_FONT_DIRS).
// NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays,hicpp-avoid-c-arrays,modernize-avoid-c-arrays): #embed fills an array

namespace {

/// Inter Regular.
constexpr unsigned char INTER_REGULAR[] = {
#embed "Inter-Regular.ttf"
};

/// Inter SemiBold.
constexpr unsigned char INTER_SEMIBOLD[] = {
#embed "Inter-SemiBold.ttf"
};

/// JetBrains Mono Regular.
constexpr unsigned char JETBRAINS_MONO[] = {
#embed "JetBrainsMono-Regular.ttf"
};

} // namespace

// NOLINTEND(cppcoreguidelines-avoid-c-arrays,hicpp-avoid-c-arrays,modernize-avoid-c-arrays)

namespace gfc::ui::imgui::fonts {

/// @brief Inter Regular (interface text).
/// @return the TTF file contents.
std::span<const std::byte> interRegular() noexcept
{
    return std::as_bytes(std::span{ INTER_REGULAR });
}

/// @brief Inter SemiBold (titles).
/// @return the TTF file contents.
std::span<const std::byte> interSemiBold() noexcept
{
    return std::as_bytes(std::span{ INTER_SEMIBOLD });
}

/// @brief JetBrains Mono Regular (values and numbers).
/// @return the TTF file contents.
std::span<const std::byte> jetBrainsMono() noexcept
{
    return std::as_bytes(std::span{ JETBRAINS_MONO });
}

} // namespace gfc::ui::imgui::fonts
