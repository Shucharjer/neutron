#pragma once
#include "neutron/detail/metafn/specific.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <int Ticks>
struct tick_rate_t {
    static constexpr int value = Ticks;
};

ATOM_EXPORT template <int Ticks>
inline constexpr tick_rate_t<Ticks> tick_rate;

ATOM_EXPORT inline constexpr auto dynamic_tick_rate = tick_rate<-1>;

// default tick rate if declared dynamic
ATOM_EXPORT inline constexpr int default_tick_rate = 120;

ATOM_EXPORT template <typename Val>
using is_tick_rate = is_specific_value_list<tick_rate_t, Val>;

} // namespace neutron
