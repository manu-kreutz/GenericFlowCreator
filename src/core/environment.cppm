module;

// errno and the POSIX/Windows environment API are macros / not part of the `std` module
#include "gfc/contracts.hpp"

#include <cerrno>
#include <stdlib.h> // NOLINT(modernize-deprecated-headers, hicpp-deprecated-headers)

export module gfc.core:environment;

import std;
import :strong_type;

export namespace gfc::core {

/// Name of an environment variable.
using EnvVarName = StrongType<std::string, struct EnvVarNameTag>;

/// Whether an existing environment variable may be overwritten.
enum class Overwrite : std::uint8_t
{
    NO,
    YES,
};

/// @brief Checks whether @p name can be used as environment variable name.
/// @param[in] name  the candidate name.
/// @return true if @p name is non-empty and contains neither '=' nor NUL.
[[nodiscard]] constexpr bool isValidEnvVarName(std::string_view name) noexcept
{
    return !name.empty() && !name.contains('=') && !name.contains('\0');
}

/// @brief Reads an environment variable.
/// @param[in] name  name of the variable.
/// @pre `isValidEnvVarName(name.get())`
/// @return the value, or `std::nullopt` if the variable is not set.
[[nodiscard]] std::optional<std::string> getEnvVariable(const EnvVarName & name) GFC_PRE(isValidEnvVarName(name.get()))
{
    // NOLINTNEXTLINE(concurrency-mt-unsafe): environment is only modified through setEnvVariable
    const char * const value = std::getenv(name.get().c_str());

    if (value == nullptr)
    {
        return std::nullopt;
    }

    return std::string{ value };
}

/// @brief Sets an environment variable for the current process.
/// @param[in] name       name of the variable.
/// @param[in] value      new value.
/// @param[in] overwrite  whether an existing value is replaced.
/// @pre `isValidEnvVarName(name.get())`
/// @pre @p value contains no NUL character.
/// @return an empty value on success, otherwise the error reported by the operating system.
[[nodiscard]] std::expected<void, std::error_code> setEnvVariable(const EnvVarName & name, const std::string & value, Overwrite overwrite)
    GFC_PRE(isValidEnvVarName(name.get())) GFC_PRE(!value.contains('\0'))
{
#ifdef _WIN32
    if (overwrite == Overwrite::NO && getEnvVariable(name).has_value())
    {
        return {};
    }
    const int result = ::_putenv_s(name.get().c_str(), value.c_str());
#else
    // NOLINTNEXTLINE(concurrency-mt-unsafe): GFC modifies the environment only during start-up
    const int result = ::setenv(name.get().c_str(), value.c_str(), overwrite == Overwrite::YES ? 1 : 0);
#endif

    if (result != 0) // GCOVR_EXCL_BR_LINE: fails only with ENOMEM (EINVAL is excluded by the preconditions)
    {
        return std::unexpected{ std::error_code{ errno, std::generic_category() } };
    }

    return {};
}

} // namespace gfc::core
