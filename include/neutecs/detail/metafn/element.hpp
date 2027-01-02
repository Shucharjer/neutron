// IWYU pragma: private, include <neutecs/metafn.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <cstddef>
    #include <type_traits>
    #include <utility>
#endif
#include "neutecs/detail/metafn/at.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <std::size_t Index, typename TypeList>
struct type_list_element;

template <
    std::size_t Index, typename... Tys,
    template <typename...> typename Template>
struct type_list_element<Index, Template<Tys...>> {
    using type = type_at<Index, Tys...>;
};
ATOM_EXPORT template <std::size_t Index, typename TypeList>
using type_list_element_t = type_list_element<Index, TypeList>::type;

ATOM_EXPORT template <std::size_t Index, typename Ty>
struct value_list_element;
template <std::size_t Index, template <auto...> typename Template, auto... Vals>
requires(Index < sizeof...(Vals))
struct value_list_element<Index, Template<Vals...>> {
#if ATOM_HAS_CXX26 && defined(__cpp_pack_indexing) &&                          \
    __cpp_pack_indexing >= 202311L
    static constexpr auto value = Vals...[Index];
#else
    static constexpr auto value =
        type_at<Index, std::integral_constant<decltype(Vals), Vals>...>::value;
#endif
};
ATOM_EXPORT template <std::size_t Index, typename Ty>
constexpr inline auto value_list_element_v =
    value_list_element<Index, Ty>::value;

} // namespace neutecs
