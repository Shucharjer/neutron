#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
    #include <cassert>
    #include <chrono>
    #include <cstddef>
    #include <cstdint>
    #include <stdexcept>
    #include <tuple>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/ecs/compile-time/queries.hpp"
#include "neutron/detail/ecs/compile-time/task_plan.hpp"
#include "neutron/detail/ecs/core/world_accessor.hpp"
#include "neutron/detail/ecs/params/command_list.hpp"
#include "neutron/detail/ecs/params/construct.hpp"
#include "neutron/detail/ecs/params/construct/local.hpp"
#include "neutron/detail/ecs/params/construct/query.hpp"
#include "neutron/detail/ecs/params/global.hpp"
#include "neutron/detail/ecs/params/stop_request.hpp"
#include "neutron/detail/ecs/runtime/conditional_sender.hpp"
#include "neutron/detail/ecs/runtime/stage_sender.hpp"

namespace neutron {

namespace internal {

template <bool Enabled>
struct task_clock {
    _time_point_t last{};
    bool started = false;

    ATOM_ATTRS(ATOM_NODISCARD)
    bool
        due(_time_point_t time,
            std::chrono::duration<double> interval) const noexcept {
        return !started || interval.count() == 0.0 || time - last >= interval;
    }

    void complete(_time_point_t time) noexcept {
        last    = time;
        started = true;
    }
};

template <>
struct task_clock<false> {
    ATOM_ATTRS(ATOM_NODISCARD)
    bool due(_time_point_t, std::chrono::duration<double>) const noexcept {
        return true;
    }
    void complete(_time_point_t) noexcept {}
};

template <int Rate>
struct task_tick_rate : task_clock<Rate != 0> {
    static constexpr auto interval() noexcept {
        if constexpr (Rate == 0) {
            return std::chrono::duration<double>::zero();
        } else {
            return std::chrono::duration<double>{ 1.0 / Rate };
        }
    }
};

template <int Rate>
requires(Rate == 0)
struct task_tick_rate<Rate> : task_clock<false> {
    static constexpr auto interval() noexcept {
        return std::chrono::duration<double>::zero();
    }
};

template <int Rate>
requires(Rate < 0)
struct task_tick_rate<Rate> : task_clock<true> {
    int rate = default_tick_rate;
    std::chrono::duration<double> duration{ 1.0 / default_tick_rate };

    auto interval() const noexcept { return duration; }

    void set_tick_rate(int value) {
        if (value < 0) {
            throw std::invalid_argument("tick rate must be nonnegative");
        }
        rate = value;
        duration =
            std::chrono::duration<double>{ value == 0 ? 0.0 : 1.0 / value };
    }
};

template <
    typename Descriptor, stage Stage,
    typename Tasks = decltype(get_systems<Stage>(Descriptor{}))>
struct stage_tasks;

template <typename Descriptor, stage Stage, system_spec... Specs>
struct stage_tasks<Descriptor, Stage, _add_systems_t<Stage, Specs...>> {
    using plan = task_plan<_add_systems_t<Stage, Specs...>>;
    static constexpr int world_rate = get_forward_tick_rate(Descriptor{});
    ATOM_NO_UNIQUE_ADDR task_clock<
        plan::count != 0 && is_hifreq_stage(Stage) && world_rate != 0>
        clock;
    ATOM_NO_UNIQUE_ADDR std::tuple<task_tick_rate<
        is_hifreq_stage(Stage)
            ? system_traits<decltype(Specs)>::tick_rate
            : 0>...>
        clocks;

    /// @brief Whether system `Index` is to run at `time`.
    template <std::size_t Index>
    ATOM_ATTRS(ATOM_NODISCARD)
    bool due(_time_point_t time) const noexcept {
        const auto& timer = std::get<Index>(clocks);
        return timer.due(time, timer.interval());
    }

    /// @brief Whether any system of the stage is to run at `time`.
    ATOM_ATTRS(ATOM_NODISCARD) bool any_due(_time_point_t time) const noexcept {
        return [&]<std::size_t... Is>(std::index_sequence<Is...>) {
            return (false || ... || due<Is>(time));
        }(std::make_index_sequence<plan::count>());
    }

    /// @brief Runs system `Index` if it is due.
    /// @return Whether the system asked, with `stop_request`, to cancel the
    /// systems depending on it.
    template <std::size_t Index, typename World, typename Buffers>
    bool invoke(World& world, Buffers& buffers, _time_point_t time) {
        if (!due<Index>(time)) {
            return false;
        }
        auto& timer = std::get<Index>(clocks);
        static constexpr auto spec =
            value_list_element_v<Index, typename plan::specs>;
        bool cancel = false;
        [&world, &buffers, &cancel]<typename... Args>(type_list<Args...>) {
            auto make_param = [&world, &buffers,
                               &cancel]<typename Param>() -> decltype(auto) {
                if constexpr (_is_global<Param>::value) {
                    return Param{};
                } else if constexpr (
                    param_spec<std::remove_cvref_t<Param>>::command_list) {
                    return Param{ *buffers[plan::command_list_index[Index]] };
                } else if constexpr (
                    std::is_same_v<std::remove_cvref_t<Param>, stop_request>) {
                    return stop_request{ cancel };
                } else {
                    return construct_from_world<Stage, spec.fn, Param>(world);
                }
            };
            static_cast<void>(
                spec.fn(make_param.template operator()<Args>()...));
        }(typename decltype(spec)::arg_list{});
        timer.complete(time);
        return cancel;
    }

    /// @brief The command buffers held by one run of the stage, one per
    /// system taking a `command_list`.
    template <typename World>
    using buffers_t = std::array<
        command_buffer<typename World::allocator_type>*,
        plan::command_list_count>;

    /// @brief Before any system of the stage runs: the world is not in use.
    template <typename World>
    static void prepare(World& world) {
        world_accessor::sync_queriors(world);
    }

    /// @brief Before system `Index` runs, or is skipped. Before a system
    /// taking `commands`, everything before it finished and nothing after it
    /// started: the command lists of the systems before it are applied.
    template <std::size_t Index, typename World, typename Buffers>
    static void before(World& world, Buffers& buffers) {
        if constexpr (plan::template flushed_at<Index>().size() != 0) {
            _apply(world, buffers, plan::template flushed_at<Index>());
            world_accessor::sync_queriors(world);
        }
    }

    /// @brief After system `Index` ran. A system taking `commands` is ordered
    /// with every other one, so nothing else uses the world now.
    template <std::size_t Index, typename World>
    static void after(World& world) {
        if constexpr (plan::exclusive[Index]) {
            world_accessor::sync_queriors(world);
        }
    }

    /// @brief Once every system of the stage finished: applies the command
    /// lists not applied before a system taking `commands`.
    template <typename World, typename Buffers>
    static void finish(World& world, Buffers& buffers) {
        if constexpr (plan::template flushed_at<plan::count>().size() != 0) {
            _apply(world, buffers, plan::template flushed_at<plan::count>());
        }
    }

    template <typename World, typename Buffers, std::size_t Size>
    static void _apply(
        World& world, Buffers& buffers,
        const std::array<std::uint16_t, Size>& indices) {
        auto& base = world_accessor::base(world);
        for (auto index : indices) {
            // Null if the stage ended before its buffers were taken.
            if (buffers[index] != nullptr) {
                buffers[index]->apply(base);
            }
        }
    }

    /// @brief Runs the systems of this stage as a sender (see `stage_sender`).
    /// `buffers` are the command buffers of the world: the first
    /// `command_list_count` of them belong to the systems of this stage.
    template <typename World, typename Buffers, execution::scheduler Scheduler>
    auto
        run(World& world, Buffers& buffers, Scheduler scheduler,
            _time_point_t time) {
        buffers_t<World> slots{};
        for (std::size_t index = 0; index < slots.size(); ++index) {
            slots[index] = &buffers[index];
        }
        return stage_sender<stage_tasks, World, Scheduler>{
            *this, world, slots, std::move(scheduler), time
        };
    }
};

template <typename Descriptor, std::size_t... Indices>
auto make_stage_tasks(std::index_sequence<Indices...>)
    -> std::tuple<stage_tasks<Descriptor, static_cast<stage>(Indices)>...>;

template <typename Descriptor>
using world_tasks = decltype(make_stage_tasks<Descriptor>(
    std::make_index_sequence<num_stages>{}));

} // namespace internal
} // namespace neutron
