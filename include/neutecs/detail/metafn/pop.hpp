// IWYU pragma: private, include <neutecs/metafn.hpp>
#pragma once
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <typename TypeList>
struct type_list_pop_first;
template <
    template <typename...> typename Template, typename Ty, typename... Others>
struct type_list_pop_first<Template<Ty, Others...>> {
    using type = Template<Others...>;
};
ATOM_EXPORT template <typename TypeList>
using type_list_pop_first_t = type_list_pop_first<TypeList>::type;

} // namespace neutecs
