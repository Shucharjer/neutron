// IWYU pragma: private, include <neutecs/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstddef>
    #include <tuple>
    #include <type_traits>
#endif
#include "neutecs/detail/ecs/compile-time/descriptor.hpp"
#include "neutecs/detail/ecs/concepts/resource.hpp"
#include "neutecs/detail/ecs/core/world_accessor.hpp"
#include "neutecs/detail/metafn/at.hpp"
#include "neutecs/detail/tuple/rmcvref_first.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

/**
 * @brief How a storage parameter (`res<>`, `global<>`) hands out `Ty`:
 * `T&` asks for write access, anything else (`T`, `const T`, `const T&`)
 * is read-only.
 */
ATOM_EXPORT template <typename Ty>
using storage_ref_t = std::conditional_t<
    std::is_lvalue_reference_v<Ty>, Ty, const std::remove_cvref_t<Ty>&>;

/**
 * @brief Resources of the world. `res<T&>` may write `T`; `res<T>` and
 * `res<const T>` only read it, see `storage_ref_t`.
 */
ATOM_EXPORT template <resource_like... Rsc>
struct res : public std::tuple<storage_ref_t<Rsc>...> {
    template <internal::world World>
    res(World& world)
        : std::tuple<storage_ref_t<Rsc>...>(
              rmcvref_first<std::remove_cvref_t<Rsc>>(
                  world_accessor::resources(world))...) {}
};

template <resource_like... Resources>
struct param_spec<res<Resources...>> :
    param_spec_base<
        false,
        data_access<
            access_domain::resource, request_accessibility<Resources>>...> {};

namespace internal {

template <typename>
struct _is_res : std::false_type {};
template <resource_like... Resources>
struct _is_res<res<Resources...>> : std::true_type {};

} // namespace internal

} // namespace neutecs

template <typename... Resources>
struct std::tuple_size<neutecs::res<Resources...>> :
    std::integral_constant<std::size_t, sizeof...(Resources)> {};

template <std::size_t Index, neutecs::resource_like... Resources>
struct std::tuple_element<Index, neutecs::res<Resources...>> {
    using type = neutecs::type_at<Index, neutecs::storage_ref_t<Resources>...>;
};
