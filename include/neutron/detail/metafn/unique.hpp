// IWYU pragma: private, include <neutron/metafn.hpp>
#pragma once
#include "neutron/detail/metafn/cat.hpp"
#include "neutron/detail/metafn/empty.hpp"
#include "neutron/detail/metafn/has.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <typename TypeList>
struct unique_type_list;
#if ATOM_HAS_BUILTIN(__builtin_dedup_pack)
template <template <typename...> typename Template, typename... Tys>
struct unique_type_list<Template<Tys...>> {
    using type = Template<__builtin_dedup_pack<Tys...>...>;
};
#else
template <typename TypeList, typename...>
struct _unique_type_list_impl;
template <template <typename...> typename Template, typename... Acc>
struct _unique_type_list_impl<Template<Acc...>> {
    using type = Template<Acc...>;
};
template <
    template <typename...> typename Template, typename... Acc, typename Ty,
    typename... Others>
struct _unique_type_list_impl<Template<Acc...>, Ty, Others...> {
    static constexpr bool appeared = (std::is_same_v<Acc, Ty> || ...);
    using next_acc =
        std::conditional_t<appeared, Template<Acc...>, Template<Acc..., Ty>>;
    using type = _unique_type_list_impl<next_acc, Others...>::type;
};
template <template <typename...> typename Template, typename... Tys>
struct unique_type_list<Template<Tys...>> {
    using type = _unique_type_list_impl<Template<>, Tys...>::type;
};
#endif
ATOM_EXPORT template <typename Tl>
using unique_type_list_t = unique_type_list<Tl>::type;

ATOM_EXPORT template <
    typename ValueList, typename = empty_value_list_t<ValueList>>
struct unique_value_list;
template <template <auto...> typename Template, typename Prev>
struct unique_value_list<Template<>, Prev> {
    using type = Prev;
};
template <
    template <auto...> typename Template, auto Val, auto... Others,
    typename Prev>
struct unique_value_list<Template<Val, Others...>, Prev> {
    using current_list = std::conditional_t<
        value_list_has<Prev, Val>::value, Template<>, Template<Val>>;
    using type = unique_value_list<
        Template<Others...>, value_list_cat_t<Prev, current_list>>::type;
};
ATOM_EXPORT template <typename Vl>
using unique_value_list_t = unique_value_list<Vl>::type;

} // namespace neutron
