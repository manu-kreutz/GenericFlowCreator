#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

/// @brief Prints the result of one step.
/// @param[in] step   what was tried.
/// @param[in] works  whether it worked.
/// @param[in] error  the reason if it did not.
void show(const std::string & step, bool works, const std::string & error = std::strerror(errno))
{
    std::cout << (works ? "ok      " : "FAILED  ") << step << (works ? "" : ": " + error) << '\n';
    errno = 0;
}

/// @brief Tries every step of gfc::core::replaceFile on its own, to find the one that fails on Windows.
/// @return 0; the results are in the output.
int main()
{
    const fs::path folder = fs::temp_directory_path() / "gfc_save_steps";
    fs::remove_all(folder);
    fs::create_directories(folder);
    std::error_code error;
    const fs::path canonical = fs::weakly_canonical(folder / "new.json", error);
    show("weakly_canonical: " + folder.string() + " -> " + canonical.string(), !error, error.message());
    show("binary", std::ofstream{ folder / "1", std::ios::binary }.is_open());
    show("noreplace", std::ofstream{ folder / "2", std::ios::noreplace }.is_open());
    show("binary | noreplace", std::ofstream{ folder / "3", std::ios::binary | std::ios::noreplace }.is_open());
    show("out | binary | noreplace", std::ofstream{ folder / "4", std::ios::out | std::ios::binary | std::ios::noreplace }.is_open());
    show("binary | noreplace, narrow name", std::ofstream{ (folder / "5").string(), std::ios::binary | std::ios::noreplace }.is_open());
    show("binary | noreplace, name with dot", std::ofstream{ folder / ".gfc-1.tmp", std::ios::binary | std::ios::noreplace }.is_open());
    for (const char * mode : { "wx", "wbx", "wxb" })
    {
        std::FILE * const file = std::fopen((folder / mode).string().c_str(), mode);
        show(std::string{ "fopen " } + mode, file != nullptr);
        if (file != nullptr)
        {
            std::fclose(file);
        }
    }
    show("append to existing", std::ofstream{ folder / "1", std::ios::binary | std::ios::app }.is_open());
    fs::permissions(folder / "1", fs::status(folder / "1").permissions(), error);
    show("permissions", !error, error.message());
    fs::rename(folder / "1", folder / "renamed", error);
    show("rename to a new name", !error, error.message());
    std::ofstream{ folder / "old" } << "old";
    fs::rename(folder / "renamed", folder / "old", error);
    show("rename over an existing file", !error, error.message());
    fs::remove_all(folder);
}
