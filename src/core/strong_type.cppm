export module gfc.core:strong_type;

import std;

export namespace gfc::core {

/// Wraps a value of type @p T into a distinct type identified by @p Tag (LNG-005).
///
/// Two strong types with the same underlying type but different tags do not convert into each other,
/// which prevents mixing up parameters such as `NodeId` and `PinId`.
///
/// @code
/// using NodeId = StrongType<std::uint64_t, struct NodeIdTag>;
/// @endcode
/// @tparam T    the wrapped type, a regular value type.
/// @tparam Tag  any type that makes the strong type distinct, usually an incomplete struct declared in place.
template<std::regular T, typename Tag>
class StrongType
{
public:
    /// The wrapped type.
    using ValueType = T;

    /// @brief Wraps a value.
    /// @param[in] value  the value to wrap.
    constexpr explicit StrongType(T value) noexcept(std::is_nothrow_move_constructible_v<T>) :
        _value{ std::move(value) }
    {}

    /// @brief Reads the wrapped value.
    /// @return the wrapped value.
    [[nodiscard]] constexpr const T & get() const & noexcept
    {
        return _value;
    }

    /// @brief Moves the wrapped value out of an expiring strong type.
    /// @return the wrapped value, moved out of an rvalue.
    [[nodiscard]] constexpr T && get() && noexcept
    {
        return std::move(_value);
    }

    /// @brief Compares the wrapped values.
    /// @return true if the wrapped values are equal.
    [[nodiscard]] constexpr bool operator==(const StrongType &) const = default;
    /// @brief Orders by the wrapped values.
    /// @return the ordering of the wrapped values.
    [[nodiscard]] constexpr auto operator<=>(const StrongType &) const = default;

private:
    T _value; ///< The wrapped value.
};

} // namespace gfc::core
