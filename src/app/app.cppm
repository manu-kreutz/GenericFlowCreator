/// Application services shared by all front-ends (CLI, GUI): finding, loading, validating and saving
/// documents. Front-ends inject the supported file formats, so this module depends on no format.
export module gfc.app;

import std;
import gfc.core;
import gfc.data;
import gfc.model;

export namespace gfc::app {

/// Bytes in a mebibyte (MiB).
inline constexpr std::uintmax_t BYTES_PER_MEBIBYTE = std::uintmax_t{ 1024 } * 1024;

/// Largest file that is read, in bytes: 16 MiB.
inline constexpr std::uintmax_t MAX_FILE_SIZE = 16 * BYTES_PER_MEBIBYTE;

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

/// @brief Builds an error that refers to a whole file.
/// @param[in] path     the file.
/// @param[in] message  what is wrong.
/// @return the diagnostic.
[[nodiscard]] core::Diagnostic fileError(const std::filesystem::path & path, std::string message)
{
    const core::Location location{ .source = path.string(), .pointer = {}, .column = std::nullopt };
    return core::error(location, std::move(message));
}

/// @brief Reads a whole text file.
/// @param[in] path  the file.
/// @return its content, or a diagnostic if it cannot be read or exceeds MAX_FILE_SIZE.
[[nodiscard]] std::expected<std::string, core::Diagnostic> readFile(const std::filesystem::path & path)
{
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error)
    {
        return std::unexpected{ fileError(path, std::format("cannot read file: {}", error.message())) };
    }
    if (size > MAX_FILE_SIZE)
    {
        return std::unexpected{ fileError(path, std::format("file is larger than {} bytes", MAX_FILE_SIZE)) };
    }
    std::ifstream file{ path, std::ios::binary };
    std::string content{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
    if (file.bad()) // GCOVR_EXCL_BR_LINE: I/O errors after a successful open cannot be provoked in tests
    {
        return std::unexpected{
            fileError(path, "cannot read file")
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
        return std::unexpected{ fileError(path, "unsupported file extension") };
    }
    const auto parse = [&](const std::string & text)
    {
        return format->parse(text, path.string());
    };
    const auto to_document = [&](data::Value content)
    {
        return Document{ .path = path, .content = std::move(content) };
    };
    return readFile(path).and_then(parse).transform(to_document);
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
    const auto format = formats.forPath(path);
    if (!format.has_value())
    {
        return std::unexpected{ fileError(path, "unsupported file extension") };
    }
    const data::Value document = model::encodeFlow(catalog, flow);
    const std::string text = format->write(document);
    std::ofstream file{ path, std::ios::binary | std::ios::trunc };
    file << text;
    file.close();
    if (!file)
    {
        return std::unexpected{ fileError(path, "cannot write file") };
    }
    return {};
}

/// @brief Lists the files with a supported extension below a directory.
/// @param[in] directory  the directory, searched recursively.
/// @param[in] formats    the supported formats.
/// @return the files, sorted.
[[nodiscard]] std::vector<std::filesystem::path> filesBelow(const std::filesystem::path & directory, const data::FormatSet & formats)
{
    std::error_code error;
    std::vector<std::filesystem::path> found;
    for (const auto & entry : std::filesystem::recursive_directory_iterator{ directory, error })
    {
        if (entry.is_regular_file() && formats.forPath(entry.path()).has_value())
        {
            found.push_back(entry.path());
        }
    }
    std::ranges::sort(found);
    return found;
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
            files.append_range(filesBelow(path, formats));
        }
        else if (std::filesystem::is_regular_file(path, error))
        {
            files.push_back(path);
        }
        else
        {
            diagnostics.push_back(fileError(path, "no such file or directory"));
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

/// @brief Adds a library document to the workspace's catalog, or its errors to the diagnostics.
/// @param[in,out] workspace  the workspace.
/// @param[in] document       the library document.
void addLibraryDocument(Workspace & workspace, const Document & document)
{
    ++workspace.library_count;
    auto catalog = model::addLibrary(workspace.catalog, document.content, document.path.string());
    if (!catalog.has_value())
    {
        std::ranges::move(catalog.error(), std::back_inserter(workspace.diagnostics));
        return;
    }
    workspace.catalog = std::move(*catalog);
}

/// @brief Decodes a flow document against the workspace's catalog and adds the flow, or its errors.
/// @param[in,out] workspace  the workspace.
/// @param[in] document       the flow document.
void addFlowDocument(Workspace & workspace, const Document & document)
{
    auto flow = model::decodeFlow(workspace.catalog, document.content, document.path.string());
    if (!flow.has_value())
    {
        std::ranges::move(flow.error(), std::back_inserter(workspace.diagnostics));
        return;
    }
    workspace.flows.emplace_back(document.path, std::move(*flow));
}

/// @brief Builds the error for a document of unknown kind.
/// @param[in] document  the document.
/// @return the diagnostic, located at its "format" member.
[[nodiscard]] core::Diagnostic unknownKind(const Document & document)
{
    const core::Location location{ .source = document.path.string(), .pointer = "/format", .column = std::nullopt };
    std::string message = std::format("not a GFC document: 'format' must be '{}' or '{}'", model::LIBRARY_FORMAT, model::FLOW_FORMAT);
    return core::error(location, std::move(message));
}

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
            addLibraryDocument(workspace, *document);
            break;
        case DocumentKind::FLOW:
            ++workspace.flow_count;
            flows.push_back(std::move(*document));
            break;
        case DocumentKind::UNKNOWN:
            workspace.diagnostics.push_back(unknownKind(*document));
            break;
        }
    }
    for (const Document & document : flows)
    {
        addFlowDocument(workspace, document);
    }
    return workspace;
}

} // namespace gfc::app
