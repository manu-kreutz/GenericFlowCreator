module;

// std headers
#include <source_location>

// 3rd party headers
#include "spdlog/spdlog.h"

// modules
export module utils:log_macros;

import :logger;


export template<typename... Args>
void LOG_TRACE(const spdlog::format_string_t<Args...> fmt, Args&&... args)
{
    gfc::utils::Logger::get().log(spdlog::level::trace, std::source_location::current(), fmt, std::forward<Args>(args)...);
}


export template<typename... Args>
void LOG_DEBUG(const spdlog::format_string_t<Args...> fmt, Args&&... args)
{
    gfc::utils::Logger::get().log(spdlog::level::debug, std::source_location::current(), fmt, std::forward<Args>(args)...);
}


export template<typename... Args>
void LOG_INFO(const spdlog::format_string_t<Args...> fmt, Args&&... args)
{
    gfc::utils::Logger::get().log(spdlog::level::info, std::source_location::current(), fmt, std::forward<Args>(args)...);
}


export template<typename... Args>
void LOG_WARN(const spdlog::format_string_t<Args...> fmt, Args&&... args)
{
    gfc::utils::Logger::get().log(spdlog::level::warn, std::source_location::current(), fmt, std::forward<Args>(args)...);
}


export template<typename... Args>
void LOG_ERROR(const spdlog::format_string_t<Args...> fmt, Args&&... args)
{
    gfc::utils::Logger::get().log(spdlog::level::err, std::source_location::current(), fmt, std::forward<Args>(args)...);
}


export template<typename... Args>
void LOG_CRITICAL(const spdlog::format_string_t<Args...> fmt, Args&&... args)
{
    gfc::utils::Logger::get().log(spdlog::level::critical, std::source_location::current(), fmt, std::forward<Args>(args)...);
}
