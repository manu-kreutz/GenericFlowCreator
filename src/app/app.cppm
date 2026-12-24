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
    if (!file.is_open())
    {
        return std::unexpected{ fileError(path, "cannot open file for reading") };
    }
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

/// @brief Writes a flow with the format matching the file extension. If that fails, an existing file keeps
/// its content (see core::replaceFile).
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
    if (!core::replaceFile(path, text))
    {
        return std::unexpected{ fileError(path, "cannot write file") };
    }
    return {};
}

/// @brief Lists what a folder contains, without its sub-folders' content.
/// @param[in] folder  the folder.
/// @return the entries, sorted by path, or why the folder cannot be read.
[[nodiscard]] std::expected<std::vector<std::filesystem::directory_entry>, std::error_code> entriesOf(const std::filesystem::path & folder)
{
    std::error_code error;
    std::vector<std::filesystem::directory_entry> entries;
    // increment(error) instead of a range-for, whose ++ throws when reading the folder fails.
    for (std::filesystem::directory_iterator entry{ folder, error }; !error && entry != std::filesystem::directory_iterator{};
         entry.increment(error))
    {
        entries.push_back(*entry);
    }
    if (error)
    {
        return std::unexpected{ error };
    }
    std::ranges::sort(entries);
    return entries;
}

/// @brief Tells whether a folder entry is a file with a supported extension.
/// @param[in] entry    the folder entry.
/// @param[in] formats  the supported formats.
/// @return true for such a file, or a link to one.
[[nodiscard]] bool isSupportedFile(const std::filesystem::directory_entry & entry, const data::FormatSet & formats)
{
    std::error_code error;
    return entry.is_regular_file(error) && formats.forPath(entry.path()).has_value();
}

/// @brief Lists the files with a supported extension below a directory. Links to folders are not followed.
/// @param[in] directory        the directory, searched recursively.
/// @param[in] formats          the supported formats.
/// @param[in,out] diagnostics  receives an error for every folder that cannot be read.
/// @return the files of all readable folders, sorted.
[[nodiscard]] std::vector<std::filesystem::path>
    filesBelow(const std::filesystem::path & directory, const data::FormatSet & formats, core::Diagnostics & diagnostics)
{
    std::vector<std::filesystem::path> found;
    std::vector<std::filesystem::path> pending;
    pending.push_back(directory);
    while (!pending.empty())
    {
        const std::filesystem::path folder = std::move(pending.back());
        pending.pop_back();
        const auto entries = entriesOf(folder);
        if (!entries.has_value())
        {
            diagnostics.push_back(fileError(folder, std::format("cannot read folder: {}", entries.error().message())));
            continue;
        }
        for (const std::filesystem::directory_entry & entry : *entries)
        {
            std::error_code error;
            if (entry.is_directory(error) && !entry.is_symlink(error))
            {
                pending.push_back(entry.path());
            }
            else if (isSupportedFile(entry, formats))
            {
                found.push_back(entry.path());
            }
        }
    }
    std::ranges::sort(found);
    return found;
}

/// @brief Expands files and directories (recursively) into the sorted list of files with a supported extension.
/// @param[in] paths        files and directories.
/// @param[in] formats      the supported formats.
/// @param[in,out] diagnostics  receives an error for every path that does not exist and every folder
///                             that cannot be read.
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
            files.append_range(filesBelow(path, formats, diagnostics));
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

/// @brief The ids of the libraries a flow document names in its "libraries" member.
/// @param[in] document  the flow document.
/// @return the ids; members that are no strings are left out (decoding the flow reports them).
[[nodiscard]] std::vector<std::string> namedLibraries(const Document & document)
{
    std::vector<std::string> ids;
    if (const auto libraries = document.content.find("libraries").and_then(&data::Value::asArray); libraries.has_value())
    {
        for (const data::Value & element : *libraries)
        {
            if (const auto id = element.asString(); id.has_value())
            {
                ids.push_back(*id);
            }
        }
    }
    return ids;
}

/// @brief Warns about libraries whose types a flow uses although its document does not name them: such a flow
/// loads only together with these libraries, not on its own. The loaded flow names them, so saving it
/// repairs the file.
/// @param[in,out] workspace  the workspace; receives one warning per library.
/// @param[in] document       the flow document.
/// @param[in] flow           the flow decoded from it.
void reportUnnamedLibraries(Workspace & workspace, const Document & document, const model::Flow & flow)
{
    const core::Location whole_document{ .source = document.path.string(), .pointer = {}, .column = std::nullopt };
    const core::Location location = whole_document.child("libraries");
    const std::vector<std::string> named = namedLibraries(document);
    for (const std::string & id : flow.libraries)
    {
        if (!std::ranges::contains(named, id))
        {
            std::string message = std::format("library '{}' is used but not listed", id);
            workspace.diagnostics.push_back(core::warning(location, std::move(message)));
        }
    }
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
    reportUnnamedLibraries(workspace, document, *flow);
    workspace.flows.emplace_back(document.path, std::move(*flow));
}

/// @brief Lists the files with a supported extension directly in a folder (not in its sub-folders).
/// @param[in] folder   the folder.
/// @param[in] formats  the supported formats.
/// @return the files, sorted; none if the folder cannot be read.
[[nodiscard]] std::vector<std::filesystem::path> filesIn(const std::filesystem::path & folder, const data::FormatSet & formats)
{
    const auto supported = [&formats](const std::filesystem::directory_entry & entry)
    {
        return isSupportedFile(entry, formats);
    };
    const auto path_of = [](const std::filesystem::directory_entry & entry)
    {
        return entry.path();
    };
    const auto entries = entriesOf(folder).value_or({});
    return entries | std::views::filter(supported) | std::views::transform(path_of) | std::ranges::to<std::vector>();
}

/// @brief The path that identifies a file however it was named (relative, with "..", through links).
/// @param[in] file  the file.
/// @return its canonical path, or its absolute normal path if that cannot be determined.
[[nodiscard]] std::filesystem::path fileIdentity(const std::filesystem::path & file)
{
    std::error_code error;
    std::filesystem::path canonical = std::filesystem::weakly_canonical(file, error);
    return error ? std::filesystem::absolute(file, error).lexically_normal() : canonical;
}

/// @brief The id of a library document.
/// @param[in] document  the library document.
/// @return the "id" of its "library" object, or std::nullopt if it has none.
[[nodiscard]] std::optional<std::string> libraryId(const Document & document)
{
    const auto id_of = [](const data::Value & library)
    {
        return library.find("id");
    };
    const auto id = document.content.find("library").and_then(id_of).and_then(&data::Value::asString);
    return id.has_value() ? std::optional<std::string>{ *id } : std::nullopt;
}

/// @brief Lists the files that may hold the libraries of a flow: those in the flow's own folder, then those in
/// the folder "libraries" next to it (flows/plan.json finds libraries/power.json). Sub-folders are left out.
/// @param[in] flow     the path of the flow.
/// @param[in] formats  the supported formats.
/// @return the files, sorted within each folder.
[[nodiscard]] std::vector<std::filesystem::path> libraryCandidates(const std::filesystem::path & flow, const data::FormatSet & formats)
{
    const std::filesystem::path folder = flow.parent_path().empty() ? std::filesystem::path{ "." } : flow.parent_path();
    std::vector<std::filesystem::path> files = filesIn(folder, formats);
    files.append_range(filesIn((folder / ".." / "libraries").lexically_normal(), formats));
    return files;
}

/// @brief Loads the libraries a flow names but that are not loaded yet from the flow's surroundings (see
/// libraryCandidates()), so that a flow opened on its own finds its libraries. Files that are loaded
/// already are not read again; a library that is not found stays missing and decoding the flow reports it.
/// @param[in,out] workspace  the workspace; receives the libraries and their errors.
/// @param[in] flow           the flow document.
/// @param[in] formats        the supported formats.
/// @param[in,out] loaded     the files read so far (canonical); receives the files read here.
void loadNeighbourLibraries(Workspace & workspace,
                            const Document & flow,
                            const data::FormatSet & formats,
                            std::set<std::filesystem::path> & loaded)
{
    const auto missing = [&workspace](const std::string & id)
    {
        return !workspace.catalog.findLibrary(id).has_value();
    };
    std::vector<std::string> wanted = namedLibraries(flow) | std::views::filter(missing) | std::ranges::to<std::vector>();
    if (wanted.empty())
    {
        return;
    }
    for (const std::filesystem::path & file : libraryCandidates(flow.path, formats))
    {
        if (wanted.empty() || !loaded.insert(fileIdentity(file)).second)
        {
            continue;
        }
        auto document = readDocument(file, formats);
        if (!document.has_value() || document->kind() != DocumentKind::LIBRARY)
        {
            continue; // not a library: only the files the user named are reported
        }
        const std::optional<std::string> id = libraryId(*document);
        if (!id.has_value())
        {
            continue;
        }
        if (const auto found = std::ranges::find(wanted, *id); found != wanted.end())
        {
            wanted.erase(found);
            addLibraryDocument(workspace, *document);
        }
    }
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
/// order), then every flow against them. A library that a flow names but that none of the paths holds is
/// looked for in the flow's folder and in the folder "libraries" next to that. Documents of unknown kind are reported.
/// @param[in] paths    files and directories.
/// @param[in] formats  the supported formats.
/// @return the loaded catalog and flows with all diagnostics.
[[nodiscard]] Workspace load(std::span<const std::filesystem::path> paths, const data::FormatSet & formats)
{
    Workspace workspace;
    std::vector<Document> flows;
    std::set<std::filesystem::path> loaded;
    for (const std::filesystem::path & file : collectFiles(paths, formats, workspace.diagnostics))
    {
        loaded.insert(fileIdentity(file));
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
        loadNeighbourLibraries(workspace, document, formats, loaded);
    }
    for (const Document & document : flows)
    {
        addFlowDocument(workspace, document);
    }
    return workspace;
}

} // namespace gfc::app
