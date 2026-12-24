import std;
import gfc.data;
import gfc.gui.desktop;
import gfc.io.json;

/// @brief Entry point and composition root of the GUI: the file formats are injected here (ARC-008); the
/// window and rendering backends are wired in gfc.gui.desktop.
/// @param[in] argc  number of command line arguments, including the program name.
/// @param[in] argv  the command line arguments: options, and files and folders to open.
/// @return the process exit code.
int main(int argc, char * argv[])
{
    const gfc::data::FormatSet formats{ { gfc::io::json::format() } };
    const std::span arguments{ argv, static_cast<std::size_t>(argc) };
    return gfc::gui::runMain(arguments, formats);
}
