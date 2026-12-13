// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstddef>
    #include <cstdint>
#endif
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT enum class stage : std::uint8_t {
    prestartup,
    startup,
    poststartup,
    first,
    events,
    preupdate,
    update,
    postupdate,
    render,
    last,
    shutdown
};

/// @brief Number of stages.
ATOM_EXPORT inline constexpr std::size_t num_stages =
    static_cast<std::size_t>(stage::shutdown) + 1;

ATOM_EXPORT constexpr bool is_hifreq_stage(stage stage) noexcept {
    using enum ::neutron::stage;
    return stage >= events && stage <= render;
}

} // namespace neutron
