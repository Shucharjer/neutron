// IWYU pragma: private, include <neutecs/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstddef>
    #include <cstdint>
#endif
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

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
    using enum ::neutecs::stage;
    return stage >= events && stage <= render;
}

} // namespace neutecs
