// IWYU pragma: private, include <neutecs/metafn.hpp>
#pragma once
#include "neutecs/detail/metafn/cat.hpp"
#include "neutecs/detail/metafn/dedup.hpp"
#include "neutecs/detail/metafn/filter.hpp"
#include "neutecs/detail/metafn/specific.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <typename TypeList>
struct type_list_combine;
template <template <typename...> typename Template, typename... Lists>
struct type_list_combine<Template<Lists...>> {
    template <template <typename...> typename Kind>
    struct group {
        template <typename List>
        using matches = is_specific_type_list<Kind, List>;
        using type    = type_list_element_t<
            0, type_list_list_cat_t<
                   type_list_filter_t<matches, type_list<Lists...>>>>;
    };

    template <template <typename...> typename Kind, typename... Types>
    static group<Kind> key(Kind<Types...>*);

    template <typename... Groups>
    static Template<typename Groups::type...> merge(type_list<Groups...>);

    using groups = dedup_type_list_t<
        type_list<decltype(key(static_cast<Lists*>(nullptr)))...>>;
    using type = decltype(merge(groups{}));
};
ATOM_EXPORT template <typename TypeList>
using type_list_conbine_t = type_list_combine<TypeList>::type;
} // namespace neutecs
