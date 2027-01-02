// IWYU pragma: private, include <neutecs/reflection.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstddef>
    #include <tuple>
#endif
#include "neutecs/detail/metafn/element.hpp"
#include "neutecs/detail/reflection/legacy/concepts.hpp"
#include "neutecs/detail/reflection/legacy/tuple_view.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs::_refl_legacy {

ATOM_EXPORT template <std::size_t Index, reflectible Ty>
struct member_type_of;

template <std::size_t Index, reflectible Ty>
requires default_reflectible_aggregate<Ty>
struct member_type_of<Index, Ty> {
    using type = std::remove_const_t<std::remove_pointer_t<
        type_list_element_t<Index, decltype(struct_to_tuple_view<Ty>())>>>;
};

template <std::size_t Index, reflectible Ty>
requires has_field_traits<Ty>
struct member_type_of<Index, Ty> {
    using type = type_list_element_t<Index, decltype(Ty::field_traits())>::type;
};

ATOM_EXPORT template <std::size_t Index, reflectible Ty>
using member_type_of_t = member_type_of<Index, Ty>::type;

} // namespace neutecs::_refl_legacy
