#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
    #include <atomic>
    #include <concepts>
    #include <cstddef>
    #include <cstdint>
    #include <numeric>
    #include <tuple>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/ecs/compile-time/queries.hpp"
#include "neutron/detail/ecs/compile-time/system_traits.hpp"
#include "neutron/detail/ecs/concepts/stage.hpp"
#include "neutron/detail/ecs/params/command_list.hpp"
#include "neutron/detail/ecs/params/commands.hpp"
#include "neutron/detail/ecs/params/global.hpp"
#include "neutron/detail/ecs/params/local.hpp"
#include "neutron/detail/ecs/params/query.hpp"
#include "neutron/detail/ecs/params/res.hpp"
#include "neutron/detail/ecs/params/stop_request.hpp"
#include "neutron/detail/metafn/cat.hpp"
#include "neutron/detail/metafn/convert.hpp"
#include "neutron/detail/metafn/definition.hpp"
#include "neutron/detail/metafn/element.hpp"
#include "neutron/detail/metafn/size.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

/**
 * @brief Declares that `T&` may be used by several systems at the same time,
 * e.g. because `T` synchronizes internally.
 *
 * Specialize it to `true` like `as_component`. Systems of a stage that may
 * run at the same time may then share `res<T&>` / `global<T&>` (and component
 * `T&`) without being ordered, leaving the synchronization to `T` itself
 * rather than to the order of whole systems.
 */
ATOM_EXPORT template <typename Ty>
constexpr bool as_concurrent_safe = false;

template <typename Ty>
constexpr bool as_concurrent_safe<std::atomic<Ty>> = true;

ATOM_EXPORT template <typename Ty>
concept concurrent_safe = as_concurrent_safe<std::remove_cvref_t<Ty>>;

namespace internal {

inline constexpr std::size_t no_conflict = static_cast<std::size_t>(-1);

template <typename Lhs, typename Rhs>
constexpr bool _accesses_conflict =
    Lhs::domain == Rhs::domain &&
    std::same_as<typename Lhs::type, typename Rhs::type> &&
    (Lhs::ability == accessibility::write ||
     Rhs::ability == accessibility::write) &&
    !concurrent_safe<typename Lhs::type>;

template <typename Access, typename Accesses>
constexpr bool _conflicts_with_any = false;

template <typename Access, typename... Accesses>
constexpr bool _conflicts_with_any<Access, type_list<Accesses...>> =
    (false || ... || _accesses_conflict<Access, Accesses>);

// MSVC looks up a constexpr local of the enclosing function used in a
// lambda at the point of instantiation, where a function of the user with
// the same name (e.g. `count`) hides it: lambdas below only use template
// parameters and their own locals.

template <bool GlobalsOnly, typename RhsAccesses, typename... LhsAccesses>
consteval std::size_t
    _first_conflicting_access_of(type_list<LhsAccesses...>) noexcept {
    constexpr std::array<bool, sizeof...(LhsAccesses)> found{ (
        (!GlobalsOnly || LhsAccesses::domain == access_domain::global) &&
        _conflicts_with_any<LhsAccesses, RhsAccesses>)... };
    for (std::size_t index = 0; index < found.size(); ++index) {
        if (found[index]) {
            return index;
        }
    }
    return no_conflict;
}

/// @brief The first access of `Lhs` that conflicts with one of `Rhs`, or
/// `no_conflict`; with `GlobalsOnly`, only globals are considered.
template <system_spec Lhs, system_spec Rhs, bool GlobalsOnly>
consteval std::size_t _first_conflicting_access() noexcept {
    return _first_conflicting_access_of<
        GlobalsOnly, typename system_traits<decltype(Rhs)>::accesses>(
        typename system_traits<decltype(Lhs)>::accesses{});
}

struct conflict {
    std::size_t lhs    = no_conflict;
    std::size_t rhs    = no_conflict;
    std::size_t access = no_conflict; // in lhs; no_conflict: exclusive
    ATOM_ATTRS(ATOM_NODISCARD) constexpr bool found() const noexcept {
        return lhs != no_conflict;
    }
};

/**
 * @brief The first pair of systems of a stage that may run at the same time
 * (neither depends on the other) and access the same data, at least one of
 * them writing it.
 */
template <stage Stage, system_spec... Specs>
consteval conflict find_stage_conflict() noexcept {
    using graph                 = system_graph<_add_systems_t<Stage, Specs...>>;
    constexpr std::size_t count = sizeof...(Specs);
    constexpr std::array<bool, count> exclusive{
        system_traits<decltype(Specs)>::exclusive...
    };
    // The first conflicting access of each pair `lhs * count + rhs`.
    constexpr auto accesses = []<std::size_t... P>(std::index_sequence<P...>) {
        return std::array<std::size_t, sizeof...(P)>{ _first_conflicting_access<
            value_list_element_v<P / sizeof...(Specs), value_list<Specs...>>,
            value_list_element_v<P % sizeof...(Specs), value_list<Specs...>>,
            false>()... };
    }(std::make_index_sequence<count * count>());
    for (std::size_t lhs = 0; lhs < count; ++lhs) {
        for (std::size_t rhs = lhs + 1; rhs < count; ++rhs) {
            if (graph::ordered(lhs, rhs)) {
                continue;
            }
            if (exclusive[lhs] || exclusive[rhs]) {
                return conflict{ .lhs    = lhs,
                                 .rhs    = rhs,
                                 .access = no_conflict };
            }
            if (const auto access = accesses[(lhs * count) + rhs];
                access != no_conflict) {
                return conflict{ lhs, rhs, access };
            }
        }
    }
    return conflict{};
}

template <typename>
inline constexpr bool _dependent_false = false;

/**
 * @brief Instantiated to report a conflict: the two systems and the data
 * appear in the template arguments of the diagnostic.
 */
template <auto System, auto Other, typename Data>
struct systems_that_may_run_at_the_same_time_access_the_same_data {
    static_assert(
        _dependent_false<Data>,
        "two systems of the same stage may run at the same time and access "
        "the same data, at least one of them writing it (`T&`): order them "
        "with before<>/after<>, read it (`T` / `const T&`), or declare its "
        "type with as_concurrent_safe");
    static constexpr bool value = false;
};

template <auto System, auto Other>
struct system_with_commands_is_not_ordered_with_another {
    static_assert(
        _dependent_false<decltype(System)>,
        "a system taking `commands` (or a parameter the conflict check does "
        "not know) may change anything in the world: order it with "
        "before<>/after<> against every other system of its stage, or use "
        "`command_list`");
    static constexpr bool value = false;
};

template <conflict Found, system_spec... Specs>
consteval bool report_stage_conflict() noexcept {
    if constexpr (!Found.found()) {
        return true;
    } else {
        constexpr auto lhs =
            value_list_element_v<Found.lhs, value_list<Specs...>>;
        constexpr auto rhs =
            value_list_element_v<Found.rhs, value_list<Specs...>>;
        if constexpr (Found.access == no_conflict) {
            return system_with_commands_is_not_ordered_with_another<
                lhs.fn, rhs.fn>::value;
        } else {
            using data = type_list_element_t<
                Found.access,
                typename system_traits<decltype(lhs)>::accesses>::type;
            return systems_that_may_run_at_the_same_time_access_the_same_data<
                lhs.fn, rhs.fn, data>::value;
        }
    }
}

// Systems of different worlds are never ordered, and the worlds share only
// their globals.

template <auto System, auto Other, typename Data>
struct systems_of_worlds_in_one_group_access_the_same_global {
    static_assert(
        _dependent_false<Data>,
        "worlds of one group run each stage at the same time: two of their "
        "systems in the same stage access the same global, at least one of "
        "them writing it. Access it as const, declare its type with "
        "as_concurrent_safe, or put the worlds in different groups");
    static constexpr bool value = false;
};

template <auto System, auto Other, typename Data>
struct systems_of_worlds_in_different_run_envs_access_the_same_global {
    static_assert(
        _dependent_false<Data>,
        "worlds of different run_envs are not synchronized: run together they "
        "run each stage at the same time, and a runtime runs any of their "
        "high-frequency stages at the same time. Two of their systems in such "
        "stages access the same global, at least one of them writing it. "
        "Access it as const, or declare its type with as_concurrent_safe");
    static constexpr bool value = false;
};

template <typename Lhs, typename Rhs>
struct cross_world_conflict;

template <stage LhsStage, system_spec... Ls, stage RhsStage, system_spec... Rs>
struct cross_world_conflict<
    _add_systems_t<LhsStage, Ls...>, _add_systems_t<RhsStage, Rs...>> {
    static consteval conflict find() noexcept {
        conflict result{};
        auto row = [&]<std::size_t I>(std::integral_constant<std::size_t, I>) {
            auto cell =
                [&]<std::size_t J>(std::integral_constant<std::size_t, J>) {
                    if (result.found()) {
                        return;
                    }
                    constexpr auto access = _first_conflicting_access<
                        value_list_element_v<I, value_list<Ls...>>,
                        value_list_element_v<J, value_list<Rs...>>, true>();
                    if (access != no_conflict) {
                        result = conflict{ I, J, access };
                    }
                };
            [&]<std::size_t... J>(std::index_sequence<J...>) {
                (cell(std::integral_constant<std::size_t, J>{}), ...);
            }(std::make_index_sequence<sizeof...(Rs)>());
        };
        [&]<std::size_t... I>(std::index_sequence<I...>) {
            (row(std::integral_constant<std::size_t, I>{}), ...);
        }(std::make_index_sequence<sizeof...(Ls)>());
        return result;
    }

    template <
        template <auto, auto, typename> typename Report,
        conflict Found = find()>
    static consteval bool report() noexcept {
        if constexpr (!Found.found()) {
            return true;
        } else {
            constexpr auto lhs =
                value_list_element_v<Found.lhs, value_list<Ls...>>;
            constexpr auto rhs =
                value_list_element_v<Found.rhs, value_list<Rs...>>;
            using data = type_list_element_t<
                Found.access,
                typename system_traits<decltype(lhs)>::accesses>::type;
            return Report<lhs.fn, rhs.fn, data>::value;
        }
    }
};

/// @brief Which stages of two worlds may run at the same time.
enum class overlap : std::uint8_t {
    same_stage,   ///< Each stage with the same stage of the other world.
    active_stages ///< Each high-frequency stage with each of the other world.
};

template <
    template <auto, auto, typename> typename Report, typename Lhs, typename Rhs,
    stage L, stage R>
consteval bool _check_stage_pair() noexcept {
    return cross_world_conflict<
        decltype(get_systems<L>(Lhs{})),
        decltype(get_systems<R>(Rhs{}))>::template report<Report>();
}

/// @brief The high-frequency stages are `events` to `render`.
inline constexpr std::size_t _first_hifreq_stage =
    static_cast<std::size_t>(stage::events);
inline constexpr std::size_t _hifreqnum_stages =
    static_cast<std::size_t>(stage::render) + 1 - _first_hifreq_stage;

template <
    overlap Overlap, template <auto, auto, typename> typename Report,
    typename Lhs, typename Rhs>
consteval bool _check_world_pair() noexcept {
    if constexpr (Overlap == overlap::same_stage) {
        return []<std::size_t... S>(std::index_sequence<S...>) {
            return (
                true && ... &&
                _check_stage_pair<
                    Report, Lhs, Rhs, static_cast<stage>(S),
                    static_cast<stage>(S)>());
        }(std::make_index_sequence<num_stages>());
    } else {
        return []<std::size_t... P>(std::index_sequence<P...>) {
            return (
                true && ... &&
                _check_stage_pair<
                    Report, Lhs, Rhs,
                    static_cast<stage>(
                        _first_hifreq_stage + (P / _hifreqnum_stages)),
                    static_cast<stage>(
                        _first_hifreq_stage + (P % _hifreqnum_stages))>());
        }(std::make_index_sequence<
                   _hifreqnum_stages * _hifreqnum_stages>());
    }
}

template <
    overlap Overlap, template <auto, auto, typename> typename Report, auto Envs,
    typename Descs, std::size_t Lhs, std::size_t Rhs>
consteval bool _check_world_pair_at() noexcept {
    if constexpr (Lhs >= Rhs || Envs[Lhs] == Envs[Rhs]) {
        return true;
    } else {
        return _check_world_pair<
            Overlap, Report, type_list_element_t<Lhs, Descs>,
            type_list_element_t<Rhs, Descs>>();
    }
}

/// @brief Checks each pair of worlds `i < j` with `Envs[i] != Envs[j]`.
template <
    overlap Overlap, template <auto, auto, typename> typename Report, auto Envs,
    typename... Descriptors>
consteval bool _check_worlds(type_list<Descriptors...>) noexcept {
    return []<std::size_t... P>(std::index_sequence<P...>) {
        return (
            true && ... &&
            _check_world_pair_at<
                Overlap, Report, Envs, type_list<Descriptors...>,
                P / sizeof...(Descriptors), P % sizeof...(Descriptors)>());
    }(std::make_index_sequence<
               sizeof...(Descriptors) * sizeof...(Descriptors)>());
}

/// @brief Checks every stage of every pair of worlds of a group.
template <typename... Descriptors>
consteval bool check_group_conflicts() noexcept {
    // Each world on its own: every pair is checked.
    constexpr auto envs = [] {
        std::array<std::size_t, sizeof...(Descriptors)> result{};
        std::iota(result.begin(), result.end(), std::size_t{ 0 });
        return result;
    }();
    return _check_worlds<
        overlap::same_stage,
        systems_of_worlds_in_one_group_access_the_same_global, envs>(
        type_list<Descriptors...>{});
}

template <typename Env, std::size_t... Ws>
auto _descriptors_of(std::index_sequence<Ws...>)
    -> type_list<typename std::tuple_element_t<Ws, Env>::descriptor_type...>;

/// @brief The run_env of each world of `Envs`, in order.
template <typename... Envs>
consteval auto _env_of_worlds() noexcept {
    std::array<std::size_t, (std::size_t{ 0 } + ... + std::tuple_size_v<Envs>)>
        result{};
    std::size_t world = 0;
    std::size_t env   = 0;
    ((std::fill_n(result.begin() + world, std::tuple_size_v<Envs>, env),
      world += std::tuple_size_v<Envs>, ++env),
     ...);
    return result;
}

/**
 * @brief Checks the pairs of worlds of different run_envs, which `Overlap`
 * stages may run at the same time.
 */
template <overlap Overlap, typename... Envs>
consteval bool check_env_conflicts() noexcept {
    using descs = type_list_cat_t<
        type_list<>,
        decltype(_descriptors_of<Envs>(
            std::make_index_sequence<std::tuple_size_v<Envs>>()))...>;
    return _check_worlds<
        Overlap, systems_of_worlds_in_different_run_envs_access_the_same_global,
        _env_of_worlds<Envs...>()>(descs{});
}

/// @brief Checks the run_envs of a runtime: each frame loop runs on its own,
/// any two high-frequency stages of different run_envs may overlap.
template <template <typename...> typename RunEnvs, typename... Envs>
consteval bool
    check_runtime_conflicts(std::type_identity<RunEnvs<Envs...>>) noexcept {
    return check_env_conflicts<overlap::active_stages, Envs...>();
}

} // namespace internal
} // namespace neutron
