// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <concepts>
    #include <cstddef>
    #include <type_traits>
#endif
#include "neutron/detail/concepts/instance_of.hpp"
#include "neutron/detail/ecs/compile-time/descriptions/add_systems/requires.hpp"
#include "neutron/detail/ecs/compile-time/descriptions/add_systems/system_spec.hpp"
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/ecs/params/command_list.hpp"
#include "neutron/detail/ecs/params/commands.hpp"
#include "neutron/detail/ecs/params/global.hpp"
#include "neutron/detail/ecs/params/local.hpp"
#include "neutron/detail/ecs/params/query.hpp"
#include "neutron/detail/ecs/params/res.hpp"
#include "neutron/detail/ecs/params/stop_request.hpp"
#include "neutron/detail/metafn/cat.hpp"
#include "neutron/detail/metafn/size.hpp"

namespace neutron {

/// @brief Optional constant policy members: tick_rate, individual, parallelism.
ATOM_EXPORT template <system_requirement Requirement>
struct system_requirement_traits {};

template <>
struct system_requirement_traits<individual_t> {
    static constexpr bool individual = true;
};

template <int Ticks>
struct system_requirement_traits<tick_rate_t<Ticks>> {
    static constexpr int tick_rate = Ticks;
};

template <std::size_t Num>
struct system_requirement_traits<invoke_parallel_t<Num>> {
    static constexpr std::size_t parallelism = Num;
};

namespace internal {

template <typename>
struct valid_param_accesses : std::false_type {};

template <typename Access>
concept valid_data_access = requires {
    typename Access::type;
    requires std::same_as<
        typename Access::type, std::remove_cvref_t<typename Access::type>>;
    typename std::integral_constant<access_domain, Access::domain>;
    typename std::integral_constant<accessibility, Access::ability>;
};

template <typename... Accesses>
struct valid_param_accesses<type_list<Accesses...>> :
    std::bool_constant<(valid_data_access<Accesses> && ...)> {};

template <typename Param>
concept described_param = requires {
    typename param_spec<std::remove_cvref_t<Param>>::accesses;
    requires valid_param_accesses<
        typename param_spec<std::remove_cvref_t<Param>>::accesses>::value;
    typename std::bool_constant<
        param_spec<std::remove_cvref_t<Param>>::exclusive>;
    typename std::bool_constant<
        param_spec<std::remove_cvref_t<Param>>::command_list>;
};

template <typename>
struct system_parameters;

template <described_param... Args>
struct system_parameters<type_list<Args...>> {
    using accesses = type_list_cat_t<
        type_list<>,
        typename param_spec<std::remove_cvref_t<Args>>::accesses...>;
    static constexpr std::size_t count = type_list_size_v<accesses>;
    static constexpr bool exclusive =
        (false || ... || param_spec<std::remove_cvref_t<Args>>::exclusive);
    static constexpr bool use_command_list =
        (false || ... || param_spec<std::remove_cvref_t<Args>>::command_list);
    static constexpr bool use_commands =
        (instance_of<std::remove_cvref_t<Args>, basic_commands> || ...);
};

template <typename Requirement>
struct requirement_policy {
    using traits = system_requirement_traits<Requirement>;
    static constexpr bool has_tick_rate   = requires { traits::tick_rate; };
    static constexpr bool has_individual  = requires { traits::individual; };
    static constexpr bool has_parallelism = requires { traits::parallelism; };

    static constexpr int tick_rate = [] {
        if constexpr (has_tick_rate) {
            static_assert(std::same_as<
                          std::remove_cv_t<decltype(traits::tick_rate)>, int>);
            return traits::tick_rate;
        } else {
            return 0;
        }
    }();
    static constexpr bool individual = [] {
        if constexpr (has_individual) {
            static_assert(
                std::same_as<
                    std::remove_cv_t<decltype(traits::individual)>, bool>);
            return traits::individual;
        } else {
            return false;
        }
    }();
    static constexpr std::size_t parallelism = [] {
        if constexpr (has_parallelism) {
            static_assert(std::same_as<
                          std::remove_cv_t<decltype(traits::parallelism)>,
                          std::size_t>);
            return traits::parallelism;
        } else {
            return std::size_t{ 0 };
        }
    }();
};

template <typename>
struct system_traits_impl {};

template <typename Fn, auto... Requirements>
requires requires {
    typename system_spec<Fn, Requirements...>::arg_list;
    typename system_parameters<
        typename system_spec<Fn, Requirements...>::arg_list>::accesses;
}
struct system_traits_impl<system_spec<Fn, Requirements...>> :
    system_parameters<typename system_spec<Fn, Requirements...>::arg_list> {
    using arg_list = typename system_spec<Fn, Requirements...>::arg_list;
    using require_list =
        type_list<std::remove_cvref_t<decltype(Requirements)>...>;

private:
    template <auto Requirement>
    using policy =
        requirement_policy<std::remove_cvref_t<decltype(Requirement)>>;
    static constexpr std::size_t tick_count =
        (std::size_t{ 0 } + ... + policy<Requirements>::has_tick_rate);
    static constexpr std::size_t individual_count =
        (std::size_t{ 0 } + ... + policy<Requirements>::has_individual);
    static constexpr std::size_t parallel_count =
        (std::size_t{ 0 } + ... + policy<Requirements>::has_parallelism);
    static_assert(tick_count <= 1, "a system may specify tick_rate only once");
    static_assert(
        individual_count <= 1, "a system may specify individual only once");
    static_assert(
        parallel_count <= 1, "a system may specify invoke_parallel only once");

public:
    static constexpr int tick_rate =
        (0 + ... + policy<Requirements>::tick_rate);
    static constexpr bool individual =
        (false || ... || policy<Requirements>::individual);
    /// @brief Reserved policy metadata; parallel invocation is not implemented.
    static constexpr std::size_t parallelism =
        parallel_count == 0
            ? std::size_t{ 1 }
            : (std::size_t{ 0 } + ... + policy<Requirements>::parallelism);
};

} // namespace internal

/// @brief System arguments, parameter accesses and execution policy.
ATOM_EXPORT template <typename Spec>
requires requires {
    typename internal::system_traits_impl<std::remove_cvref_t<Spec>>::arg_list;
}
struct system_traits :
    internal::system_traits_impl<std::remove_cvref_t<Spec>> {};

} // namespace neutron
