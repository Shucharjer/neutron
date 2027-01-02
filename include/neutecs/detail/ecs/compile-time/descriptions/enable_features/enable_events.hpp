#pragma once
#include "neutecs/detail/ecs/compile-time/descriptions/enable_features/enabled_features.hpp"

namespace neutecs {

struct enable_events_t {
    static constexpr bool enabled_events = true;
};
ATOM_EXPORT inline constexpr enabled_features_t<enable_events_t> enable_events;

} // namespace neutecs
