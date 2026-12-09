export module gfc.data:format;

import std;
import gfc.core;
import :value;

export namespace gfc::data {

/// Requirements for a file format implementation (ARC-008), e.g. `gfc::io::json::Json`.
///
/// `parse` must never throw and must reject any input it cannot represent; `write` must produce text
/// that `parse` reads back to an equal `Value`.
template<typename F>
concept FormatImplementation = std::copy_constructible<F> && requires(const F & format, std::string_view text, const Value & value) {
    { format.name() } -> std::convertible_to<std::string_view>;
    { format.extensions() } -> std::convertible_to<std::vector<std::string>>;
    { format.parse(text, text) } -> std::same_as<std::expected<Value, core::Diagnostic>>;
    { format.write(value) } -> std::same_as<std::string>;
};

/// A file format as a regular value type (type erasure, ARC-007): any `FormatImplementation` can be
/// stored, copied and passed around without inheritance.
class Format
{
public:
    /// @brief Wraps a format implementation.
    /// @tparam F  the implementation type, a `FormatImplementation`.
    /// @param[in] implementation  the format implementation to wrap.
    template<FormatImplementation F>
    explicit Format(F implementation) :
        _name{ implementation.name() },
        _extensions{ implementation.extensions() },
        _parse{
            [implementation](std::string_view text, std::string_view source)
            {
                return implementation.parse(text, source);
            },
        },
        _write{
            [implementation](const Value & value)
            {
                return implementation.write(value);
            },
        }
    {}

    /// @brief Names the format.
    /// @return the format name, e.g. "JSON".
    [[nodiscard]] const std::string & name() const noexcept
    {
        return _name;
    }

    /// @brief Lists the file extensions the format handles.
    /// @return the file extensions including the dot, e.g. {".json"}.
    [[nodiscard]] const std::vector<std::string> & extensions() const noexcept
    {
        return _extensions;
    }

    /// @brief Parses a document.
    /// @param[in] text    the document text.
    /// @param[in] source  file path or logical name used in diagnostics.
    /// @return the document tree or a located syntax error.
    [[nodiscard]] std::expected<Value, core::Diagnostic> parse(std::string_view text, std::string_view source) const
    {
        return _parse(text, source);
    }

    /// @brief Writes a document.
    /// @param[in] value  the document tree.
    /// @return the document text.
    [[nodiscard]] std::string write(const Value & value) const
    {
        return _write(value);
    }

private:
    std::string _name;                    ///< The format name, e.g. "JSON".
    std::vector<std::string> _extensions; ///< The file extensions including the dot.
    std::function<std::expected<Value, core::Diagnostic>(std::string_view, std::string_view)> _parse; ///< Calls the implementation's parse.
    std::function<std::string(const Value &)> _write;                                                 ///< Calls the implementation's write.
};

/// The formats an application supports, chosen by file extension.
class FormatSet
{
public:
    /// @brief Creates the set of supported formats.
    /// @param[in] formats  the supported formats; the first one is the default for writing.
    explicit FormatSet(std::vector<Format> formats) :
        _formats{ std::move(formats) }
    {}

    /// @brief Chooses the format for a file.
    /// @param[in] path  a file path.
    /// @return the format responsible for the extension of @p path (case-sensitive), or std::nullopt.
    [[nodiscard]] core::OptionalRef<Format> forPath(const std::filesystem::path & path) const
    {
        const std::string extension = path.extension().string();
        return core::findFirstIf(_formats,
                                 [&](const Format & format)
                                 {
                                     return std::ranges::contains(format.extensions(), extension);
                                 });
    }

    /// @brief Lists the supported formats.
    /// @return all formats.
    [[nodiscard]] std::span<const Format> formats() const noexcept
    {
        return _formats;
    }

private:
    std::vector<Format> _formats; ///< The supported formats; the first is the default for writing.
};

} // namespace gfc::data
