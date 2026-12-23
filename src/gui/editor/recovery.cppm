// The unsaved changes of a session as a document of gfc.data, so that they can be stored while the user works
// and restored after a crash (GUI-010). A recovery file is untrusted input like every other file (GUI-006).
export module gfc.editor:recovery;

import std;
import gfc.core;
import gfc.data;

export namespace gfc::editor {

/// Value of "format" in a recovery document.
inline constexpr std::string_view RECOVERY_FORMAT = "gfc.recovery/1";

/// A flow with unsaved changes.
struct UnsavedFlow
{
    std::filesystem::path path; ///< The flow's file; empty for a new flow.
    data::Value content;        ///< The changed flow as a flow document (see model::encodeFlow).

    /// @brief Compares all members.
    /// @return true if both are equal.
    [[nodiscard]] bool operator==(const UnsavedFlow &) const = default;
};

/// What is needed to restore the unsaved changes of a session.
struct Recovery
{
    std::vector<std::filesystem::path> sources; ///< The files and folders that were open (absolute).
    std::vector<UnsavedFlow> flows;             ///< The flows with unsaved changes.

    /// @brief Compares all members.
    /// @return true if both are equal.
    [[nodiscard]] bool operator==(const Recovery &) const = default;
};

/// @brief Writes unsaved changes as a document; decodeRecovery reads it back to an equal value.
/// @param[in] recovery  the unsaved changes.
/// @return the document tree.
[[nodiscard]] data::Value encodeRecovery(const Recovery & recovery)
{
    const auto source_value = [](const std::filesystem::path & path)
    {
        return data::Value{ path.string() };
    };
    const auto flow_value = [](const UnsavedFlow & flow)
    {
        return data::object({ { .key = "path", .value = { flow.path.string() } }, { .key = "flow", .value = flow.content } });
    };
    return data::object({
        { .key = "format", .value = { std::string{ RECOVERY_FORMAT } } },
        { .key = "sources", .value = { recovery.sources | std::views::transform(source_value) | std::ranges::to<data::Array>() } },
        { .key = "flows", .value = { recovery.flows | std::views::transform(flow_value) | std::ranges::to<data::Array>() } },
    });
}

/// @brief Reads a recovery document. The flows in it are checked later, when they are restored.
/// @param[in] document  the document tree (untrusted).
/// @return the unsaved changes, or std::nullopt if this is no complete recovery document.
[[nodiscard]] std::optional<Recovery> decodeRecovery(const data::Value & document)
{
    const auto format = document.find("format").and_then(&data::Value::asString);
    const auto sources = document.find("sources").and_then(&data::Value::asArray);
    const auto flows = document.find("flows").and_then(&data::Value::asArray);
    if (format != RECOVERY_FORMAT || !sources.has_value() || !flows.has_value())
    {
        return std::nullopt;
    }
    Recovery recovery;
    for (const data::Value & source : *sources)
    {
        const auto path = source.asString();
        if (!path.has_value())
        {
            return std::nullopt;
        }
        recovery.sources.emplace_back(*path);
    }
    for (const data::Value & flow : *flows)
    {
        const auto path = flow.find("path").and_then(&data::Value::asString);
        const auto content = flow.find("flow");
        if (!path.has_value() || !content.has_value())
        {
            return std::nullopt;
        }
        recovery.flows.push_back({ .path = *path, .content = *content });
    }
    return recovery;
}

} // namespace gfc::editor
