#pragma once
#include "neutron/detail/ecs/compile-time/descriptions/enable_features/enabled_features.hpp"

namespace neutron {

struct enable_render_t {
    static constexpr bool enabled_render = true;
};
ATOM_EXPORT inline constexpr enabled_features_t<enable_render_t> enable_render;

} // namespace neutron
