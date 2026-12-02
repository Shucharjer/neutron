// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <concepts>
    #include <cstddef>
    #include <cstdint>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/containers/inplace_vector_impl.hpp"
#include "neutron/detail/ecs/concepts/stage.hpp"
#include "neutron/detail/metafn/definition.hpp"
#include "neutron/detail/metafn/element.hpp"
#include "neutron/detail/metafn/filter.hpp"
#include "neutron/detail/metafn/size.hpp"
#include "neutron/detail/metafn/specific.hpp"
#include "neutron/detail/string/tstring.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT struct description_tag {};

ATOM_EXPORT template <typename... Args>
struct world_descriptor_t;

namespace internal {

template <typename T>
constexpr bool _is_world_descriptor = false;
template <typename... Args>
constexpr bool _is_world_descriptor<world_descriptor_t<Args...>> = true;

} // namespace internal

ATOM_EXPORT template <typename T>
concept description =
    std::derived_from<T, description_tag> && !internal::_is_world_descriptor<T>;

template <description... Args>
struct world_descriptor_t<Args...> : Args... {};

ATOM_EXPORT template <typename T>
concept descriptor = internal::_is_world_descriptor<std::remove_cvref_t<T>>;

ATOM_EXPORT inline constexpr world_descriptor_t<> world_desc;

ATOM_EXPORT template <descriptor Descriptor, description Description>
consteval auto operator|(Descriptor desc, Description description) noexcept {
    return description(desc);
}

template <typename Desc1, typename Desc2>
struct _description_compose : description_tag {
    template <descriptor Desc>
    consteval auto operator()(Desc desc) const noexcept {
        return Desc2{}(Desc1{}(desc));
    }
};

ATOM_EXPORT template <description Desc1, description Desc2>
consteval auto operator|(Desc1, Desc2) noexcept {
    return _description_compose<Desc1, Desc2>{};
}

inline namespace _metafn {

template <typename, typename>
constexpr bool _has_same_template = false;
template <template <auto...> typename Tmp, auto... Tys1, auto... Tys2>
constexpr bool _has_same_template<Tmp<Tys1...>, Tmp<Tys2...>> = true;
template <
    template <typename...> typename Tmp, typename... Tys1, typename... Tys2>
constexpr bool _has_same_template<Tmp<Tys1...>, Tmp<Tys2...>> = true;

template <typename List, typename T>
struct _cat_if_same_template {
    using type = List;
};
template <
    template <typename...> typename Tmp, typename... Tys, typename... Args>
struct _cat_if_same_template<Tmp<Tys...>, Tmp<Args...>> {
    using type = Tmp<Tys..., Args...>;
};
template <
    template <stage, typename...> typename Tmp, stage Stage, typename... Tys,
    typename... Args>
struct _cat_if_same_template<Tmp<Stage, Tys...>, Tmp<Stage, Args...>> {
    using type = Tmp<Stage, Tys..., Args...>;
};
template <
    template <stage, auto...> typename Tmp, stage Stage, auto... Vals,
    auto... Args>
struct _cat_if_same_template<Tmp<Stage, Vals...>, Tmp<Stage, Args...>> {
    using type = Tmp<Stage, Vals..., Args...>;
};

ATOM_EXPORT template <typename TypeList, typename T>
struct cat_or_insert;
template <template <typename...> typename Tmp, typename... Tys, typename T>
requires(false || ... || _has_same_template<Tys, T>)
struct cat_or_insert<Tmp<Tys...>, T> {
    using type = Tmp<typename _cat_if_same_template<Tys, T>::type...>;
};
template <template <typename...> typename Tmp, typename... Tys, typename T>
requires(!(false || ... || _has_same_template<Tys, T>))
struct cat_or_insert<Tmp<Tys...>, T> {
    using type = Tmp<Tys..., T>;
};
ATOM_EXPORT template <typename TypeList, typename T>
using cat_or_insert_t = cat_or_insert<TypeList, T>::type;

ATOM_EXPORT template <typename TypeList, typename T>
struct get_if_exist;
template <template <typename...> typename Tmp, typename... Tys, typename T>
struct get_if_exist<Tmp<Tys...>, T> {
    using type = Tmp<>;
};

} // namespace _metafn

template <typename... Features>
struct _enabled_features_t : description_tag, Features... {
    template <descriptor Desc>
    consteval auto operator()(Desc) const noexcept {
        return cat_or_insert_t<Desc, _enabled_features_t<Features...>>();
    }
};

struct _enable_events_t {
    static constexpr bool enabled_events = true;
};
ATOM_EXPORT inline constexpr _enabled_features_t<_enable_events_t>
    enable_events;

struct _enable_render_t {
    static constexpr bool enabled_render = true;
};
ATOM_EXPORT inline constexpr _enabled_features_t<_enable_render_t>
    enable_render;

template <auto... Fn>
struct _before_t {};
ATOM_EXPORT template <auto... Fn>
inline constexpr _before_t<Fn...> before;
template <auto... Fn>
struct _after_t {};
ATOM_EXPORT template <auto... Fn>
inline constexpr _after_t<Fn...> after;

ATOM_EXPORT template <typename Fn, auto... Requires>
struct system_spec;
template <typename Ret, typename... Args, auto... Requires>
struct system_spec<Ret (*)(Args...), Requires...> {
    using fn_t    = Ret (*)(Args...);
    using fn_args = type_list<Args...>;
    fn_t fn;
    consteval system_spec(fn_t fn, decltype(Requires)...) noexcept : fn(fn) {}
};
template <typename Ret, typename... Args, auto... Requires>
struct system_spec<Ret (*)(Args...) noexcept, Requires...> {
    using fn_t    = Ret (*)(Args...) noexcept;
    using fn_args = type_list<Args...>;
    fn_t fn;
    consteval system_spec(fn_t fn, decltype(Requires)...) noexcept : fn(fn) {}
};

template <typename Fn, typename... Requires>
system_spec(Fn, Requires...) -> system_spec<Fn, Requires{}...>;

template <typename Fn>
system_spec(Fn) -> system_spec<Fn>;

struct _individual_t {};
ATOM_EXPORT inline constexpr _individual_t individual;

ATOM_EXPORT template <typename Tasks>
struct graph_builder;

template <stage Stage, system_spec... Specs>
struct _add_systems_t;

template <
    stage Stage1, stage Stage2, system_spec... Specs1, system_spec... Specs2>
constexpr bool _has_same_template<
    _add_systems_t<Stage1, Specs1...>, _add_systems_t<Stage2, Specs2...>> =
    Stage1 == Stage2;

template <system_spec Spec, auto Fn>
consteval bool _task_spec_matches() {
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

template <stage Stage, system_spec... Spec>
class graph_builder<_add_systems_t<Stage, Spec...>> {
    static constexpr std::size_t count = sizeof...(Spec);
    using graph_t = std::array<inplace_vector<std::size_t, count>, count>;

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
        ((result == count && _task_spec_matches<Spec.fn, Fn>()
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
    static constexpr void _add_after_edge(graph_t& graph) noexcept {
        constexpr auto dependency = _task_index<Fn>();
        if constexpr (dependency < count) {
            _add_edge(graph, Task, dependency);
        }
    }

    template <std::size_t Task, auto Fn>
    static constexpr void _add_before_edge(graph_t& graph) noexcept {
        constexpr auto dependent = _task_index<Fn>();
        if constexpr (dependent < count) {
            _add_edge(graph, dependent, Task);
        }
    }

    template <auto... Fn>
    static consteval bool _resolved(_after_t<Fn...>) noexcept {
        return ((_task_index<Fn>() < count) && ...);
    }

    template <auto... Fn>
    static consteval bool _resolved(_before_t<Fn...>) noexcept {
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
        _add_requirement(graph_t& graph, _after_t<Fn...>) noexcept {
        (_add_after_edge<Task, Fn>(graph), ...);
    }

    template <std::size_t Task, auto... Fn>
    static constexpr void
        _add_requirement(graph_t& graph, _before_t<Fn...>) noexcept {
        (_add_before_edge<Task, Fn>(graph), ...);
    }

    template <std::size_t, typename Requirement>
    static constexpr void _add_requirement(graph_t&, Requirement) noexcept {}

    template <std::size_t Task, typename Fn, auto... Req>
    static constexpr void
        _add_task_edges(graph_t& graph, system_spec<Fn, Req...>) noexcept {
        (_add_requirement<Task>(graph, Req), ...);
    }

public:
    static consteval auto make() noexcept {
        return []<std::size_t... Is>(std::index_sequence<Is...>) {
            graph_t graph{};
            (_add_task_edges<Is>(graph, Spec), ...);
            return graph;
        }(std::make_index_sequence<count>());
    }

    /// @brief Whether every before()/after() names a system of this stage.
    static consteval bool references_resolved() noexcept {
        return (true && ... && _spec_resolved(Spec));
    }
};

/**
 * @brief Facts about the dependency graph of a stage, derived once from
 * `graph_builder<Tasks>::make()`.
 */
ATOM_EXPORT template <typename Tasks>
struct system_graph {
    static constexpr std::size_t count =
        value_list_size_v<typename Tasks::spec_list>;

    /// @brief Predecessors of each system: `predecessors[i]` lists the
    /// systems that must finish before system i starts.
    static constexpr auto predecessors = graph_builder<Tasks>::make();

    /// @brief Number of predecessors of each system.
    static constexpr auto in_degrees = [] {
        std::array<std::uint16_t, count> result{};
        for (std::size_t task = 0; task < count; ++task) {
            result[task] =
                static_cast<std::uint16_t>(predecessors[task].size());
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
        edge_count <= 0xFFFF,
        "too many dependencies in one stage: edges are indexed with 16 bits");

private:
    static constexpr auto _successors = [] {
        std::array<std::uint16_t, count + 1> offsets{};
        for (const auto& preds : predecessors) {
            for (auto dependency : preds) {
                ++offsets[dependency + 1];
            }
        }
        for (std::size_t task = 0; task < count; ++task) {
            offsets[task + 1] += offsets[task];
        }
        std::array<std::uint16_t, edge_count> succs{};
        auto next = offsets;
        for (std::size_t task = 0; task < count; ++task) {
            for (auto dependency : predecessors[task]) {
                succs[next[dependency]++] = static_cast<std::uint16_t>(task);
            }
        }
        return std::pair{ offsets, succs };
    }();

    // Kahn's algorithm; stops early on a cycle.
    static constexpr auto _topology = [] {
        std::array<std::uint16_t, count> order{};
        auto pending     = in_degrees;
        std::size_t size = 0;
        for (std::size_t task = 0; task < count; ++task) {
            if (pending[task] == 0) {
                order[size++] = static_cast<std::uint16_t>(task);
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
    static constexpr auto ancestors = [] {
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

ATOM_EXPORT enum class accessibility : std::uint8_t {
    read,
    write
};
ATOM_EXPORT template <typename T>
struct request_accessibility;
template <typename T>
requires std::same_as<std::remove_cvref_t<T>, T>
struct request_accessibility<T> {
    using type                             = T;
    static constexpr accessibility ability = accessibility::read;
};
template <typename T>
struct request_accessibility<const T> : request_accessibility<T> {};
template <typename T>
struct request_accessibility<const T&> : request_accessibility<T> {};
template <typename T>
struct request_accessibility<T&> {
    using type                             = T;
    static constexpr accessibility ability = accessibility::write;
};

ATOM_EXPORT template <typename T>
struct requested_accessibility {
    using type = request_accessibility<T>;
};

ATOM_EXPORT template <typename T>
struct param_spec {
    using accessibilities = type_list<>;
};

template <std::size_t I, system_spec Spec, system_spec... Specs>
consteval bool _systems_have_match() noexcept {
    using list_t = value_list<Specs...>;
    return []<std::size_t... J>(std::index_sequence<J...>) {
        return (
            _task_spec_matches<
                Spec, value_list_element_v<I + J, list_t>.fn>() ||
            ...);
    }(std::make_index_sequence<sizeof...(Specs) - I>());
}

template <system_spec... Specs>
consteval bool _systems_are_unique() noexcept {
    using list_t = value_list<Specs...>;
    return ![]<std::size_t... I>(std::index_sequence<I...>) {
        return (
            _systems_have_match<
                I + 1, value_list_element_v<I, list_t>, Specs...>() ||
            ...);
    }(std::make_index_sequence<sizeof...(Specs)>());
}

// Uniqueness, references and loops are checked by `internal::task_plan`,
// i.e. once the stage is consumed, because a single fragment may legitimately
// depend on systems that another fragment adds.
template <stage Stage, system_spec... Specs>
class _add_systems_t : public description_tag {
public:
    using spec_list = value_list<Specs...>;

    template <typename Desc>
    consteval auto operator()(Desc) const noexcept {
        static_assert(
            Stage != stage::events || requires { Desc::enabled_events; },
            "events should be enabled before adding events systems");

        static_assert(
            Stage != stage::render || requires { Desc::enabled_render; },
            "render should be enabled before adding render systems");

        return cat_or_insert_t<Desc, _add_systems_t>();
    }
};

ATOM_EXPORT template <stage Stage, system_spec... Specs>
inline constexpr _add_systems_t<Stage, Specs...> add_systems;

template <typename TypeList, typename T>
struct _count_if_is_type;
template <template <typename...> typename Tmp, typename... Args, typename T>
struct _count_if_is_type<Tmp<Args...>, T> {
    static constexpr std::size_t value = (std::same_as<Args, T> + ...);
};
template <template <auto...> typename Tmp, auto... Args, typename T>
struct _count_if_is_type<Tmp<Args...>, T> {
    static constexpr std::size_t value =
        (std::same_as<std::remove_cvref_t<decltype(Args)>, T> + ...);
};

template <int Ticks>
struct _tick_rate_t {
    int value = Ticks;
};

ATOM_EXPORT template <int Ticks>
inline constexpr _tick_rate_t<Ticks> tick_rate;

ATOM_EXPORT inline constexpr auto dynamic_tick_rate = tick_rate<-1>;

template <std::size_t I>
struct _group_t {
    static constexpr std::size_t id = I;
};
ATOM_EXPORT template <std::size_t I>
inline constexpr _group_t<I> group;

template <typename Val>
using _is_tick_rate = is_specific_value_list<_tick_rate_t, Val>;

template <auto... Args>
struct _execute_t : description_tag {

    /* no or only one tick rate spec
     * execute individual or in group, defaultly in group<0>
     */

    using list_t  = value_list<Args...>;
    using tlist_t = type_list<decltype(Args)...>;

    static constexpr std::size_t _num_tick_rate =
        type_list_size_v<type_list_filter_t<_is_tick_rate, tlist_t>>;

    static_assert(_num_tick_rate <= 1, "could only specify tick rate once");

    static constexpr int _tick_rate = []() -> int {
        using namespace std;
        if constexpr (_num_tick_rate == 0) {
            return 0;
        } else {
            int val              = sizeof...(Args);
            constexpr auto index = []<std::size_t... Is>(
                                       index_sequence<Is...>) {
                constexpr auto num = sizeof...(Args);
                auto index         = num;
                auto curr          = 0;
                ((index == num &&
                          _is_tick_rate<remove_cvref_t<decltype(Args)>>::value
                      ? index = curr
                      : 0,
                  ++curr),
                 ...);
                return index;
            }(std::make_index_sequence<sizeof...(Args)>());
            val = value_list_element_v<index, value_list<Args...>>.value;
            return val;
        }
    }();

    static constexpr bool _has_dynamic_tick_rate = _tick_rate < 0;

    // 0 or 1 if well-formed
    static constexpr std::size_t _individual_count =
        _count_if_is_type<list_t, _individual_t>::value;

    static_assert(
        _individual_count <= 1, "'individual' could only be apply once");

    // 0 or 1 if well-formed
    static constexpr std::size_t _group_count =
        (_has_same_template<std::remove_cvref_t<decltype(Args)>, _group_t<0>> +
         ...);

    static_assert(_group_count <= 1, "a world could only belongs to one group");

    static_assert(
        (_individual_count + _group_count) <= 1,
        "'individual' and 'group' could not appear at same time");

    static constexpr bool _is_individual = _individual_count != 0;
    static constexpr bool _is_in_group   = _group_count != 0;

    static constexpr std::size_t _group_id = [] {
        if constexpr (_group_count == 0) {
            return std::size_t{ 0 };
        } else {
            constexpr auto pos = []<std::size_t... Is>(
                                     std::index_sequence<Is...>) {
                constexpr std::size_t num = sizeof...(Args);
                std::size_t index         = num;
                std::size_t curr          = 0;
                ((index == num &&
                          _has_same_template<
                              std::remove_cvref_t<decltype(Args)>, _group_t<0>>
                      ? index = curr
                      : 0,
                  ++curr) &&
                 ...);
                return index;
            }(std::make_index_sequence<sizeof...(Args)>());
            return std::remove_cvref_t<
                decltype(value_list_element_v<pos, value_list<Args...>>)>::id;
        }
    }();

    template <descriptor Desc>
    consteval auto operator()(Desc) const noexcept {
        return cat_or_insert_t<Desc, _execute_t>();
    }
};

ATOM_EXPORT template <auto... Args>
inline constexpr _execute_t<Args...> execute;

ATOM_EXPORT constexpr bool is_hifreq_stage(stage stage) noexcept {
    using enum ::neutron::stage;
    return stage >= events && stage <= render;
}

template <tstring Identifier>
struct _set_identifier_t : description_tag {
    static constexpr std::string_view identifier = Identifier.view();

    template <descriptor Desc>
    consteval auto operator()(Desc) const noexcept {
        constexpr bool set = requires() { Desc::identifier; };
        static_assert(!set, "the world has already have a identifier");
        return cat_or_insert_t<Desc, _set_identifier_t>{};
    }
};

ATOM_EXPORT template <tstring Identifier>
inline constexpr _set_identifier_t<Identifier> set_identifier;

} // namespace neutron
