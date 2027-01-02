// IWYU pragma: private, include <neutecs/ecs.hpp>
#pragma once
#include "neutecs/detail/ecs/concepts/stage.hpp"
#include "neutecs/detail/ecs/fwd.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT struct world_accessor {
    template <internal::world World>
    ATOM_ATTRS(ATOM_NODISCARD)
    static decltype(auto) base(World& world) noexcept {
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
    template <internal::world World>
    static void sync_queriors(World& world) {
        world._sync_queriors();
    }
};

} // namespace neutecs
