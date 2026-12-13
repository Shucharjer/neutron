// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <chrono>
    #include <cstddef>
    #include <deque>
    #include <memory>
    #include <stdexcept>
    #include <tuple>
    #include <utility>
#endif
#include "neutron/detail/concepts/allocator.hpp"
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/ecs/compile-time/queries.hpp"
#include "neutron/detail/ecs/concepts/stage.hpp"
#include "neutron/detail/ecs/core/command_buffer.hpp"
#include "neutron/detail/ecs/runtime/conditional_sender.hpp"
#include "neutron/detail/ecs/runtime/tasks.hpp"
#include "neutron/detail/execution/core.hpp"
#include "neutron/detail/memory/rebind_alloc.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

namespace internal {

/// @brief Construction arguments forwarded through tuples of nonmovable worlds.
template <typename Alloc>
struct run_env_config {
    const Alloc& alloc;
    std::size_t parallelism;
};

/// @brief The interval between the frames of a world: fixed by its
/// descriptor, or set at run time with a dynamic tick rate.
template <typename Descriptor>
class world_tick_interval {
public:
    static constexpr auto get_tick_interval() noexcept {
        constexpr double rate = get_forward_tick_rate(Descriptor{});
        return std::chrono::duration<double>{ rate == 0.0 ? 0.0 : 1.0 / rate };
    }
};

template <typename Descriptor>
requires(get_forward_tick_rate(Descriptor{}) < 0.0)
class world_tick_interval<Descriptor> {
public:
    ATOM_ATTRS(ATOM_NODISCARD) int get_tick_rate() const noexcept {
        return rate_;
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    std::chrono::duration<double> get_tick_interval() const noexcept {
        return interval_;
    }

    void set_tick_rate(int tick_rate) {
        if (tick_rate < 0) {
            throw std::invalid_argument("tick rate must be nonnegative");
        }
        rate_ = tick_rate;
        interval_ =
            std::chrono::duration<double>{ tick_rate == 0 ? 0.0
                                                          : 1.0 / tick_rate };
    }

private:
    int rate_ = default_tick_rate;
    std::chrono::duration<double> interval_{ 1.0 / default_tick_rate };
};

} // namespace internal

/**
 * @brief The state a world needs to run, which lives as long as the world: the
 * clock of each stage and of each system, and the tick rate of the world.
 *
 * It is held by a run_env next to its world, see `run_env::params`.
 */
ATOM_EXPORT template <
    typename Descriptor, unfancy_allocator Alloc = std::allocator<std::byte>>
class world_state : public internal::world_tick_interval<Descriptor> {
public:
    using allocator_type = Alloc;

    /// @brief Creates the small command buffers of the systems taking a
    /// `command_list`; they borrow blocks from the pool when they are full.
    template <typename Al = Alloc>
    explicit world_state(const Al& alloc = {}, std::size_t parallelism = 1)
        : pool_(Alloc{ alloc }),
          buffers_(rebind_alloc_t<Alloc, command_buffer<Alloc>>{ alloc }) {
        const std::size_t count =
            internal::world_command_buffers<Descriptor>(parallelism);
        for (std::size_t index = 0; index < count; ++index) {
            buffers_.emplace_back(&pool_, alloc);
        }
    }

    template <typename Al>
    explicit world_state(internal::run_env_config<Al> config)
        : world_state(config.alloc, config.parallelism) {}

    world_state(const world_state&)            = delete;
    world_state& operator=(const world_state&) = delete;

    /// @brief Runs the systems of `Stage` of `world` as a sender.
    template <stage Stage, typename World, execution::scheduler Scheduler>
    ATOM_ATTRS(ATOM_NODISCARD)
    execution::sender auto run(
        World& world, Scheduler scheduler,
        _time_point_t time = _time_point_t::clock::now()) & {
        auto& tasks = std::get<static_cast<std::size_t>(Stage)>(tasks_);
        if constexpr (
            std::remove_reference_t<decltype(tasks)>::plan::count == 0) {
            return execution::just();
        } else {
            auto sender = tasks.run(world, buffers_, scheduler, time);
            if constexpr (
                is_hifreq_stage(Stage) &&
                get_forward_tick_rate(Descriptor{}) != 0.0) {
                return internal::conditional_sender{
                    tasks.clock.due(time, this->get_tick_interval()),
                    std::move(sender) | execution::then([&tasks, time] {
                        tasks.clock.complete(time);
                    }),
                };
            } else {
                return sender;
            }
        }
    }

    /// @brief Sets the tick rate of a system with a `dynamic_tick_rate`.
    template <stage Stage, auto Function>
    void set_system_tick_rate(int rate) {
        using plan =
            internal::task_plan<decltype(get_systems<Stage>(Descriptor{}))>;
        constexpr auto index = plan::template index_of<Function>();
        static_assert(
            index < plan::count, "system was not added to this stage");
        if constexpr (index < plan::count) {
            static_assert(
                is_hifreq_stage(Stage) && plan::tick_rates[index] < 0,
                "system requires dynamic_tick_rate in a high-frequency stage");
            auto& tasks = std::get<static_cast<std::size_t>(Stage)>(tasks_);
            std::get<index>(tasks.clocks).set_tick_rate(rate);
        }
    }

private:
    ATOM_NO_UNIQUE_ADDR internal::world_tasks<Descriptor> tasks_;
    /// @brief Shared pool, destroyed after all borrowing buffers.
    command_block_pool<Alloc> pool_;
    /// @brief Stages share buffers indexed by each system's command_list_index.
    std::deque<
        command_buffer<Alloc>, rebind_alloc_t<Alloc, command_buffer<Alloc>>>
        buffers_;
};

} // namespace neutron
