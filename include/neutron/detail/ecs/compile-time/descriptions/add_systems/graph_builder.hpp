#pragma once
#include "neutron/detail/containers/inplace_vector_impl.hpp"
#include "neutron/detail/ecs/compile-time/descriptions/add_systems/requires.hpp"
#include "neutron/detail/ecs/compile-time/descriptions/add_systems/system_spec.hpp"
#include "neutron/detail/ecs/concepts/stage.hpp"
#include "neutron/detail/metafn/element.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <typename>
class graph_builder;

ATOM_EXPORT template <system_spec Spec, auto Fn>
consteval bool system_spec_matches() {
    if constexpr (requires { Spec.fn == Fn; }) {
        using function_type =
            std::common_type_t<decltype(Spec.fn), decltype(Fn)>;
        return std::same_as<
            std::integral_constant<function_type, Spec.fn>,
            std::integral_constant<function_type, Fn>>;
    } else {
        return false;
    }
}

template <std::size_t I, system_spec Spec, system_spec... Specs>
consteval bool _systems_have_match() noexcept {
    using list_t = value_list<Specs...>;
    return []<std::size_t... J>(std::index_sequence<J...>) {
        return (
            system_spec_matches<
                Spec, value_list_element_v<I + J, list_t>.fn>() ||
            ...);
    }(std::make_index_sequence<sizeof...(Specs) - I>());
}

ATOM_EXPORT template <system_spec... Specs>
consteval bool systems_are_unique() noexcept {
    using list_t = value_list<Specs...>;
    return ![]<std::size_t... I>(std::index_sequence<I...>) {
        return (
            _systems_have_match<
                I + 1, value_list_element_v<I, list_t>, Specs...>() ||
            ...);
    }(std::make_index_sequence<sizeof...(Specs)>());
}

template <
    template <stage, system_spec...> typename Template, stage Stage,
    system_spec... Specs>
class graph_builder<Template<Stage, Specs...>> {
    static constexpr std::size_t count = sizeof...(Specs);
    using graph_t = std::array<inplace_vector<std::size_t, count>, count>;

    struct _condition {
        bool stopped = false;
        bool error   = false;
    };

    struct _graph {
        graph_t predecessors{};
        std::array<std::array<_condition, count>, count> conditions{};
    };

    static constexpr void _add_edge(
        graph_t& graph, std::size_t task, std::size_t dependency) noexcept {
        for (auto existing : graph[task]) {
            if (existing == dependency) {
                return;
            }
        }
        graph[task].emplace_back(dependency);
    }

    template <auto Fn>
    static consteval std::size_t _task_index() noexcept {
        std::size_t result  = count;
        std::size_t current = 0;
        ((result == count && system_spec_matches<Specs.fn, Fn>()
              ? result = current
              : result,
          ++current),
         ...);
        return result;
    }

    // References to systems that are not (yet) in this stage are skipped
    // here: a fragment may depend on systems another fragment adds later.
    // `references_resolved` reports them once the stage is consumed.

    template <std::size_t Task, auto Fn>
    static constexpr void
        _add_after_edge(_graph& graph, _condition condition) noexcept {
        constexpr auto dependency = _task_index<Fn>();
        if constexpr (dependency < count) {
            _add_edge(graph.predecessors, Task, dependency);
            auto& edge = graph.conditions[Task][dependency];
            edge.stopped |= condition.stopped;
            edge.error |= condition.error;
        }
    }

    template <std::size_t Task, auto Fn>
    static constexpr void _add_before_edge(graph_t& graph) noexcept {
        constexpr auto dependent = _task_index<Fn>();
        if constexpr (dependent < count) {
            _add_edge(graph, dependent, Task);
        }
    }

    template <template <auto...> typename Requirement, auto... Fn>
    requires(
        std::same_as<Requirement<Fn...>, after_t<Fn...>> ||
        std::same_as<Requirement<Fn...>, before_t<Fn...>> ||
        std::same_as<Requirement<Fn...>, when_stopped_t<Fn...>> ||
        std::same_as<Requirement<Fn...>, when_error_t<Fn...>>)
    static consteval bool _resolved(Requirement<Fn...>) noexcept {
        return ((_task_index<Fn>() < count) && ...);
    }

    template <typename Requirement>
    static consteval bool _resolved(Requirement) noexcept {
        return true;
    }

    template <typename Fn, auto... Req>
    static consteval bool _spec_resolved(system_spec<Fn, Req...>) noexcept {
        return (true && ... && _resolved(Req));
    }

    template <std::size_t Task, auto... Fn>
    static constexpr void
        _add_requirement(_graph& graph, after_t<Fn...>) noexcept {
        (_add_after_edge<Task, Fn>(graph, {}), ...);
    }

    template <std::size_t Task, auto... Fn>
    static constexpr void
        _add_requirement(_graph& graph, when_stopped_t<Fn...>) noexcept {
        (_add_after_edge<Task, Fn>(graph, { true, false }), ...);
    }

    template <std::size_t Task, auto... Fn>
    static constexpr void
        _add_requirement(_graph& graph, when_error_t<Fn...>) noexcept {
        (_add_after_edge<Task, Fn>(graph, { false, true }), ...);
    }

    template <std::size_t Task, auto... Fn>
    static constexpr void
        _add_requirement(_graph& graph, before_t<Fn...>) noexcept {
        (_add_before_edge<Task, Fn>(graph.predecessors), ...);
    }

    template <std::size_t, typename Requirement>
    static constexpr void _add_requirement(_graph&, Requirement) noexcept {}

    template <std::size_t Task, typename Fn, auto... Req>
    static constexpr void
        _add_task_edges(_graph& graph, system_spec<Fn, Req...>) noexcept {
        (_add_requirement<Task>(graph, Req), ...);
    }

    static constexpr auto _data =
        []<std::size_t... Is>(std::index_sequence<Is...>) {
            _graph graph{};
            (_add_task_edges<Is>(graph, Specs), ...);
            return graph;
        }(std::make_index_sequence<count>());

public:
    static consteval auto build() noexcept -> graph_t {
        return _data.predecessors;
    }

    static constexpr auto
        condition(std::size_t task, std::size_t dependency) noexcept {
        return _data.conditions[task][dependency];
    }

    /// @brief Whether all dependencies name systems of this stage.
    static consteval bool references_resolved() noexcept {
        return (true && ... && _spec_resolved(Specs));
    }
};

} // namespace neutron
