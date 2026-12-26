// IWYU pragma: private, include <neutron/metafn.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <cstddef>
#endif
#include "neutron/detail/metafn/definition.hpp"
#include "neutron/detail/metafn/element.hpp"
#include "neutron/detail/metafn/empty.hpp"
#include "neutron/detail/metafn/select.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

/*! @cond TURN_OFF_DOXYGEN */

namespace _metafn_select {

template <typename>
inline constexpr char type_key = 0;

template <typename... Types>
consteval auto unique_indices(std::size_t prefix = 0) {
    constexpr std::array<const char*, sizeof...(Types)> keys{
        &type_key<Types>...
    };
    selected_indices<sizeof...(Types)> result;
    for (std::size_t index = 0; index < keys.size(); ++index) {
        std::size_t previous = 0;
        while (index >= prefix && previous < result.count &&
               keys[result.positions[previous]] != keys[index]) {
            ++previous;
        }
        if (index < prefix || previous == result.count) {
            result.positions[result.count++] = index;
        }
    }
    return result;
}

} // namespace _metafn_select

/*! @endcond */

ATOM_EXPORT template <typename TypeList>
struct dedup_type_list;
#if ATOM_HAS_BUILTIN(__builtin_dedup_pack)
template <template <typename...> typename Template, typename... Tys>
struct dedup_type_list<Template<Tys...>> {
    using type = Template<__builtin_dedup_pack<Tys...>...>;
};
#else
template <template <typename...> typename Template, typename... Tys>
struct dedup_type_list<Template<Tys...>> {
    using type = select_elements_t<
        _metafn_select::unique_indices<Tys...>(), Template<Tys...>>;
};
#endif
ATOM_EXPORT template <typename Tl>
using dedup_type_list_t = dedup_type_list<Tl>::type;

ATOM_EXPORT template <
    typename ValueList, typename = empty_value_list_t<ValueList>>
struct dedup_value_list;
template <template <auto...> typename Template, typename Prev>
struct dedup_value_list<Template<>, Prev> {
    using type = Prev;
};
template <template <auto...> typename Template, auto... Vals, auto... Prev>
requires(sizeof...(Vals) != 0)
struct dedup_value_list<Template<Vals...>, Template<Prev...>> {
    using type = select_elements_t<
        _metafn_select::unique_indices<
            value_list<Prev>..., value_list<Vals>...>(sizeof...(Prev)),
        Template<Prev..., Vals...>>;
};
ATOM_EXPORT template <typename Vl>
using dedup_value_list_t = dedup_value_list<Vl>::type;

} // namespace neutron
