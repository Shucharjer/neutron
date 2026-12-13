#pragma once
#include "neutron/detail/ecs/compile-time/descriptions/execute/group.hpp"
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/ecs/compile-time/individual.hpp"
#include "neutron/detail/ecs/compile-time/tick_rate.hpp"

namespace neutron {

template <auto... Args>
struct execute_t : description_tag {

    /* no or only one tick rate spec
     * execute individual or in group, defaultly in group<0>
     */

    using list_t  = value_list<Args...>;
    using tlist_t = type_list<decltype(Args)...>;

    static constexpr std::size_t _num_tick_rate =
        type_list_size_v<type_list_filter_t<is_tick_rate, tlist_t>>;

    static_assert(_num_tick_rate <= 1, "could only specify tick rate once");

    static constexpr int _tick_rate = []() -> int {
        if constexpr (_num_tick_rate == 0) {
            return 0;
        } else {
            constexpr auto index =
                []<std::size_t... Is>(std::index_sequence<Is...>) {
                    constexpr auto num = sizeof...(Args);
                    auto index         = num;
                    auto curr          = 0;
                    ((index == num &&
                              is_tick_rate<
                                  std::remove_cvref_t<decltype(Args)>>::value
                          ? index = curr
                          : 0,
                      ++curr),
                     ...);
                    return index;
                }(std::make_index_sequence<sizeof...(Args)>());
            using _tick_rate_t = std::remove_cvref_t<
                decltype(value_list_element_v<index, value_list<Args...>>)>;
            return _tick_rate_t::value;
        }
    }();

    static constexpr bool _has_dynamic_tick_rate = _tick_rate < 0;

    // 0 or 1 if well-formed
    static constexpr std::size_t _individual_count =
        _count_if_is_type<list_t, individual_t>::value;

    static_assert(
        _individual_count <= 1, "'individual' could only be apply once");

    // 0 or 1 if well-formed
    static constexpr std::size_t _group_count =
        (_has_same_template<std::remove_cvref_t<decltype(Args)>, group_t<0>> +
         ...);

    static_assert(_group_count <= 1, "a world could only belongs to one group");

    static_assert(
        (_individual_count + _group_count) <= 1,
        "'individual' and 'group' could not appear at same time");

    static constexpr bool _is_individual = _individual_count != 0;
    static constexpr bool _is_in_group   = _group_count != 0;

    static constexpr std::size_t _group_id = [] {
        if constexpr (_group_count == 0) {
            return std::size_t{ 0 };
        } else {
            constexpr auto pos = []<std::size_t... Is>(
                                     std::index_sequence<Is...>) {
                constexpr std::size_t num = sizeof...(Args);
                std::size_t index         = num;
                std::size_t curr          = 0;
                ((index == num &&
                          _has_same_template<
                              std::remove_cvref_t<decltype(Args)>, group_t<0>>
                      ? index = curr
                      : 0,
                  ++curr) &&
                 ...);
                return index;
            }(std::make_index_sequence<sizeof...(Args)>());
            return std::remove_cvref_t<
                decltype(value_list_element_v<pos, value_list<Args...>>)>::id;
        }
    }();

    template <descriptor Desc>
    consteval auto operator()(Desc) const noexcept {
        return cat_or_insert_t<Desc, execute_t>();
    }
};

ATOM_EXPORT template <auto... Args>
inline constexpr execute_t<Args...> execute;

} // namespace neutron
