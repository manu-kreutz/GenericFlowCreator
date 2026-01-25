module;

// std headers
#include <memory>
#include <string>
#include <filesystem>
#include <source_location>

// 3rd party headers
#include "spdlog/spdlog.h"
#include "spdlog/sinks/basic_file_sink.h"

// local headers
#include "env_constants.hpp"

// modules
export module utils:logger;

import :timestamp;
import :environment;


namespace gfc::utils {


export class Logger {
public:
    Logger(Logger&&) noexcept = default; // Default move constructor
    Logger& operator=(Logger&&) noexcept = default; // Default move assignment operator

    Logger(const Logger&) = delete; // Delete copy constructor
    Logger& operator=(const Logger&) = delete; // Delete copy assignment operator

    static Logger& get();

    template<typename... Args>
    void log(const spdlog::level::level_enum log_level, const std::source_location& location, const spdlog::format_string_t<Args...>& fmt, Args&&... args)
    {
        _logger->log(spdlog::source_loc{location.file_name(), static_cast<int>(location.line()), location.function_name()}, log_level, fmt, std::forward<Args>(args)...);
    }

private:
     Logger();
    ~Logger() = default;

    std::filesystem::path getLogFilePath() const;
    
    std::shared_ptr<spdlog::logger> _logger{ nullptr };
};


Logger& Logger::get()
{
    static Logger instance;
    return instance;
}


Logger::Logger()
{
    const std::filesystem::path log_path = getLogFilePath();

    auto file_sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(log_path, true);
    file_sink->set_level(spdlog::level::trace);
    file_sink->set_pattern("[%T.%e] [%l] [%s:%#] -> %v");

    _logger = std::make_shared<spdlog::logger>("GenericFlowCreator", file_sink);
    _logger->flush_on(spdlog::level::trace);

    spdlog::register_logger(_logger);
}


std::filesystem::path Logger::getLogFilePath() const
{
    const std::string default_log_path = gfc::utils::environment::DEFAULT_LOG_FILE_PATH.data() + getCurrentDateTimestamp() + "_gfc.log";
    const std::string env_gfc_log_path = gfc::utils::getEnvVariableValue("GFC_LOG_PATH", default_log_path);

    try
    {
        const std::filesystem::path env_path(env_gfc_log_path);

        if (env_path.has_parent_path())
        {
            std::filesystem::create_directories(env_path.parent_path());
        }

        if (!env_path.has_filename())
        {
            return {env_gfc_log_path + "/" + getCurrentDateTimestamp() + "_gfc.log"};
        }
        else
        {
            return {env_gfc_log_path};
        }
    }
    catch (const std::filesystem::filesystem_error& e)
    {
        return default_log_path;
    }
}


} // namespace gfc::utils
