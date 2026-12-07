import std;
import gfc.cli;
import gfc.data;
import gfc.io.json;

/// @brief Entry point and composition root of the CLI: the file formats are injected here (ARC-008).
/// @param[in] argc  number of command line arguments, including the program name.
/// @param[in] argv  the command line arguments (C interface, wrapped into a span at once).
/// @return the process exit code.
int main(int argc, char * argv[])
{
    const gfc::data::FormatSet formats{ { gfc::io::json::format() } };
    return gfc::cli::runMain(std::span{ argv, static_cast<std::size_t>(argc) }, { .out = std::cout, .err = std::cerr }, formats);
}
