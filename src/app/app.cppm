/// Application services shared by all front-ends (CLI, GUI): finding, loading, validating and saving
/// documents. Front-ends inject the supported file formats, so this module depends on no format.
export module gfc.app;

import std;
import gfc.core;
import gfc.data;
import gfc.model;

export namespace gfc::app {

/// Largest file that is read, in bytes.
inline constexpr std::uintmax_t MAX_FILE_SIZE = std::uintmax_t{ 16 } * 1024 * 1024;

/// What a document contains, according to its "format" member.
enum class DocumentKind : std::uint8_t
{
    LIBRARY,
    FLOW,
    UNKNOWN,
};

/// A parsed document and where it came from.
struct Document
{
    std::filesystem::path path; ///< The file.
    data::Value content;        ///< The parsed content.

    /// @brief Classifies the document by its "format" member.
    /// @return the kind of the document.
    [[nodiscard]] DocumentKind kind() const
    {
        const auto format = content.find("format").and_then(&data::Value::asString);
        if (format == model::LIBRARY_FORMAT)
        {
            return DocumentKind::LIBRARY;
        }
        if (format == model::FLOW_FORMAT)
        {
            return DocumentKind::FLOW;
        }
        return DocumentKind::UNKNOWN;
    }
};

/// @brief Reads a whole text file.
/// @param[in] path  the file.
/// @return its content, or a diagnostic if it cannot be read or exceeds MAX_FILE_SIZE.
[[nodiscard]] std::expected<std::string, core::Diagnostic> readFile(const std::filesystem::path & path)
{
    const core::Location location{ .source = path.string(), .pointer = {}, .column = std::nullopt };
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error)
    {
        return std::unexpected{ core::error(location, std::format("cannot read file: {}", error.message())) };
    }
    if (size > MAX_FILE_SIZE)
    {
        return std::unexpected{ core::error(location, std::format("file is larger than {} bytes", MAX_FILE_SIZE)) };
    }
    std::ifstream file{ path, std::ios::binary };
    std::string content{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
    if (file.bad()) // GCOVR_EXCL_BR_LINE: I/O errors after a successful open cannot be provoked in tests
    {
        return std::unexpected{
            core::error(location, "cannot read file")
        }; // GCOVR_EXCL_LINE: I/O errors after a successful open cannot be provoked in tests
    }
    return content;
}

/// @brief Reads and parses a document with the format matching its extension.
/// @param[in] path     the file.
/// @param[in] formats  the supported formats.
/// @return the document, or a diagnostic.
[[nodiscard]] std::expected<Document, core::Diagnostic> readDocument(const std::filesystem::path & path, const data::FormatSet & formats)
{
    const auto format = formats.forPath(path);
    if (!format.has_value())
    {
        return std::unexpected{ core::error({ .source = path.string(), .pointer = {}, .column = std::nullopt },
                                            "unsupported file extension") };
    }
    return readFile(path)
        .and_then(
            [&](const std::string & text)
            {
                return format->parse(text, path.string());
            })
        .transform(
            [&](data::Value content)
            {
                return Document{ .path = path, .content = std::move(content) };
            });
}

/// @brief Writes a flow with the format matching the file extension.
/// @param[in] path     the target file.
/// @param[in] catalog  the loaded libraries.
/// @param[in] flow     the flow.
/// @param[in] formats  the supported formats.
/// @return nothing, or a diagnostic if the file cannot be written.
[[nodiscard]] std::expected<void, core::Diagnostic>
    saveFlow(const std::filesystem::path & path, const model::Catalog & catalog, const model::Flow & flow, const data::FormatSet & formats)
{
    const core::Location location{ .source = path.string(), .pointer = {}, .column = std::nullopt };
    const auto format = formats.forPath(path);
    if (!format.has_value())
    {
        return std::unexpected{ core::error(location, "unsupported file extension") };
    }
    std::ofstream file{ path, std::ios::binary | std::ios::trunc };
    file << format->write(model::encodeFlow(catalog, flow));
    file.close();
    if (!file)
    {
        return std::unexpected{ core::error(location, "cannot write file") };
    }
    return {};
}

/// @brief Expands files and directories (recursively) into the sorted list of files with a supported extension.
/// @param[in] paths        files and directories.
/// @param[in] formats      the supported formats.
/// @param[in,out] diagnostics  receives an error for every path that does not exist.
/// @return the files.
[[nodiscard]] std::vector<std::filesystem::path>
    collectFiles(std::span<const std::filesystem::path> paths, const data::FormatSet & formats, core::Diagnostics & diagnostics)
{
    std::vector<std::filesystem::path> files;
    for (const std::filesystem::path & path : paths)
    {
        std::error_code error;
        if (std::filesystem::is_directory(path, error))
        {
            std::vector<std::filesystem::path> found;
            for (const auto & entry : std::filesystem::recursive_directory_iterator{ path, error })
            {
                if (entry.is_regular_file() && formats.forPath(entry.path()).has_value())
                {
                    found.push_back(entry.path());
                }
            }
            std::ranges::sort(found);
            files.insert(files.end(), found.begin(), found.end());
        }
        else if (std::filesystem::is_regular_file(path, error))
        {
            files.push_back(path);
        }
        else
        {
            diagnostics.push_back(
                core::error({ .source = path.string(), .pointer = {}, .column = std::nullopt }, "no such file or directory"));
        }
    }
    return files;
}

/// The result of loading documents.
struct Workspace
{
    model::Catalog catalog;                                           ///< All libraries that loaded without errors.
    std::vector<std::pair<std::filesystem::path, model::Flow>> flows; ///< All flows that loaded without errors.
    core::Diagnostics diagnostics;                                    ///< Everything that went wrong.
    std::size_t library_count{};                                      ///< Number of library documents found.
    std::size_t flow_count{};                                         ///< Number of flow documents found.
};

/// @brief Loads libraries and flows from files and directories (CLI-002): all libraries first (in path
/// order), then every flow against them. Documents of unknown kind are reported.
/// @param[in] paths    files and directories.
/// @param[in] formats  the supported formats.
/// @return the loaded catalog and flows with all diagnostics.
[[nodiscard]] Workspace load(std::span<const std::filesystem::path> paths, const data::FormatSet & formats)
{
    Workspace workspace;
    std::vector<Document> flows;
    for (const std::filesystem::path & file : collectFiles(paths, formats, workspace.diagnostics))
    {
        auto document = readDocument(file, formats);
        if (!document.has_value())
        {
            workspace.diagnostics.push_back(std::move(document.error()));
            continue;
        }
        switch (document->kind()) // GCOVR_EXCL_BR_LINE: exhaustive switch over an enum class, out-of-range values cannot occur
        {
        case DocumentKind::LIBRARY:
            {
                ++workspace.library_count;
                auto catalog = model::addLibrary(workspace.catalog, document->content, file.string());
                if (catalog.has_value())
                {
                    workspace.catalog = std::move(*catalog);
                }
                else
                {
                    std::ranges::move(catalog.error(), std::back_inserter(workspace.diagnostics));
                }
                break;
            }
        case DocumentKind::FLOW:
            ++workspace.flow_count;
            flows.push_back(std::move(*document));
            break;
        case DocumentKind::UNKNOWN:
            workspace.diagnostics.push_back(
                core::error({ .source = file.string(), .pointer = "/format", .column = std::nullopt },
                            std::format("not a GFC document: 'format' must be '{}' or '{}'", model::LIBRARY_FORMAT, model::FLOW_FORMAT)));
            break;
        }
    }
    for (const Document & document : flows)
    {
        auto flow = model::decodeFlow(workspace.catalog, document.content, document.path.string());
        if (flow.has_value())
        {
            workspace.flows.emplace_back(document.path, std::move(*flow));
        }
        else
        {
            std::ranges::move(flow.error(), std::back_inserter(workspace.diagnostics));
        }
    }
    return workspace;
}

} // namespace gfc::app
