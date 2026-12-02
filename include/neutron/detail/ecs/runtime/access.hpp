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

/// @brief Which storage an access refers to: components and resources
/// belong to a world, globals are shared by all of them.
enum class access_domain : std::uint8_t {
    component,
    resource,
    global
};

template <access_domain Domain, typename Ty, bool Write>
struct data_access {
    using type                            = Ty;
    static constexpr access_domain domain = Domain;
    static constexpr bool write           = Write;
};

/// @brief What a parameter type accesses. `exclusive` parameters may change
/// anything in the world and conflict with every other system unordered with
/// them: `commands`, and any parameter type not described here.
template <typename Param>
struct param_access {
    using type                      = type_list<>;
    static constexpr bool exclusive = true;
};

template <typename... Args>
struct param_access<local<Args...>> {
    using type                      = type_list<>;
    static constexpr bool exclusive = false;
};

template <typename Alloc>
struct param_access<basic_command_list<Alloc>> {
    using type                      = type_list<>;
    static constexpr bool exclusive = false;
};

template <>
struct param_access<stop_request> {
    using type                      = type_list<>;
    static constexpr bool exclusive = false;
};

template <typename Request>
struct _component_access {
    using type = data_access<
        access_domain::component, typename Request::type,
        Request::ability == accessibility::write>;
};

template <typename... Filters>
struct param_access<query<Filters...>> {
    using type = type_list_convert_t<
        _component_access,
        typename param_spec<query<Filters...>>::accessibilities>;
    static constexpr bool exclusive = false;
};

// Only `T&` writes, see `storage_ref_t`.
template <access_domain Domain, typename Ty>
using _storage_access = data_access<
    Domain, std::remove_cvref_t<Ty>,
    !std::is_const_v<std::remove_reference_t<storage_ref_t<Ty>>>>;

template <typename... Resources>
struct param_access<res<Resources...>> {
    using type =
        type_list<_storage_access<access_domain::resource, Resources>...>;
    static constexpr bool exclusive = false;
};

template <typename... Methods>
struct param_access<global<Methods...>> {
    using type = type_list<_storage_access<access_domain::global, Methods>...>;
    static constexpr bool exclusive = false;
};

template <typename Alloc>
struct param_access<basic_commands<Alloc>> {
    using type                      = type_list<>;
    static constexpr bool exclusive = true;
};

// A command list records into a buffer of its own system; the commands are
// applied once the stage is over.

template <typename Param>
constexpr bool _is_command_list = false;

template <typename Alloc>
constexpr bool _is_command_list<basic_command_list<Alloc>> = true;

/// @brief The accesses of a system, flattened over its parameters.
template <system_spec Spec>
struct system_access {
    template <typename... Args>
    static auto _cat(type_list<Args...>) -> type_list_cat_t<
        type_list<>, typename param_access<std::remove_cvref_t<Args>>::type...>;

    template <typename... Args>
    static consteval bool _exclusive(type_list<Args...>) noexcept {
        return (
            false || ... || param_access<std::remove_cvref_t<Args>>::exclusive);
    }

    template <typename... Args>
    static consteval bool _command_list(type_list<Args...>) noexcept {
        return (false || ... || _is_command_list<std::remove_cvref_t<Args>>);
    }

    using fn_args                      = typename decltype(Spec)::fn_args;
    using accesses                     = decltype(_cat(fn_args{}));
    static constexpr std::size_t count = type_list_size_v<accesses>;
    static constexpr bool exclusive    = _exclusive(fn_args{});
    static constexpr bool command_list = _command_list(fn_args{});
};

inline constexpr std::size_t no_conflict = static_cast<std::size_t>(-1);

template <typename Lhs, typename Rhs>
constexpr bool _accesses_conflict =
    Lhs::domain == Rhs::domain &&
    std::same_as<typename Lhs::type, typename Rhs::type> &&
    (Lhs::write || Rhs::write) && !concurrent_safe<typename Lhs::type>;

/// @brief The first access of `Lhs` that conflicts with one of `Rhs`, or
/// `no_conflict`; with `GlobalsOnly`, only globals are considered.
template <system_spec Lhs, system_spec Rhs, bool GlobalsOnly>
consteval std::size_t _first_conflicting_access() noexcept {
    using lhs_t = typename system_access<Lhs>::accesses;
    using rhs_t = typename system_access<Rhs>::accesses;
    return []<std::size_t... A>(std::index_sequence<A...>) {
        std::size_t result = no_conflict;
        auto check =
            [&]<std::size_t I>(std::integral_constant<std::size_t, I>) {
                using access = type_list_element_t<I, lhs_t>;
                if constexpr (
                    !GlobalsOnly || access::domain == access_domain::global) {
                    constexpr bool found =
                        []<std::size_t... B>(std::index_sequence<B...>) {
                            return (
                                false || ... ||
                                _accesses_conflict<
                                    access, type_list_element_t<B, rhs_t>>);
                        }(std::make_index_sequence<type_list_size_v<rhs_t>>());
                    if (found && result == no_conflict) {
                        result = I;
                    }
                }
            };
        (check(std::integral_constant<std::size_t, A>{}), ...);
        return result;
    }(std::make_index_sequence<type_list_size_v<lhs_t>>());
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
    using graph          = system_graph<_add_systems_t<Stage, Specs...>>;
    constexpr auto count = sizeof...(Specs);
    constexpr std::array<bool, count> exclusive{
        system_access<Specs>::exclusive...
    };
    conflict result{};
    [&]<std::size_t... I>(std::index_sequence<I...>) {
        auto row =
            [&]<std::size_t Lhs>(std::integral_constant<std::size_t, Lhs>) {
                [&]<std::size_t... J>(std::index_sequence<J...>) {
                    auto cell = [&]<std::size_t Rhs>(
                                    std::integral_constant<std::size_t, Rhs>) {
                        if (result.found() || Rhs <= Lhs ||
                            graph::ordered(Lhs, Rhs)) {
                            return;
                        }
                        if (exclusive[Lhs] || exclusive[Rhs]) {
                            result = conflict{ Lhs, Rhs, no_conflict };
                            return;
                        }
                        constexpr auto access = _first_conflicting_access<
                            value_list_element_v<Lhs, value_list<Specs...>>,
                            value_list_element_v<Rhs, value_list<Specs...>>,
                            false>();
                        if (access != no_conflict) {
                            result = conflict{ Lhs, Rhs, access };
                        }
                    };
                    (cell(std::integral_constant<std::size_t, J>{}), ...);
                }(std::make_index_sequence<count>());
            };
        (row(std::integral_constant<std::size_t, I>{}), ...);
    }(std::make_index_sequence<count>());
    return result;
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
            using data = typename type_list_element_t<
                Found.access, typename system_access<lhs>::accesses>::type;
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
struct _cross_world_conflict;

template <stage LhsStage, system_spec... Ls, stage RhsStage, system_spec... Rs>
struct _cross_world_conflict<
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
            using data = typename type_list_element_t<
                Found.access, typename system_access<lhs>::accesses>::type;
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
    return _cross_world_conflict<
        decltype(get_systems<L>(Lhs{})),
        decltype(get_systems<R>(Rhs{}))>::template report<Report>();
}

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
        }(std::make_index_sequence<_stage_count>());
    } else {
        // The high-frequency stages are `events` to `render`.
        constexpr auto first = static_cast<std::size_t>(stage::events);
        constexpr auto count =
            static_cast<std::size_t>(stage::render) + 1 - first;
        return []<std::size_t... P>(std::index_sequence<P...>) {
            return (
                true && ... &&
                _check_stage_pair<
                    Report, Lhs, Rhs, static_cast<stage>(first + P / count),
                    static_cast<stage>(first + P % count)>());
        }(std::make_index_sequence<count * count>());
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
    using descs                  = type_list<Descriptors...>;
    constexpr std::size_t worlds = sizeof...(Descriptors);
    return []<std::size_t... P>(std::index_sequence<P...>) {
        return (
            true && ... &&
            _check_world_pair_at<
                Overlap, Report, Envs, descs, P / worlds, P % worlds>());
    }(std::make_index_sequence<worlds * worlds>());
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
    constexpr auto envs = [] {
        std::array<std::size_t, type_list_size_v<descs>> result{};
        std::size_t world = 0;
        std::size_t env   = 0;
        ((std::fill_n(result.begin() + world, std::tuple_size_v<Envs>, env),
          world += std::tuple_size_v<Envs>, ++env),
         ...);
        return result;
    }();
    return _check_worlds<
        Overlap, systems_of_worlds_in_different_run_envs_access_the_same_global,
        envs>(descs{});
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
