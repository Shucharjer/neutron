#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <cstdint>
#endif
#include "neutron/detail/ecs/compile-time/descriptions/add_systems/graph_builder.hpp"
#include "neutron/detail/ecs/compile-time/descriptions/add_systems/system_spec.hpp"
#include "neutron/detail/metafn/size.hpp"

namespace neutron {

/**
 * @brief Facts about the dependency graph of a stage, derived once from
 * `graph_builder<Tasks>::make()`.
 */
ATOM_EXPORT template <typename Tasks>
struct system_graph {
    static constexpr std::size_t count =
        value_list_size_v<typename Tasks::spec_list>;

    using _index_t = std::uint16_t;

    /// @brief Predecessors of each system: `predecessors[i]` lists the
    /// systems that must finish before system i starts.
    static constexpr auto predecessors = graph_builder<Tasks>::build();

    /// @brief Number of predecessors of each system.
    static constexpr auto in_degrees = []() -> std::array<_index_t, count> {
        std::array<_index_t, count> result{};
        for (std::size_t task = 0; task < count; ++task) {
            result[task] = static_cast<_index_t>(predecessors[task].size());
        }
        return result;
    }();

    static constexpr std::size_t edge_count = [] {
        std::size_t result = 0;
        for (const auto& preds : predecessors) {
            result += preds.size();
        }
        return result;
    }();
    static_assert(
        edge_count <= (std::numeric_limits<_index_t>::max)(), // NOLINT
        "too many dependencies in one stage: edges are indexed with 16 bits");

private:
    static constexpr auto _successors = [] {
        std::array<_index_t, count + 1> offsets{};
        for (const auto& preds : predecessors) {
            for (auto dependency : preds) {
                ++offsets[dependency + 1];
            }
        }
        for (std::size_t task = 0; task < count; ++task) {
            offsets[task + 1] += offsets[task];
        }
        std::array<_index_t, edge_count> succs{};
        auto next = offsets;
        for (std::size_t task = 0; task < count; ++task) {
            for (auto dependency : predecessors[task]) {
                succs[next[dependency]++] = static_cast<_index_t>(task);
            }
        }
        return std::pair{ offsets, succs };
    }();

    // Kahn's algorithm; stops early on a cycle.
    static constexpr auto _topology =
        []() -> std::pair<std::array<_index_t, count>, std::size_t> {
        std::array<_index_t, count> order{};
        auto pending     = in_degrees;
        std::size_t size = 0;
        for (std::size_t task = 0; task < count; ++task) {
            if (pending[task] == 0) {
                order[size++] = static_cast<_index_t>(task);
            }
        }
        for (std::size_t head = 0; head < size; ++head) {
            const auto task = order[head];
            for (auto edge = _successors.first[task];
                 edge != _successors.first[task + 1]; ++edge) {
                const auto succ = _successors.second[edge];
                if (--pending[succ] == 0) {
                    order[size++] = succ;
                }
            }
        }
        return std::pair{ order, size };
    }();

public:
    /// @brief Successors in CSR form: those of system i are
    /// `successors[successor_offsets[i]]` up to
    /// `successors[successor_offsets[i + 1]]`, ascending.
    static constexpr auto successor_offsets = _successors.first;
    static constexpr auto successors        = _successors.second;

    /// @brief Whether the dependencies are free of cycles.
    static constexpr bool acyclic = _topology.second == count;

    /// @brief The systems in an order compatible with their dependencies;
    /// only meaningful if `acyclic`.
    static constexpr auto topological_order = _topology.first;

    /// @brief `ancestors[i][j]`: system j must finish before system i
    /// starts, directly or transitively. Two systems neither of which is an
    /// ancestor of the other may run at the same time.
    static constexpr auto ancestors =
        []() -> std::array<std::array<bool, count>, count> {
        std::array<std::array<bool, count>, count> result{};
        if constexpr (acyclic) {
            for (auto task : topological_order) {
                for (auto dependency : predecessors[task]) {
                    result[task][dependency] = true;
                    for (std::size_t k = 0; k < count; ++k) {
                        result[task][k] =
                            result[task][k] || result[dependency][k];
                    }
                }
            }
        }
        return result;
    }();

    /// @brief Whether systems i and j are ordered by their dependencies.
    static constexpr bool ordered(std::size_t i, std::size_t j) noexcept {
        return ancestors[i][j] || ancestors[j][i];
    }
};

} // namespace neutron
