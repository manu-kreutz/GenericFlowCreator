#include <cstdio>  // std::fputs, stderr (no-throw error output)
#include <cstdlib> // EXIT_SUCCESS, EXIT_FAILURE (macros are not exported by the std module)

import std;
import gfc.core;

/// @brief Entry point of the GUI (placeholder until the GUI is implemented).
/// @return the process exit code.
int main()
{
    try
    {
        namespace build_info = gfc::core::build_info;
        gfc::log::info("{} {} started", build_info::PROJECT_NAME, build_info::VERSION);
        std::println("{} {} - the GUI is not implemented yet.", build_info::PROJECT_NAME, build_info::VERSION);
        gfc::log::info("{} stopped", build_info::PROJECT_NAME);
        return EXIT_SUCCESS;
    }
    catch (const std::exception & exception)
    {
        static_cast<void>(std::fputs("fatal error: ", stderr));
        static_cast<void>(std::fputs(exception.what(), stderr));
        static_cast<void>(std::fputs("\n", stderr));
    }
    catch (...)
    {
        static_cast<void>(std::fputs("fatal error: unknown exception\n", stderr));
    }
    return EXIT_FAILURE;
}
