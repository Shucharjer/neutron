// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
    #include <cstddef>
    #include <cstdint>
    #include <limits>
    #include <stdexcept>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/ecs/compile-time/conflict.hpp"
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/ecs/compile-time/individual.hpp"
#include "neutron/detail/ecs/compile-time/queries.hpp"
#include "neutron/detail/ecs/compile-time/tick_rate.hpp"
#include "neutron/detail/ecs/concepts/stage.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron::internal {

template <typename Tasks>
struct task_plan;

template <stage Stage, system_spec... Specs>
struct task_plan<_add_systems_t<Stage, Specs...>> {
    using graph    = system_graph<_add_systems_t<Stage, Specs...>>;
    using _index_t = graph::_index_t;

    template <system_spec Spec>
    static constexpr bool throttled_v =
        is_hifreq_stage(Stage) && system_traits<decltype(Spec)>::tick_rate != 0;

    static_assert(
        graph_builder<_add_systems_t<Stage, Specs...>>::references_resolved(),
        ATOM_LITERAL(
            "a dependency references a system that was not added to this stage"));
    static_assert(report_stage_conflict<
                  find_stage_conflict<Stage, Specs...>(), Specs...>());

    /// @brief Marks "no node" in the tables below.
    static constexpr _index_t npos = (std::numeric_limits<_index_t>::max)();

    using specs                        = value_list<Specs...>;
    static constexpr std::size_t count = sizeof...(Specs);
    static_assert(count < npos, "too many systems in one stage");

    /// @brief An individual system is always dispatched to the scheduler,
    /// never run inline on the thread of its predecessor.
    static constexpr std::array<bool, count> individual{
        system_traits<decltype(Specs)>::individual...
    };
    static constexpr std::array<int, count> tick_rates{
        system_traits<decltype(Specs)>::tick_rate...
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
        system_traits<decltype(Specs)>::exclusive...
    };

    /// @brief Index of the command buffer of each system taking a
    /// `command_list`, in the order of the systems; `npos` for the others.
    static constexpr auto _command_lists = [] {
        constexpr std::array<bool, count> takes{
            system_traits<decltype(Specs)>::use_command_list...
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

    /// @brief Fixed buffers and systems whose buffer count is resolved at run
    /// time.
    static constexpr auto command_buffer_requirements = [] {
        constexpr std::array<std::size_t, count> parallelism{
            system_traits<decltype(Specs)>::parallelism...
        };
        std::pair<std::size_t, std::size_t> result{};
        for (std::size_t task = 0; task < count; ++task) {
            if (command_list_index[task] == npos) {
                continue;
            }
            if (parallelism[task] == 0) {
                ++result.second;
            } else if (
                parallelism[task] >
                (std::numeric_limits<std::size_t>::max)() - result.first) {
                throw std::length_error("command buffer count overflow");
            } else {
                result.first += parallelism[task];
            }
        }
        return result;
    }();

    static constexpr std::size_t
        command_buffer_count(std::size_t parallelism = 1) {
        const auto [fixed, dynamic] = command_buffer_requirements;
        parallelism                 = (std::max)(parallelism, std::size_t{ 1 });
        if (dynamic != 0 &&
            parallelism >
                ((std::numeric_limits<std::size_t>::max)() - fixed) / dynamic) {
            throw std::length_error("command buffer count overflow");
        }
        return fixed + dynamic * parallelism;
    }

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
            system_spec_matches<Specs, Fn>()...
        };
        return static_cast<std::size_t>(
            std::ranges::find(matches, true) - matches.begin());
    }

    static constexpr auto preds        = graph::in_degrees;
    static constexpr auto succ_offsets = graph::successor_offsets;
    static constexpr auto succs        = graph::successors;

    struct _trigger {
        _index_t source;
        _index_t handler;
        bool stopped;
        bool error;
    };

    static constexpr auto triggers = [] {
        using builder = graph_builder<_add_systems_t<Stage, Specs...>>;
        struct table {
            std::array<_index_t, count + 1> offsets{};
            std::array<_trigger, graph::edge_count> edges{};
            std::array<_index_t, count> error_slot{};
            std::size_t errors = 0;
            std::size_t size   = 0;
        } result;
        result.error_slot.fill(npos);
        for (_index_t handler = 0; handler < count; ++handler) {
            for (auto source : graph::predecessors[handler]) {
                const auto condition = builder::condition(handler, source);
                if (!condition.stopped && !condition.error) {
                    continue;
                }
                result.edges[result.size++] = { static_cast<_index_t>(source),
                                                handler, condition.stopped,
                                                condition.error };
                if (condition.error && result.error_slot[source] == npos) {
                    result.error_slot[source] =
                        static_cast<_index_t>(result.errors++);
                }
            }
            result.offsets[handler + 1] = static_cast<_index_t>(result.size);
        }
        return result;
    }();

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

/// @brief Whether any stage needs a runtime parallelism value for its buffers.
template <typename Descriptor>
inline constexpr bool dynamic_command_buffers =
    []<std::size_t... Stages>(std::index_sequence<Stages...>) {
        return (
            false || ... ||
            (task_plan<decltype(get_systems<static_cast<stage>(Stages)>(
                 Descriptor{}))>::command_buffer_requirements.second != 0));
    }(std::make_index_sequence<num_stages>());

/// @brief Largest per-stage buffer requirement after resolving parallelism.
template <typename Descriptor>
constexpr std::size_t world_command_buffers(std::size_t parallelism = 1) {
    return [&]<std::size_t... Stages>(std::index_sequence<Stages...>) {
        const std::array<std::size_t, num_stages> counts{
            task_plan<decltype(get_systems<static_cast<stage>(Stages)>(
                Descriptor{}))>::command_buffer_count(parallelism)...
        };
        return *std::ranges::max_element(counts);
    }(std::make_index_sequence<num_stages>());
}

} // namespace neutron::internal
