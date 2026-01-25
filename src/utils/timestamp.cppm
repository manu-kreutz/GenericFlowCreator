module;

// std headers
#include <chrono>
#include <iomanip>
#include <string>
#include <sstream>

// modules
export module utils:timestamp;


namespace gfc::utils {


export std::string getCurrentDateTimestamp(const std::string& format = "%Y_%m_%d_%H-%M-%S") noexcept
{
    const auto time_now = std::chrono::system_clock::now();
    const auto time_as_time_t = std::chrono::system_clock::to_time_t(time_now);

    std::ostringstream stream;
    stream << std::put_time(std::localtime(&time_as_time_t), format.c_str());
    
    return stream.str();
}


} // namespace gfc::utils
