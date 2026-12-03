#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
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
#include "neutron/detail/ecs/params/construct.hpp"
#include "neutron/detail/ecs/params/construct/command_list.hpp"
#include "neutron/detail/ecs/params/construct/local.hpp"
#include "neutron/detail/ecs/params/construct/query.hpp"
#include "neutron/detail/ecs/params/global.hpp"
#include "neutron/detail/ecs/runtime/access.hpp"
#include "neutron/detail/ecs/runtime/conditional_sender.hpp"
#include "neutron/detail/ecs/runtime/stage_sender.hpp"

namespace neutron {

namespace internal {

template <bool Enabled>
struct task_clock {
    _time_point_t last{};
    bool started = false;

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
    int rate = 120;
    std::chrono::duration<double> duration{ 1.0 / 120.0 };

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

template <typename Requirement>
struct task_requirement {
    static constexpr bool supported     = false;
    static constexpr bool is_individual = false;
    static constexpr bool has_tick_rate = false;
    static constexpr int tick_rate      = 0;
};

template <auto... Functions>
struct task_requirement<_before_t<Functions...>> : task_requirement<void> {
    static constexpr bool supported = true;
};

template <auto... Functions>
struct task_requirement<_after_t<Functions...>> : task_requirement<void> {
    static constexpr bool supported = true;
};

template <>
struct task_requirement<_individual_t> : task_requirement<void> {
    static constexpr bool supported     = true;
    static constexpr bool is_individual = true;
};

template <int Rate>
struct task_requirement<_tick_rate_t<Rate>> : task_requirement<void> {
    static constexpr bool supported     = true;
    static constexpr bool has_tick_rate = true;
    static constexpr int tick_rate      = Rate;
};

template <typename Spec>
struct task_policy;

template <typename Function, auto... Requirements>
struct task_policy<system_spec<Function, Requirements...>> {
    template <auto Requirement>
    using requirement =
        task_requirement<std::remove_cvref_t<decltype(Requirement)>>;

    static_assert(
        (requirement<Requirements>::supported && ...),
        "unsupported system_spec requirement");
    static_assert(
        (0 + ... + requirement<Requirements>::is_individual) <= 1,
        "individual may only be specified once per system");
    static_assert(
        (0 + ... + requirement<Requirements>::has_tick_rate) <= 1,
        "tick_rate may only be specified once per system");

    static constexpr bool individual =
        (false || ... || requirement<Requirements>::is_individual);
    static constexpr int tick_rate =
        (0 + ... + requirement<Requirements>::tick_rate);
};

template <typename Tasks>
struct task_plan;

template <stage Stage, system_spec... Specs>
struct task_plan<_add_systems_t<Stage, Specs...>> {
    using graph = system_graph<_add_systems_t<Stage, Specs...>>;

    template <system_spec Spec>
    static constexpr bool throttled_v =
        is_hifreq_stage(Stage) && task_policy<decltype(Spec)>::tick_rate != 0;

    static_assert(
        _systems_are_unique<Specs...>(),
        "a system was added more than once to the same stage");
    static_assert(
        graph_builder<_add_systems_t<Stage, Specs...>>::references_resolved(),
        "before() or after() references a system that was not added to this "
        "stage");
    static_assert(
        graph::acyclic,
        "there is a dependency loop. please check the use of 'before' and "
        "'after'");
    static_assert(report_stage_conflict<
                  find_stage_conflict<Stage, Specs...>(), Specs...>());

    /// @brief Marks "no node" in the tables below.
    static constexpr std::uint16_t npos = 0xFFFF;

    using specs                        = value_list<Specs...>;
    static constexpr std::size_t count = sizeof...(Specs);
    static_assert(count < npos, "too many systems in one stage");

    /// @brief An individual system is always dispatched to the scheduler,
    /// never run inline on the thread of its predecessor.
    static constexpr std::array<bool, count> individual{
        task_policy<decltype(Specs)>::individual...
    };
    static constexpr std::array<int, count> tick_rates{
        task_policy<decltype(Specs)>::tick_rate...
    };
    /// @brief Systems that may be not due: those with a tick rate in a
    /// high-frequency stage.
    static constexpr std::array<bool, count> throttled{ throttled_v<Specs>... };
    static constexpr bool any_throttled = (false || ... || throttled_v<Specs>);
    static constexpr bool all_throttled =
        count != 0 && (true && ... && throttled_v<Specs>);
    /// @brief Systems taking `commands`: ordered with every other system of
    /// the stage, so the world is theirs alone while they run.
    static constexpr std::array<bool, count> exclusive{
        system_access<Specs>::exclusive...
    };

    /// @brief Index of the command buffer of each system taking a
    /// `command_list`, in the order of the systems; `npos` for the others.
    static constexpr auto _command_lists = [] {
        constexpr std::array<bool, count> takes{
            system_access<Specs>::command_list...
        };
        std::array<std::uint16_t, count> index{};
        std::size_t size = 0;
        for (std::size_t task = 0; task < count; ++task) {
            index[task] =
                takes[task] ? static_cast<std::uint16_t>(size++) : npos;
        }
        return std::pair{ index, size };
    }();
    static constexpr auto command_list_index        = _command_lists.first;
    static constexpr std::size_t command_list_count = _command_lists.second;

    /// @brief Where the command list of each system is applied: right
    /// before the first system taking `commands` that runs after it (its
    /// index), or at the end of the stage (`count`). Both are points where
    /// nothing else uses the world.
    static constexpr auto flush_point = [] {
        std::array<std::size_t, count> result{};
        for (std::size_t task = 0; task < count; ++task) {
            result[task] = count;
            for (auto other : graph::topological_order) {
                if (exclusive[other] && graph::ancestors[other][task]) {
                    result[task] = other;
                    break;
                }
            }
        }
        return result;
    }();

    template <std::size_t Point>
    static consteval std::size_t _flush_count() noexcept {
        std::size_t result = 0;
        for (std::size_t task = 0; task < count; ++task) {
            result +=
                command_list_index[task] != npos && flush_point[task] == Point;
        }
        return result;
    }

    /// @brief The command buffers applied at `Point` (see `flush_point`), in
    /// the topological order of their systems: a stage has the effect of
    /// running its systems one by one in that order, each command list
    /// applied at its flush point.
    template <std::size_t Point>
    static consteval auto flushed_at() noexcept {
        std::array<std::uint16_t, _flush_count<Point>()> result{};
        std::size_t size = 0;
        for (auto task : graph::topological_order) {
            if (command_list_index[task] != npos &&
                flush_point[task] == Point) {
                result[size++] = command_list_index[task];
            }
        }
        return result;
    }

    /// @brief Position of the system `Fn` in this stage, or `count`.
    template <auto Fn>
    static consteval std::size_t index_of() noexcept {
        constexpr std::array<bool, count> matches{
            _task_spec_matches<Specs, Fn>()...
        };
        return static_cast<std::size_t>(
            std::ranges::find(matches, true) - matches.begin());
    }

    static constexpr auto preds        = graph::in_degrees;
    static constexpr auto succ_offsets = graph::successor_offsets;
    static constexpr auto succs        = graph::successors;

    /// @brief Systems without predecessors, ascending; `root_count` are valid.
    static constexpr auto _roots = [] {
        std::array<std::uint16_t, count> result{};
        std::size_t size = 0;
        for (std::size_t task = 0; task < count; ++task) {
            if (preds[task] == 0) {
                result[size++] = static_cast<std::uint16_t>(task);
            }
        }
        return std::pair{ result, size };
    }();
    static constexpr auto roots             = _roots.first;
    static constexpr std::size_t root_count = _roots.second;

    /// @brief The first successor of `[begin, end)` that is not individual,
    /// or `npos`.
    static consteval auto _first_inline(
        const std::uint16_t* begin, const std::uint16_t* end) noexcept
        -> std::uint16_t {
        for (; begin != end; ++begin) {
            if (!individual[*begin]) {
                return *begin;
            }
        }
        return npos;
    }

    // When a node finishes, the first ready non-individual successor runs
    // inline and the others are dispatched. A non-individual system that is
    // the first non-individual successor of each of its predecessors (or the
    // first non-individual root) is therefore never dispatched, and needs no
    // slot for a scheduled operation.
    static consteval auto _compute_slots() noexcept {
        std::array<bool, count> always_inline{};
        for (std::size_t task = 0; task < count; ++task) {
            always_inline[task] = !individual[task];
        }
        if (root_count != 0) {
            const auto inline_root =
                _first_inline(roots.data(), roots.data() + root_count);
            // Not `&=`: MSVC fails to evaluate it on `bool` in constant
            // expressions.
            for (std::size_t k = 0; k < root_count; ++k) {
                always_inline[roots[k]] =
                    always_inline[roots[k]] && roots[k] == inline_root;
            }
        }
        for (std::size_t task = 0; task < count; ++task) {
            const auto* begin = succs.data() + succ_offsets[task];
            const auto* end   = succs.data() + succ_offsets[task + 1];
            const auto first  = _first_inline(begin, end);
            for (const auto* it = begin; it != end; ++it) {
                always_inline[*it] = always_inline[*it] && *it == first;
            }
        }
        std::array<std::uint16_t, count> slot_of{};
        std::size_t size = 0;
        for (std::size_t task = 0; task < count; ++task) {
            slot_of[task] =
                always_inline[task] ? npos : static_cast<std::uint16_t>(size++);
        }
        return std::pair{ slot_of, size };
    }
    static constexpr auto _slots = _compute_slots();
    /// @brief Dispatch slot of each system, or `npos` if it always runs
    /// inline.
    static constexpr auto slot_of           = _slots.first;
    static constexpr std::size_t slot_count = _slots.second;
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
        is_hifreq_stage(Stage) ? task_policy<decltype(Specs)>::tick_rate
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

    template <std::size_t Index, typename World>
    void invoke(World& world, _time_point_t time) {
        if (!due<Index>(time)) {
            return;
        }
        auto& timer = std::get<Index>(clocks);
        static constexpr auto spec =
            value_list_element_v<Index, typename plan::specs>;
        [&world]<typename... Args>(type_list<Args...>) {
            auto make_param = [&world]<typename Param>() -> decltype(auto) {
                if constexpr (_is_global<Param>::value) {
                    return Param{};
                } else {
                    return construct_from_world<Stage, spec.fn, Param>(world);
                }
            };
            static_cast<void>(
                spec.fn(make_param.template operator()<Args>()...));
        }(typename decltype(spec)::fn_args{});
        timer.complete(time);
    }

    /// @brief Before any system of the stage runs: the world is not in use.
    template <typename World>
    static void prepare(World& world) {
        world_accessor::sync_queriors(world);
    }

    /// @brief Before system `Index` runs, or is skipped. Before a system
    /// taking `commands`, everything before it finished and nothing after it
    /// started: the command lists of the systems before it are applied.
    template <std::size_t Index, typename World>
    static void before(World& world) {
        if constexpr (plan::template flushed_at<Index>().size() != 0) {
            _apply(world, plan::template flushed_at<Index>());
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
    template <typename World>
    static void finish(World& world) {
        if constexpr (plan::template flushed_at<plan::count>().size() != 0) {
            _apply(world, plan::template flushed_at<plan::count>());
        }
    }

    template <typename World, std::size_t Size>
    static void
        _apply(World& world, const std::array<std::uint16_t, Size>& buffers) {
        auto* stage_buffers = world_accessor::command_buffers<Stage>(world);
        auto& base          = world_accessor::base(world);
        for (auto index : buffers) {
            stage_buffers[index].apply(base);
        }
    }

    /// @brief Runs the systems of this stage as a sender (see `stage_sender`).
    template <typename World, execution::scheduler Scheduler>
    auto run(World& world, Scheduler scheduler, _time_point_t time) {
        return stage_sender<stage_tasks, World, Scheduler>{
            *this, world, std::move(scheduler), time
        };
    }
};

template <typename Descriptor, std::size_t... Indices>
auto make_stage_tasks(std::index_sequence<Indices...>)
    -> std::tuple<stage_tasks<Descriptor, static_cast<stage>(Indices)>...>;

template <typename Descriptor>
using world_tasks = decltype(make_stage_tasks<Descriptor>(
    std::make_index_sequence<_stage_count>{}));

} // namespace internal
} // namespace neutron
