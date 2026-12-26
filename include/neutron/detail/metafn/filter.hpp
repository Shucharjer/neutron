// IWYU pragma: private, include <neutron/metafn.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <cstddef>
    #include <type_traits>
#endif
#include "neutron/detail/metafn/empty.hpp"
#include "neutron/detail/metafn/has.hpp"
#include "neutron/detail/metafn/select.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

/**
 * @class type_list_filter
 * @brief Filter the types in the list to only those for which the predicate is
 * true.
 */
ATOM_EXPORT template <template <typename> typename Predicate, typename Template>
struct type_list_filter;
template <
    template <typename> typename Predicate,
    template <typename...> typename Template, typename... Tys>
struct type_list_filter<Predicate, Template<Tys...>> {
    using type = select_elements_t<
        make_selected_indices<sizeof...(Tys)>(
            { static_cast<bool>(Predicate<Tys>::value)... }),
        Template<Tys...>>;
};
ATOM_EXPORT template <template <typename> typename Predicate, typename Template>
using type_list_filter_t = type_list_filter<Predicate, Template>::type;

// value_list_filt

ATOM_EXPORT template <template <auto> typename Predicate, typename ValList>
struct value_list_filter;
template <
    template <auto> typename Predicate, template <auto...> typename Template,
    auto... Vals>
struct value_list_filter<Predicate, Template<Vals...>> {
    using type = select_elements_t<
        make_selected_indices<sizeof...(Vals)>(
            { static_cast<bool>(Predicate<Vals>::value)... }),
        Template<Vals...>>;
};
ATOM_EXPORT template <template <auto> typename Predicate, typename ValList>
using value_list_filter_t = value_list_filter<Predicate, ValList>::type;

ATOM_EXPORT template <
    template <typename> typename Predicate, typename TypeList,
    typename TyIfEmpty>
struct type_list_filter_nempty {
    using filtered = type_list_filter_t<Predicate, TypeList>;
    using type =
        std::conditional_t<is_empty_template_v<filtered>, TyIfEmpty, filtered>;
};
ATOM_EXPORT template <
    template <typename> typename Predicate, typename TypeList,
    typename TyIfEmpty>
using type_list_filter_nempty_t =
    type_list_filter_nempty<Predicate, TypeList, TyIfEmpty>::type;

ATOM_EXPORT template <typename Tag, typename TypeList>
struct type_list_filter_tagged {
    template <typename T>
    using predicate_type = tagged_list_has_tag<T, Tag>;
    using type           = type_list_filter_t<predicate_type, TypeList>;
};
ATOM_EXPORT template <typename Tag, typename TypeList>
using type_list_filter_tagged_t = type_list_filter_tagged<Tag, TypeList>::type;

ATOM_EXPORT template <typename Tag, typename TypeList, typename TyIfEmpty>
struct type_list_filter_tagged_nempty {
    using filtered = type_list_filter_tagged_t<Tag, TypeList>;
    using type =
        std::conditional_t<is_empty_template_v<filtered>, TyIfEmpty, filtered>;
};
ATOM_EXPORT template <typename Tag, typename TypeList, typename TyIfEmpty>
using type_list_filter_tagged_nempty_t =
    type_list_filter_tagged_nempty<Tag, TypeList, TyIfEmpty>::type;

} // namespace neutron
