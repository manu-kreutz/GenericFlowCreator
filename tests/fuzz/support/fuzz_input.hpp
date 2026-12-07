#pragma once
// Conversion of the libFuzzer C interface into views (LNG-011): the only place where fuzz targets
// touch the raw input pointer.

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace gfc::fuzz {

/// @brief Views the input of `LLVMFuzzerTestOneInput` as text.
/// @param[in] data  the input bytes, owned by the fuzzing engine for the duration of the call.
/// @param[in] size  the number of bytes.
/// @return a view of the bytes as characters; valid until the fuzz target returns.
[[nodiscard]] inline std::string_view asText(const std::uint8_t * data, std::size_t size) noexcept
{
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): C interface; reading bytes through char is always allowed
    return { reinterpret_cast<const char *>(data), size };
}

} // namespace gfc::fuzz
