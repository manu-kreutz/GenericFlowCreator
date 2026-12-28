/// @file
/// @brief How documents name the libraries they need: by id, or by id and the version they were made with.
export module gfc.model:library_reference;

import std;
import gfc.core;
import gfc.data;
import :definitions;
import :reader;

export namespace gfc::model {

/// @brief A library named by another document.
struct LibraryReference
{
    std::string id;      ///< Id of the library, e.g. `power.events`.
    std::string version; ///< The version the document was made with; empty if it names none, so every version fits.

    /// @brief Compares two references member by member.
    /// @param[in] other  the other reference.
    /// @return true if both name the same version of the same library.
    [[nodiscard]] bool operator==(const LibraryReference & other) const = default;
};

} // namespace gfc::model

namespace gfc::model::detail {

/// @brief Reads one library reference: `"power.events"` or `{ "id": "power.events", "version": "0.2.0" }`.
/// @param[in] parent  the document that names the library; receives the errors.
/// @param[in] value   the text or object.
/// @param[in] here    where it is.
/// @return the reference, or std::nullopt if it has no id.
[[nodiscard]] std::optional<LibraryReference> readReference(ObjectReader & parent, const data::Value & value, const core::Location & here)
{
    if (const auto id = value.asString())
    {
        return LibraryReference{ .id = std::string{ *id }, .version = {} };
    }
    if (!value.asObject().has_value())
    {
        parent.report(here, std::format("expected a string or an object, got {}", data::typeName(value)));
        return std::nullopt;
    }
    ObjectReader reader = parent.child(value, here);
    auto id = reader.string("id", Presence::REQUIRED);
    std::string version = readVersion(reader, Presence::OPTIONAL).value_or("");
    reader.finish();
    if (!id.has_value())
    {
        return std::nullopt;
    }
    return LibraryReference{ .id = std::move(*id), .version = std::move(version) };
}

/// @brief Names a referenced library in a message.
/// @param[in] library  the reference.
/// @return its id in quotes, followed by the version if it names one, e.g. `'power.events' 0.2.0`.
[[nodiscard]] std::string referenceText(const LibraryReference & library)
{
    return library.version.empty() ? std::format("'{}'", library.id) : std::format("'{}' {}", library.id, library.version);
}

/// @brief A library reference and its place in the document.
struct LocatedReference
{
    LibraryReference library; ///< The reference.
    core::Location location;  ///< Where it is.
};

/// @brief Reads an array of library references.
/// @param[in,out] root   the document; receives the errors.
/// @param[in] key        the member with the array.
/// @param[in] presence   whether a missing member is an error.
/// @return the references that have an id, in order.
[[nodiscard]] std::vector<LocatedReference> readLibraryReferences(ObjectReader & root, std::string_view key, Presence presence)
{
    std::vector<LocatedReference> references;
    const auto elements = root.array(key, presence);
    if (!elements.has_value())
    {
        return references;
    }
    for (const auto [index, element] : core::indexed(*elements))
    {
        core::Location location = root.at(key).child(index);
        if (auto library = readReference(root, element, location))
        {
            references.push_back({ .library = std::move(*library), .location = std::move(location) });
        }
    }
    return references;
}

/// @brief Reads an array of library references from a document that has not been checked yet.
/// @param[in] document  the document.
/// @param[in] key       the member with the array.
/// @param[in] source    file path or name for the locations.
/// @return the references that have an id; whatever else is wrong is left to the decoder to report.
[[nodiscard]] std::vector<LocatedReference>
    peekLibraryReferences(const data::Value & document, std::string_view key, std::string_view source)
{
    core::Location whole_document{ .source = std::string{ source }, .pointer = {}, .column = std::nullopt };
    ObjectReader root{ document, std::move(whole_document), std::make_shared<core::Diagnostics>() };
    return readLibraryReferences(root, key, Presence::OPTIONAL);
}

/// @brief Tells whether a loaded library can stand in for the version a document was made with.
/// @param[in] library  the loaded library.
/// @param[in] wanted   the reference in the document.
/// @return true if it fits, see core::isCompatible(), or if there is nothing to compare.
[[nodiscard]] bool versionFits(const Library & library, const LibraryReference & wanted)
{
    const auto available_version = core::parseVersion(library.version);
    const auto wanted_version = core::parseVersion(wanted.version);
    return !available_version.has_value() || !wanted_version.has_value() || core::isCompatible(*available_version, *wanted_version);
}

} // namespace gfc::model::detail
