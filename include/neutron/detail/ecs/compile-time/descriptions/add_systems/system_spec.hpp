#pragma once
#include "neutron/detail/ecs/compile-time/descriptions/add_systems/requirement.hpp"
#include "neutron/detail/metafn/definition.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <typename Fn, auto... Requires>
struct system_spec;

template <typename Ret, typename... Args, auto... Requires>
requires(system_requirement<std::remove_cvref_t<decltype(Requires)>> && ...)
struct system_spec<Ret (*)(Args...), Requires...> {

    using fn_t     = Ret (*)(Args...);
    using arg_list = type_list<Args...>;
    fn_t fn;
    consteval system_spec(fn_t fn, decltype(Requires)...) noexcept : fn(fn) {}
};

template <typename Ret, typename... Args, auto... Requires>
requires(system_requirement<std::remove_cvref_t<decltype(Requires)>> && ...)
struct system_spec<Ret (*)(Args...) noexcept, Requires...> {
    using fn_t     = Ret (*)(Args...) noexcept;
    using arg_list = type_list<Args...>;
    fn_t fn;
    consteval system_spec(fn_t fn, decltype(Requires)...) noexcept : fn(fn) {}
};

template <typename Fn, typename... Requires>
system_spec(Fn, Requires...) -> system_spec<Fn, Requires{}...>;

template <typename Fn>
system_spec(Fn) -> system_spec<Fn>;

} // namespace neutron
