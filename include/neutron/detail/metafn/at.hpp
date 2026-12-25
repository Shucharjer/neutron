// IWYU pragma: private, include <neutron/metafn.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstddef>
    #include <utility>
#endif
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

#if ATOM_HAS_CXX26 && defined(__cpp_pack_indexing) &&                          \
    __cpp_pack_indexing >= 202311L &&                                          \
    (defined(__GNUC__) && !defined(__clang__) &&                               \
     ((__GNUC__ * 10000 + __GNUC_MINOR__ * 100 + __GNUC_PATCHLEVEL__) >=       \
      150300))
ATOM_EXPORT template <std::size_t Index, typename... Args>
using type_at = Args...[Index];
#elif ATOM_HAS_BUILTIN(__type_pack_element)
    #ifdef __clang__
ATOM_EXPORT template <std::size_t Index, typename... Args>
using type_at = __type_pack_element<Index, Args...>;
    #else
template <std::size_t Index, typename... Args>
struct _type_at_impl {
    using type = __type_pack_element<Index, Args...>;
};
ATOM_EXPORT template <std::size_t Index, typename... Args>
using type_at = _type_at_impl<Index, Args...>::type;
    #endif
#else
template <std::size_t Position, bool Selected, typename Ty>
struct _type_at_candidate {};

template <std::size_t Position, typename Ty>
struct _type_at_candidate<Position, true, Ty> {
    using type = Ty;
};

template <std::size_t Index, typename Indices, typename... Args>
struct _type_at_impl;

template <std::size_t Index, std::size_t... Positions, typename... Args>
struct _type_at_impl<Index, std::index_sequence<Positions...>, Args...> :
    _type_at_candidate<Positions, Index == Positions, Args>... {};

ATOM_EXPORT template <std::size_t Index, typename... Args>
using type_at =
    _type_at_impl<Index, std::index_sequence_for<Args...>, Args...>::type;
#endif

} // namespace neutron
