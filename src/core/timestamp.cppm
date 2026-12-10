export module gfc.core:timestamp;

import std;

export namespace gfc::core {

/// @brief Formats a time point as `YYYY_MM_DD_HH-MM-SS` (UTC), a format that is safe for file names.
/// @param[in] time_point  the time to format.
/// @return the formatted time.
[[nodiscard]] std::string formatFileTimestamp(std::chrono::sys_seconds time_point)
{
    return std::format("{:%Y_%m_%d_%H-%M-%S}", time_point);
}

/// @brief Formats the current time with formatFileTimestamp().
/// @return the current UTC time as `YYYY_MM_DD_HH-MM-SS`.
[[nodiscard]] std::string currentFileTimestamp()
{
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    return formatFileTimestamp(now);
}

} // namespace gfc::core
