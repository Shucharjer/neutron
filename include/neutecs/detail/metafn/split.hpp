// IWYU pragma: private, include <neutecs/metafn.hpp>
#pragma once
#include "neutecs/detail/metafn/definition.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <
    typename TypeList, template <typename...> typename Template = type_list>
struct type_list_split;
template <
    template <typename...> typename Tmp, typename... Tys,
    template <typename...> typename Template>
struct type_list_split<Tmp<Tys...>, Template> {
    using type = Tmp<Template<Tys>...>;
};
ATOM_EXPORT template <
    typename TypeList, template <typename...> typename Template = type_list>
using type_list_split_t = typename type_list_split<TypeList, Template>::type;

} // namespace neutecs
