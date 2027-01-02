// IWYU pragma: private, include <neutecs/metafn.hpp>
#pragma once
#include "neutecs/detail/metafn/definition.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

namespace _metafn_cat {

template <template <typename...> typename Cat, typename List>
struct operand {
    using type = List;
    template <typename Other>
    auto operator+(operand<Cat, Other>) const
        -> operand<Cat, typename Cat<List, Other>::type>;
};

template <template <typename...> typename Cat, typename... Lists>
using concatenate = decltype((... + operand<Cat, Lists>{}))::type;

} // namespace _metafn_cat

// type_list_cat<...>

ATOM_EXPORT template <typename... Tls>
struct type_list_cat;
template <>
struct type_list_cat<> {
    using type = type_list<>;
};
template <template <typename...> typename Template, typename... Tys>
struct type_list_cat<Template<Tys...>> {
    using type = Template<Tys...>;
};
template <
    template <typename...> typename Template, typename... Tys1,
    typename... Tys2>
struct type_list_cat<Template<Tys1...>, Template<Tys2...>> {
    using type = Template<Tys1..., Tys2...>;
};
template <typename Tl1, typename Tl2, typename... Tls>
struct type_list_cat<Tl1, Tl2, Tls...> {
    using type = _metafn_cat::concatenate<type_list_cat, Tl1, Tl2, Tls...>;
};
ATOM_EXPORT template <typename... Tls>
using type_list_cat_t = type_list_cat<Tls...>::type;

// value_list_cat<...>

ATOM_EXPORT template <typename...>
struct value_list_cat;
template <template <auto...> typename Template>
struct value_list_cat<Template<>> {
    using type = Template<>;
};
template <template <auto...> typename Template, auto... Vals>
struct value_list_cat<Template<Vals...>> {
    using type = Template<Vals...>;
};
template <template <auto...> typename Template, auto... Vals1, auto... Vals2>
struct value_list_cat<Template<Vals1...>, Template<Vals2...>> {
    using type = Template<Vals1..., Vals2...>;
};
template <typename Vl1, typename Vl2, typename... Vls>
struct value_list_cat<Vl1, Vl2, Vls...> {
    using type = _metafn_cat::concatenate<value_list_cat, Vl1, Vl2, Vls...>;
};
ATOM_EXPORT template <typename... Vls>
using value_list_cat_t = value_list_cat<Vls...>::type;

// type_list_list_cat<...>

ATOM_EXPORT template <typename>
struct type_list_list_cat;
template <template <typename...> typename Template>
struct type_list_list_cat<Template<>> {
    using type = Template<>;
};
template <template <typename...> typename Template, typename... Lists>
struct type_list_list_cat<Template<Lists...>> {
    using type = Template<type_list_cat_t<Lists...>>;
};
ATOM_EXPORT template <typename TypeList>
using type_list_list_cat_t = type_list_list_cat<TypeList>::type;

// type_list_value_list_cat<...>

ATOM_EXPORT template <typename TypeList>
struct type_list_value_list_cat;
template <template <typename...> typename Template, typename... ValueLists>
struct type_list_value_list_cat<Template<ValueLists...>> {
    using type = Template<value_list_cat_t<ValueLists...>>;
};
ATOM_EXPORT template <typename TypeList>
using type_list_value_list_cat_t = type_list_value_list_cat<TypeList>::type;

ATOM_EXPORT template <typename...>
struct tagged_type_list_cat;
template <
    template <typename, typename...> typename Template, typename Tag,
    typename... Tys>
struct tagged_type_list_cat<Template<Tag, Tys...>> {
    using type = Template<Tag, Tys...>;
};
template <
    template <typename, typename...> typename Template, typename Tag,
    typename... Tys1, typename... Tys2>
struct tagged_type_list_cat<Template<Tag, Tys1...>, Template<Tag, Tys2...>> {
    using type = Template<Tag, Tys1..., Tys2...>;
};
template <typename Tl1, typename Tl2, typename... Tls>
struct tagged_type_list_cat<Tl1, Tl2, Tls...> {
    using type =
        _metafn_cat::concatenate<tagged_type_list_cat, Tl1, Tl2, Tls...>;
};
ATOM_EXPORT template <typename... Tls>
using tagged_type_list_cat_t = tagged_type_list_cat<Tls...>::type;

} // namespace neutecs
