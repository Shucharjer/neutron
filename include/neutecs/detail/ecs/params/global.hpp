// IWYU pragma: private, include <neutecs/ecs.hpp>
#pragma once
#include "neutecs/detail/ecs/compile-time/descriptor.hpp"
#ifndef ATOM_BUILDING_MODULE
    #include <memory>
    #include <mutex>
    #include <shared_mutex>
    #include <stdexcept>
    #include <tuple>
    #include <type_traits>
    #include <utility>
#endif
#include "neutecs/detail/ecs/fwd.hpp"
#include "neutecs/detail/ecs/params/res.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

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

} // namespace neutecs

template <typename... Args>
struct std::tuple_size<::neutecs::global<Args...>> :
    integral_constant<std::size_t, sizeof...(Args)> {};

template <std::size_t Index, typename... Args>
struct std::tuple_element<Index, neutecs::global<Args...>> {
    using type = neutecs::type_at<Index, neutecs::storage_ref_t<Args>...>;
};
