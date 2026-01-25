// std headers
#include <cstdlib>
#include <string>

// modules
import utils;


int main(int argc, char* argv[])
{
    LOG_INFO("Application started with {} arguments.", argc);
    LOG_ERROR("test with {}", 45);
    LOG_WARN("Application is exiting ... forever!");
    
    // Example of using a function from utils:environment
    std::string path = gfc::utils::getEnvVariableValue("PATH", "/usr/bin");
    LOG_INFO("PATH environment variable: {}", path);

    // Example of using a function from utils:timestamp
    std::string current_time = gfc::utils::getCurrentDateTimestamp();
    LOG_INFO("Current timestamp: {}", current_time);
    
    return EXIT_SUCCESS;
}
