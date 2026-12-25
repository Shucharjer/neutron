// IWYU pragma: private, include <neutron/metafn.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <cstddef>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/metafn/at.hpp"
#include "neutron/detail/metafn/definition.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

namespace _metafn_sort {

template <
    template <typename, typename> typename Predicate,
    template <typename...> typename Template, typename... Tys>
struct sort {
    static constexpr std::size_t count = sizeof...(Tys);

    template <std::size_t Row, std::size_t... Columns>
    static consteval auto make_row(std::index_sequence<Columns...>) noexcept {
        return std::array<bool, count>{
            Predicate<type_at<Row, Tys...>, type_at<Columns, Tys...>>::value...
        };
    }

    template <std::size_t... Rows>
    static consteval auto
        make_relations(std::index_sequence<Rows...>) noexcept {
        return std::array<std::array<bool, count>, count>{ make_row<Rows>(
            std::make_index_sequence<Rows>{})... };
    }

    static consteval std::array<std::size_t, count> make_order() noexcept {
        const auto relations =
            make_relations(std::index_sequence_for<Tys...>{});
        std::array<std::size_t, count> order{};
        for (std::size_t index = 0; index < count; ++index) {
            order[index] = index;
        }

        // A newly considered type always follows all previous indices, so only
        // the lower triangle of relations is needed.
        for (std::size_t index = 1; index < count; ++index) {
            const std::size_t item = order[index];
            std::size_t position   = index;
            while (position > 0 && relations[item][order[position - 1]]) {
                order[position] = order[position - 1];
                --position;
            }
            order[position] = item;
        }
        return order;
    }

    static constexpr std::array<std::size_t, count> order = make_order();

    template <std::size_t... Indices>
    static std::type_identity<Template<type_at<order[Indices], Tys...>...>>
        apply(std::index_sequence<Indices...>);

    using type = decltype(apply(std::index_sequence_for<Tys...>{}))::type;
};

} // namespace _metafn_sort

ATOM_EXPORT template <
    template <typename, typename> typename Predicate, typename TypeList>
struct type_list_sort;
template <
    template <typename, typename> typename Predicate,
    template <typename...> typename Template>
struct type_list_sort<Predicate, Template<>> {
    using type = Template<>;
};
template <
    template <typename, typename> typename Predicate,
    template <typename...> typename Template, typename Ty>
struct type_list_sort<Predicate, Template<Ty>> {
    using type = Template<Ty>;
};
template <
    template <typename, typename> typename Predicate,
    template <typename...> typename Template, typename Lhs, typename Rhs>
struct type_list_sort<Predicate, Template<Lhs, Rhs>> {
    using type = std::conditional_t<
        Predicate<Rhs, Lhs>::value, Template<Rhs, Lhs>, Template<Lhs, Rhs>>;
};
template <
    template <typename, typename> typename Predicate,
    template <typename...> typename Template, typename... Tys>
struct type_list_sort<Predicate, Template<Tys...>> {
    using sorter = _metafn_sort::sort<Predicate, Template, Tys...>;
    using type   = typename sorter::type;
};
ATOM_EXPORT template <
    template <typename, typename> typename Predicate, typename TypeList>
using type_list_sort_t = type_list_sort<Predicate, TypeList>::type;

} // namespace neutron
