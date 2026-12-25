#pragma once
#include "neutron/detail/metafn/size.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <typename T>
constexpr bool is_type_list_like = false;
template <template <typename...> typename Tmp, typename... Args>
constexpr bool is_type_list_like<Tmp<Args...>> = true;

ATOM_EXPORT template <typename T>
concept type_list_like = is_type_list_like<T>;

ATOM_EXPORT template <typename T>
constexpr bool is_value_list_like = false;
template <template <auto...> typename Tmp, auto... Args>
constexpr bool is_value_list_like<Tmp<Args...>> = true;

ATOM_EXPORT template <typename T>
concept value_list_like = is_value_list_like<T>;

} // namespace neutron
