#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <concepts>
#endif
#include "neutron/detail/ecs/compile-time/descriptions/add_systems/requirement.hpp"
#include "neutron/detail/ecs/compile-time/individual.hpp"
#include "neutron/detail/ecs/compile-time/tick_rate.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

template <auto... Fn>
struct before_t {};
ATOM_EXPORT template <auto... Fn>
inline constexpr before_t<Fn...> before;
template <auto... Fn>
inline constexpr bool as_system_requirement<before_t<Fn...>> = true;

template <auto... Fn>
struct after_t {};
ATOM_EXPORT template <auto... Fn>
inline constexpr after_t<Fn...> after;
template <auto... Fn>
inline constexpr bool as_system_requirement<after_t<Fn...>> = true;

template <std::size_t Num>
struct invoke_parallel_t {
    static constexpr std::size_t value = Num;
};
ATOM_EXPORT template <std::size_t Num = 0>
inline constexpr invoke_parallel_t<Num> invoke_parallel;
template <std::size_t Num>
inline constexpr bool as_system_requirement<invoke_parallel_t<Num>> = true;

template <int Ticks>
inline constexpr bool as_system_requirement<tick_rate_t<Ticks>> = true;

template <>
inline constexpr bool as_system_requirement<individual_t> = true;

template <auto... Fn>
struct when_stopped_t {};
/// @brief Runs once if any named system requested a stop.
ATOM_EXPORT template <auto... Fn>
requires(sizeof...(Fn) != 0)
inline constexpr when_stopped_t<Fn...> when_stopped;
template <auto... Fn>
inline constexpr bool as_system_requirement<when_stopped_t<Fn...>> = true;

template <auto... Fn>
struct when_error_t {};
/// @brief Runs once on any named failure and consumes it on success.
ATOM_EXPORT template <auto... Fn>
requires(sizeof...(Fn) != 0)
inline constexpr when_error_t<Fn...> when_error;
template <auto... Fn>
inline constexpr bool as_system_requirement<when_error_t<Fn...>> = true;

} // namespace neutron
