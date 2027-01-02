// IWYU pragma: private, include <neutecs/metafn.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <tuple>
    #include <utility>
#endif
#include "neutecs/detail/metafn/definition.hpp"
#include "neutecs/detail/metafn/element.hpp"
#include "neutecs/detail/metafn/size.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <template <auto> typename, typename>
struct type_list_from_value;
template <
    template <auto> typename Predicate, template <auto...> typename Template,
    auto... Vals>
struct type_list_from_value<Predicate, Template<Vals...>> {
    using type = type_list<typename Predicate<Vals>::type...>;
};
ATOM_EXPORT template <template <auto> typename Predicate, typename ValList>
using type_list_from_value_t =
    typename type_list_from_value<Predicate, ValList>::type;
/**
 * @brief Make a tuple from a value_list.
 */
ATOM_EXPORT template <typename Ty>
requires is_value_list_v<Ty>
constexpr auto tuple_from_value() noexcept {
    return []<auto... Vals>(value_list<Vals...>) {
        return std::make_tuple(Vals...);
    }(Ty{});
}

ATOM_EXPORT template <typename Ty>
requires is_value_list_v<Ty>
constexpr auto tuple_from_value(Ty) noexcept {
    return tuple_from_value<Ty>();
}

ATOM_EXPORT template <typename>
struct value_list_from;
template <typename Elem, Elem... Vals>
struct value_list_from<std::integer_sequence<Elem, Vals...>> {
    using type = value_list<Vals...>;
};
ATOM_EXPORT template <typename Ty>
using value_list_from_t = typename value_list_from<Ty>::type;

} // namespace neutecs
