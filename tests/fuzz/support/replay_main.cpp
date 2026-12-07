// Replay driver for fuzz targets (TST-004): runs LLVMFuzzerTestOneInput on every file of the given
// files/directories, so the corpus is executed as a regular test in every non-fuzzing build.
#include <cstdint>
#include <cstdio> // stderr (macros are not exported by the std module)
#include <cstdlib>

import std;

// Provided by the fuzz target.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t * data, std::size_t size);

namespace {

/// @brief Runs the fuzz target on the content of one file.
/// @param[in] file  the corpus file.
void runFile(const std::filesystem::path & file)
{
    std::ifstream stream{ file, std::ios::binary };
    const auto content = std::ranges::subrange{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} }
                         | std::views::transform(
                             [](char byte)
                             {
                                 return static_cast<std::uint8_t>(byte);
                             })
                         | std::ranges::to<std::vector<std::uint8_t>>();
    static_cast<void>(LLVMFuzzerTestOneInput(content.data(), content.size()));
}

} // namespace

/// @brief Replays fuzz corpora: runs the fuzz target on every given file and on every file of the given directories.
/// @param[in] argc  number of command line arguments, including the program name.
/// @param[in] argv  the files and directories to replay.
/// @return EXIT_SUCCESS if at least one input was replayed, EXIT_FAILURE otherwise.
int main(int argc, char * argv[])
try
{
    std::size_t count = 0;
    for (const std::string_view argument : std::span{ argv, static_cast<std::size_t>(argc) } | std::views::drop(1))
    {
        const std::filesystem::path path{ argument };
        if (std::filesystem::is_directory(path))
        {
            for (const auto & entry : std::filesystem::directory_iterator{ path })
            {
                runFile(entry.path());
                ++count;
            }
        }
        else
        {
            runFile(path);
            ++count;
        }
    }
    std::println("replayed {} input(s)", count);
    return count > 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
catch (const std::exception & exception)
{
    // fputs instead of std::println: the handler itself must not throw. A failed write to stderr
    // cannot be reported anywhere, so its result is ignored.
    static_cast<void>(std::fputs("replay failed: ", stderr));
    static_cast<void>(std::fputs(exception.what(), stderr));
    static_cast<void>(std::fputs("\n", stderr));
    return EXIT_FAILURE;
}
catch (...)
{
    static_cast<void>(std::fputs("replay failed: unknown exception\n", stderr));
    return EXIT_FAILURE;
}
