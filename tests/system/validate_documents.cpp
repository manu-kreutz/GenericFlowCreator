import std;
import gfc.cli;
import gfc.data;
import gfc.io.json;

namespace {

/// @brief Does what `gfc-cli validate` does.
/// @param[in] files    the files of the call, separated by tabs.
/// @param[in] formats  the supported file formats.
/// @return the messages and the exit code.
[[nodiscard]] gfc::cli::Report validate(std::string_view files, const gfc::data::FormatSet & formats)
{
    std::vector<std::string_view> arguments{ "validate" };
    for (const auto file : files | std::views::split('\t'))
    {
        arguments.emplace_back(file);
    }
    return gfc::cli::run(arguments, formats);
}

} // namespace

/// @brief Does the same as many calls of `gfc-cli validate`, but starts only once; compare_schemas.py needs thousands.
/// @details Every line of the standard input names the files of one call, separated by tabs. The answer to it is what
///          gfc-cli prints as errors, then a line with the character "record separator" (0x1E) and the exit code.
/// @return 0, or 1 after an exception.
int main()
{
    try
    {
        const gfc::data::FormatSet formats{ { gfc::io::json::format() } };
        std::string line;
        while (std::getline(std::cin, line))
        {
            const gfc::cli::Report report = validate(line, formats);
            std::print(std::cout, "{}\n\x1E{}\n", report.err, std::to_underlying(report.exit_code));
        }
        return 0;
    }
    catch (const std::exception & error)
    {
        std::cerr << "validate_documents: " << error.what() << '\n'; // unlike std::println this does not throw
        return 1;
    }
}
