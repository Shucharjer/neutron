// IWYU pragma: private, include <neutron/concepts.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <type_traits>
#endif
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

template <typename T, template <typename...> typename Template>
struct is_instance : std::false_type {};

template <template <typename...> typename Template, typename... Args>
struct is_instance<Template<Args...>, Template> : std::true_type {};

template <typename T, template <typename...> typename Template>
constexpr bool is_instance_v = is_instance<T, Template>::value;

ATOM_EXPORT template <typename T, template <typename...> typename... Templates>
concept instance_of = (is_instance<T, Templates>::value || ...);

ATOM_EXPORT template <typename T, template <auto...> typename Template>
struct is_nt_instance : std::false_type {};

template <auto... Args, template <auto...> typename Template>
struct is_nt_instance<Template<Args...>, Template> : std::true_type {};

ATOM_EXPORT template <typename T, template <auto...> typename Template>
constexpr bool is_nt_instance_v = is_nt_instance<T, Template>::value;

} // namespace neutron
