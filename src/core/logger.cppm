module;

#include "gfc/contracts.hpp"

#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

export module gfc.core:logger;

import std;
import :build_info;
import :environment;
import :timestamp;

export namespace gfc::log {

/// Severity of a log message.
enum class Level : std::uint8_t
{
    TRACE,
    DEBUG,
    INFO,
    WARN,
    ERROR,
    CRITICAL,
};

} // namespace gfc::log

namespace gfc::log::detail {

/// @brief Maps a GFC log level onto the spdlog level.
/// @param[in] level  the GFC log level.
/// @return the matching spdlog level.
[[nodiscard]] constexpr spdlog::level::level_enum toSpdlog(Level level) noexcept
{
    switch (level) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
    {
    case Level::TRACE:
        return spdlog::level::trace;
    case Level::DEBUG:
        return spdlog::level::debug;
    case Level::INFO:
        return spdlog::level::info;
    case Level::WARN:
        return spdlog::level::warn;
    case Level::ERROR:
        return spdlog::level::err;
    case Level::CRITICAL:
        return spdlog::level::critical;
    }
    std::unreachable();
}

} // namespace gfc::log::detail

export namespace gfc::log {

/// @brief A compile-time checked format string that also captures the call site (DEP-002).
///
/// The source location is taken from the default argument of the (implicit, consteval) constructor,
/// i.e. it is evaluated where the log function is called - not inside the logger.
/// @tparam Args  the types of the arguments the format string refers to.
template<typename... Args>
struct FormatWithLocation
{
    /// @brief Captures the format string (checked at compile time against `Args`) and the call site.
    /// @tparam String  a type convertible to `std::string_view`, usually a string literal.
    /// @param[in] format_string  the format string.
    /// @param[in] call_site      filled in automatically where the log function is called.
    template<typename String>
        requires std::convertible_to<const String &, std::string_view>
    // NOLINTNEXTLINE(google-explicit-constructor, hicpp-explicit-conversions): implicit by design
    consteval FormatWithLocation(const String & format_string, std::source_location call_site = std::source_location::current()) :
        format{ format_string },
        location{ call_site }
    {}

    std::format_string<Args...> format; ///< The compile-time checked format string.
    std::source_location location;      ///< Where the log function was called.
};

/// @brief Builds the path of the log file.
///
/// @param[in] configured  value of the GFC_LOG_PATH environment variable, or the default log directory.
///                    A value ending in '/' is treated as directory, anything else as file path.
/// @param[in] start_time  used to build the file name if @p configured is a directory.
/// @pre @p configured is not empty.
/// @post The returned path has a file name.
/// @return the path of the log file.
[[nodiscard]] std::filesystem::path resolveLogFilePath(std::string_view configured, std::chrono::sys_seconds start_time)
    GFC_PRE(!configured.empty()) GFC_POST(path : path.has_filename())
{
    std::filesystem::path path{ configured };

    if (!path.has_filename())
    {
        path /= std::format("{}_gfc.log", core::formatFileTimestamp(start_time));
    }

    return path;
}

/// Process wide logger writing to a file (see resolveLogFilePath()).
class Logger
{
public:
    Logger(const Logger &) = delete;
    Logger(Logger &&) = delete;
    Logger & operator=(const Logger &) = delete;
    Logger & operator=(Logger &&) = delete;
    ~Logger() = default;

    /// @brief Gives access to the process wide logger.
    /// @return the process wide logger, created on first use.
    [[nodiscard]] static Logger & instance()
    {
        static Logger s_instance; // GCOVR_EXCL_BR_LINE: compiler-generated guard of the thread-safe static initialisation
        return s_instance;
    }

    /// @brief Tells where the log is written.
    /// @return the path of the file this logger writes to.
    [[nodiscard]] const std::filesystem::path & filePath() const noexcept
    {
        return _file_path;
    }

    /// @brief Writes a message.
    /// @param[in] level     severity of the message.
    /// @param[in] location  source location the message is attributed to.
    /// @param[in] format    compile-time checked format string.
    /// @param[in] args      arguments referenced by @p format.
    /// @tparam Args  the types of @p args.
    template<typename... Args>
    void log(Level level, const std::source_location & location, std::format_string<Args...> format, Args &&... args)
    {
        const spdlog::source_loc call_site{ location.file_name(), static_cast<int>(location.line()), location.function_name() };
        _logger->log(call_site, detail::toSpdlog(level), format, std::forward<Args>(args)...);
    }

    /// @brief Writes all buffered messages to the file.
    void flush()
    {
        _logger->flush();
    }

private:
    /// Environment variable that overrides where the log is written (a directory ending in '/' or a file).
    static constexpr std::string_view LOG_PATH_VARIABLE = "GFC_LOG_PATH";
    /// Line layout: date and time with milliseconds, level, source file and line, message (spdlog pattern syntax).
    static constexpr std::string_view LINE_PATTERN = "[%Y-%m-%d %T.%e] [%l] [%s:%#] %v";

    Logger() :
        _file_path{ configuredFilePath() }
    {
        // Errors are reported by the file sink below when the file cannot be opened.
        std::error_code ignored;
        std::filesystem::create_directories(_file_path.parent_path(), ignored);

        constexpr bool TRUNCATE_EXISTING = true; // every run starts a fresh file (the name carries the start time)
        auto file_sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(_file_path.string(), TRUNCATE_EXISTING);
        file_sink->set_pattern(std::string{ LINE_PATTERN });

        std::string name{ core::build_info::PROJECT_NAME };
        _logger = std::make_shared<spdlog::logger>(std::move(name), std::move(file_sink));
        _logger->set_level(spdlog::level::trace);
        // Every info message and above is written at once, so a killed or crashed process keeps them;
        // the many trace and debug messages stay buffered.
        _logger->flush_on(spdlog::level::info);
    }

    /// @brief Determines the log file from GFC_LOG_PATH, or the default log directory, and the start time.
    /// @return the path of the log file.
    [[nodiscard]] static std::filesystem::path configuredFilePath()
    {
        const core::EnvVarName variable{ std::string{ LOG_PATH_VARIABLE } };
        const std::string fallback{ core::build_info::DEFAULT_LOG_DIRECTORY };
        const std::string configured = core::getEnvVariable(variable).value_or(fallback);
        const auto start_time = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
        return resolveLogFilePath(configured, start_time);
    }

    std::filesystem::path _file_path;        ///< The log file.
    std::shared_ptr<spdlog::logger> _logger; ///< The spdlog logger writing to it (spdlog shares loggers via shared_ptr).
};

/// @brief Logs a trace message; the call site is recorded automatically.
/// @param[in] format  compile-time checked format string.
/// @param[in] args    arguments referenced by @p format.
/// @tparam Args  the types of @p args.
template<typename... Args>
void trace(FormatWithLocation<std::type_identity_t<Args>...> format, Args &&... args)
{
    Logger::instance().log(Level::TRACE, format.location, format.format, std::forward<Args>(args)...);
}

/// @brief Logs a debug message; the call site is recorded automatically.
/// @param[in] format  compile-time checked format string.
/// @param[in] args    arguments referenced by @p format.
/// @tparam Args  the types of @p args.
template<typename... Args>
void debug(FormatWithLocation<std::type_identity_t<Args>...> format, Args &&... args)
{
    Logger::instance().log(Level::DEBUG, format.location, format.format, std::forward<Args>(args)...);
}

/// @brief Logs an info message; the call site is recorded automatically.
/// @param[in] format  compile-time checked format string.
/// @param[in] args    arguments referenced by @p format.
/// @tparam Args  the types of @p args.
template<typename... Args>
void info(FormatWithLocation<std::type_identity_t<Args>...> format, Args &&... args)
{
    Logger::instance().log(Level::INFO, format.location, format.format, std::forward<Args>(args)...);
}

/// @brief Logs a warning message; the call site is recorded automatically.
/// @param[in] format  compile-time checked format string.
/// @param[in] args    arguments referenced by @p format.
/// @tparam Args  the types of @p args.
template<typename... Args>
void warn(FormatWithLocation<std::type_identity_t<Args>...> format, Args &&... args)
{
    Logger::instance().log(Level::WARN, format.location, format.format, std::forward<Args>(args)...);
}

/// @brief Logs an error message; the call site is recorded automatically.
/// @param[in] format  compile-time checked format string.
/// @param[in] args    arguments referenced by @p format.
/// @tparam Args  the types of @p args.
template<typename... Args>
void error(FormatWithLocation<std::type_identity_t<Args>...> format, Args &&... args)
{
    Logger::instance().log(Level::ERROR, format.location, format.format, std::forward<Args>(args)...);
}

/// @brief Logs a critical message; the call site is recorded automatically.
/// @param[in] format  compile-time checked format string.
/// @param[in] args    arguments referenced by @p format.
/// @tparam Args  the types of @p args.
template<typename... Args>
void critical(FormatWithLocation<std::type_identity_t<Args>...> format, Args &&... args)
{
    Logger::instance().log(Level::CRITICAL, format.location, format.format, std::forward<Args>(args)...);
}

} // namespace gfc::log
