#ifndef KYS_SRC_FIND_H
#define KYS_SRC_FIND_H

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <functional>
#include <memory>
#include <ranges>
#include <type_traits>

namespace KysChess
{

template<typename Range, typename Value, typename Projection>
auto tryFindBy(Range& range, const Value& value, Projection projection)
{
    using Reference = std::ranges::range_reference_t<Range>;
    using Element = std::remove_reference_t<Reference>;

    auto it = std::ranges::find(range, value, projection);
    return it == std::ranges::end(range)
        ? static_cast<Element*>(nullptr)
        : std::addressof(*it);
}

template<typename Range>
auto tryFindById(Range& range, int id)
{
    using Element = std::remove_cvref_t<std::ranges::range_reference_t<Range>>;
    return tryFindBy(range, id, &Element::id);
}

template<typename Range, typename Value, typename Projection>
decltype(auto) requireBy(Range& range, const Value& value, Projection projection)
{
    auto* item = tryFindBy(range, value, projection);
    assert(item);
    return *item;
}

template<typename Range>
decltype(auto) requireById(Range& range, int id)
{
    auto* item = tryFindById(range, id);
    assert(item);
    return *item;
}

template<typename Range>
auto tryDenseById(Range& range, int id)
{
    using Reference = std::ranges::range_reference_t<Range>;
    using Element = std::remove_reference_t<Reference>;

    if (id < 0 || static_cast<std::size_t>(id) >= std::ranges::size(range))
    {
        return static_cast<Element*>(nullptr);
    }

    auto& item = range[static_cast<std::size_t>(id)];
    assert(item.id == id);
    return std::addressof(item);
}

template<typename Range, typename Value, typename Projection>
auto tryDenseBy(Range& range, const Value& value, Projection projection)
{
    using Reference = std::ranges::range_reference_t<Range>;
    using Element = std::remove_reference_t<Reference>;

    if (value < 0 || static_cast<std::size_t>(value) >= std::ranges::size(range))
    {
        return static_cast<Element*>(nullptr);
    }

    auto& item = range[static_cast<std::size_t>(value)];
    assert(std::invoke(projection, item) == value);
    return std::addressof(item);
}

template<typename Range>
decltype(auto) requireDenseById(Range& range, int id)
{
    assert(id >= 0);
    assert(static_cast<std::size_t>(id) < std::ranges::size(range));
    auto& item = range[static_cast<std::size_t>(id)];
    assert(item.id == id);
    return item;
}

template<typename Range, typename Value, typename Projection>
decltype(auto) requireDenseBy(Range& range, const Value& value, Projection projection)
{
    assert(value >= 0);
    assert(static_cast<std::size_t>(value) < std::ranges::size(range));
    auto& item = range[static_cast<std::size_t>(value)];
    assert(std::invoke(projection, item) == value);
    return item;
}

template<typename Map>
decltype(auto) requireMappedById(Map& map, int id)
{
    auto it = map.find(id);
    assert(it != map.end());
    return (it->second);
}

}  // namespace KysChess

#endif // KYS_SRC_FIND_H
