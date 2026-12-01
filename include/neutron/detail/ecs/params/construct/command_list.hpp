// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstddef>
#endif
#include "neutron/detail/ecs/compile-time/queries.hpp"
#include "neutron/detail/ecs/concepts/stage.hpp"
#include "neutron/detail/ecs/core/world_accessor.hpp"
#include "neutron/detail/ecs/fwd.hpp"
#include "neutron/detail/ecs/params/command_list.hpp"
#include "neutron/detail/ecs/params/construct.hpp"

namespace neutron {

namespace internal {
template <typename Tasks>
struct task_plan;
} // namespace internal

/// Each system taking a `command_list` records into a buffer of its own; the
/// stage applies it at the system's flush point, see `task_plan::flush_point`.
template <stage Stage, auto Sys, typename Alloc>
struct construct_from_world_t<Stage, Sys, basic_command_list<Alloc>> {
    template <internal::world World>
    auto operator()(World& world) const noexcept -> basic_command_list<Alloc> {
        using plan            = internal::task_plan<decltype(get_systems<Stage>(
            typename World::descriptor_type{}))>;
        constexpr auto system = plan::template index_of<Sys>();
        static_assert(system < plan::count, "the system is not in this stage");
        return basic_command_list<Alloc>{
            world_accessor::command_buffers<Stage>(
                world)[plan::command_list_index[system]]
        };
    }
};

} // namespace neutron
