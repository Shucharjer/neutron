// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#include "neutron/detail/ecs/concepts/stage.hpp"
#include "neutron/detail/ecs/fwd.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT struct world_accessor {
    template <internal::world World>
    ATOM_ATTRS(ATOM_NODISCARD) static decltype(auto) base(World& world) noexcept {
        return world._base();
    }
    template <internal::world World>
    static auto& archetypes(World& world) noexcept {
        return world.archetypes_;
    }
    template <internal::world World>
    static auto& entities(World& world) noexcept {
        return world.entities_;
    }
    template <internal::world World>
    static auto& locals(World& world) noexcept {
        return world.locals_;
    }
    template <internal::world World>
    static auto& resources(World& world) noexcept {
        return world.resources_;
    }
    template <internal::world World>
    static auto& queries(World& world) noexcept {
        return world.queries_;
    }
    template <internal::world World>
    static auto version(World& world) noexcept {
        return world.version_;
    }
    /// @brief The command buffers of the systems of `Stage` taking a
    /// `command_list`, in the order of the systems.
    template <stage Stage, internal::world World>
    static auto* command_buffers(World& world) noexcept {
        return world.template _command_buffers<Stage>();
    }
    template <internal::world World>
    static auto& stop_source(World& world) noexcept {
        return world.stop_source_;
    }
    template <internal::world World>
    static void sync_queriors(World& world) {
        world._sync_queriors();
    }
};

} // namespace neutron
