// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#ifndef ATOM_BUILDING_MODULE
    #include <memory>
    #include <mutex>
    #include <shared_mutex>
    #include <stdexcept>
    #include <tuple>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/ecs/fwd.hpp"
#include "neutron/detail/ecs/params/res.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

template <typename T>
struct _glob_storage {
    static T& instance() {
        static T inst;
        return inst;
    }
};

/**
 * @brief Data shared by every world, one instance per type. `global<T&>`
 * may write `T`; `global<T>` and `global<const T>` only read it, see
 * `storage_ref_t`.
 */
ATOM_EXPORT template <typename... Methods>
class global : public std::tuple<storage_ref_t<Methods>...> {
public:
    global()
        : std::tuple<storage_ref_t<Methods>...>(
              _glob_storage<std::remove_cvref_t<Methods>>::instance()...) {}
};

namespace internal {

template <typename>
struct _is_global : std::false_type {};

template <typename... Args>
struct _is_global<global<Args...>> : std::true_type {};

} // namespace internal

template <typename... Methods>
struct param_spec<global<Methods...>> :
    param_spec_base<
        false,
        data_access<access_domain::global, request_accessibility<Methods>>...> {
};

} // namespace neutron

template <typename... Args>
struct std::tuple_size<::neutron::global<Args...>> :
    integral_constant<std::size_t, sizeof...(Args)> {};

template <std::size_t Index, typename... Args>
struct std::tuple_element<Index, neutron::global<Args...>> {
    using type =
        neutron::type_at<Index, tuple<neutron::storage_ref_t<Args>...>>;
};
