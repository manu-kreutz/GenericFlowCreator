/// @file
/// @brief Lookups that return optional references instead of raw pointers (LNG-011).
export module gfc.core:lookup;

import std;

export namespace gfc::core {

/// @brief A borrowed reference to a constant object that may be absent: the result type of all lookups.
///
/// Like `std::string_view` it does not own anything: use it right away and never store it in a
/// member (LNG-011). Copy the object if it has to be kept.
/// @tparam T  the referenced type, an object type.
template<typename T>
    requires std::is_object_v<T>
using OptionalRef = std::optional<const T &>;

/// @brief Ranges whose elements outlive the range object: lvalue containers and views that yield
///        references into other containers (e.g. `libraries | views::transform(...) | views::join`).
/// @tparam Range  the range type as deduced by a forwarding reference.
template<typename Range>
concept LookupRange =
    std::ranges::forward_range<Range> && (std::ranges::borrowed_range<Range> || std::ranges::view<std::remove_cvref_t<Range>>)
    && std::is_lvalue_reference_v<std::ranges::range_reference_t<Range>>;

/// @brief Finds the first element of a range whose projection equals a value.
/// @tparam Range       a range whose elements outlive the result, see LookupRange.
/// @tparam Needle      the type of the searched value, comparable with the projected elements.
/// @tparam Projection  maps an element to the value that is compared, e.g. a member pointer.
/// @param[in] range       the elements to search.
/// @param[in] needle      the value to search for.
/// @param[in] projection  the projection applied to every element before comparing.
/// @return a reference to the first matching element, or std::nullopt.
template<LookupRange Range,
         typename Needle,
         std::indirectly_regular_unary_invocable<std::ranges::iterator_t<Range>> Projection = std::identity>
    requires std::equality_comparable_with<std::indirect_result_t<Projection &, std::ranges::iterator_t<Range>>, const Needle &>
// NOLINTBEGIN(cppcoreguidelines-missing-std-forward): only read; forwarding an rvalue view would make find return
// std::ranges::dangling
[[nodiscard]] constexpr OptionalRef<std::ranges::range_value_t<Range>>
    findFirst(Range && range, const Needle & needle, Projection projection = {})
// NOLINTEND(cppcoreguidelines-missing-std-forward)
{
    const auto found = std::ranges::find(range, needle, std::move(projection));
    if (found == std::ranges::end(range))
    {
        return std::nullopt;
    }
    return *found;
}

/// @brief Finds the first element of a range that satisfies a predicate.
/// @tparam Range      a range whose elements outlive the result, see LookupRange.
/// @tparam Predicate  a unary predicate over the elements.
/// @param[in] range      the elements to search.
/// @param[in] predicate  the condition an element has to satisfy.
/// @return a reference to the first matching element, or std::nullopt.
template<LookupRange Range, std::indirect_unary_predicate<std::ranges::iterator_t<Range>> Predicate>
// NOLINTBEGIN(cppcoreguidelines-missing-std-forward): only read; forwarding an rvalue view would make find_if
// return std::ranges::dangling
[[nodiscard]] constexpr OptionalRef<std::ranges::range_value_t<Range>> findFirstIf(Range && range, Predicate predicate)
// NOLINTEND(cppcoreguidelines-missing-std-forward)
{
    const auto found = std::ranges::find_if(range, std::move(predicate));
    if (found == std::ranges::end(range))
    {
        return std::nullopt;
    }
    return *found;
}

/// @brief Variants that can hold an alternative of type @p T.
/// @tparam Variant  the variant type.
/// @tparam T        the alternative.
template<typename Variant, typename T>
concept HasAlternative = requires(const Variant & variant) {
    { std::holds_alternative<T>(variant) } -> std::same_as<bool>;
    { std::get<T>(variant) } -> std::same_as<const T &>;
};

/// @brief Accesses an alternative of a variant without throwing and without pointers.
/// @tparam T        the alternative to access.
/// @tparam Variant  the variant type.
/// @param[in] variant  the variant.
/// @return a reference to the alternative if @p variant holds it, otherwise std::nullopt.
template<typename T, HasAlternative<T> Variant>
[[nodiscard]] constexpr OptionalRef<T> alternative(const Variant & variant) noexcept
{
    if (!std::holds_alternative<T>(variant))
    {
        return std::nullopt;
    }
    return std::get<T>(variant);
}

/// @brief Pairs every element of a range with its position, like `std::views::enumerate` but with
///        `std::size_t` positions, which match container sizes and diagnostic locations.
/// @tparam Range  a viewable range.
/// @param[in] range  the elements.
/// @return a view of (position, element) pairs.
template<std::ranges::viewable_range Range>
[[nodiscard]] constexpr auto indexed(Range && range)
{
    return std::views::zip(std::views::iota(std::size_t{ 0 }), std::forward<Range>(range));
}

/// @brief The positions of the elements of a list by their key, for lookups that a loop repeats for many
///        elements: findFirst then takes a time proportional to the square of the list. The index does not
///        follow later changes of the list.
/// @tparam Key  the key of an element, e.g. the id of a node; ordered, so untrusted keys cannot slow it down
///              as they could slow down a hash table.
template<std::totally_ordered Key>
class PositionIndex
{
public:
    /// @brief Creates the index of an empty list.
    PositionIndex() = default;

    /// @brief Indexes a list.
    /// @tparam Range       the list.
    /// @tparam Projection  maps an element to its key, e.g. a member pointer.
    /// @param[in] range       the elements; of elements with the same key the first one is found.
    /// @param[in] projection  the projection.
    template<std::ranges::input_range Range, typename Projection>
    PositionIndex(const Range & range, Projection projection)
    {
        for (const auto & element : range)
        {
            append(Key{ std::invoke(projection, element) });
        }
    }

    /// @brief Adds the key of the next element of the list.
    /// @param[in] key  the key.
    /// @return true if no earlier element has this key.
    bool append(Key key)
    {
        const std::size_t position = _size;
        ++_size;
        return _positions.try_emplace(std::move(key), position).second;
    }

    /// @brief Finds an element.
    /// @tparam Needle  a type that is ordered with the keys.
    /// @param[in] key  the key.
    /// @return the position of the first element with this key, or std::nullopt.
    template<std::totally_ordered_with<Key> Needle>
    [[nodiscard]] std::optional<std::size_t> find(const Needle & key) const
    {
        const auto found = _positions.find(key);
        return found == _positions.end() ? std::nullopt : std::optional{ found->second };
    }

private:
    std::map<Key, std::size_t, std::less<>> _positions; ///< Position by key.
    std::size_t _size{};                                ///< Number of indexed elements.
};

} // namespace gfc::core
