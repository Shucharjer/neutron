// IWYU pragma: private, include <neutecs/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <atomic>
    #include <concepts>
    #include <cstddef>
    #include <cstdint>
    #include <numeric>
    #include <type_traits>
    #include <utility>
#endif
#include "neutecs/detail/containers/inplace_vector_impl.hpp"
#include "neutecs/detail/ecs/concepts/stage.hpp"
#include "neutecs/detail/metafn/definition.hpp"
#include "neutecs/detail/metafn/element.hpp"
#include "neutecs/detail/metafn/filter.hpp"
#include "neutecs/detail/metafn/size.hpp"
#include "neutecs/detail/metafn/specific.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT struct description_tag {};

ATOM_EXPORT template <typename... Args>
struct world_descriptor_t;

/*! @cond TURN_OFF_DOXYGEN */

namespace internal {

template <typename T>
constexpr bool _is_world_descriptor = false;
template <typename... Args>
constexpr bool _is_world_descriptor<world_descriptor_t<Args...>> = true;

} // namespace internal

/*! @endcond */

ATOM_EXPORT template <typename T>
concept description =
    std::derived_from<T, description_tag> && !internal::_is_world_descriptor<T>;

template <description... Args>
struct world_descriptor_t<Args...> : Args... {};

ATOM_EXPORT template <typename T>
concept descriptor = internal::_is_world_descriptor<std::remove_cvref_t<T>>;

ATOM_EXPORT inline constexpr world_descriptor_t<> world_desc;

ATOM_EXPORT template <descriptor Descriptor, description Description>
consteval auto operator|(Descriptor desc, Description description) noexcept {
    return description(desc);
}

template <typename Desc1, typename Desc2>
struct _description_compose : description_tag {
    template <descriptor Desc>
    consteval auto operator()(Desc desc) const noexcept {
        return Desc2{}(Desc1{}(desc));
    }
};

ATOM_EXPORT template <description Desc1, description Desc2>
consteval auto operator|(Desc1, Desc2) noexcept {
    return _description_compose<Desc1, Desc2>{};
}

inline namespace _metafn {

template <typename, typename>
constexpr bool _has_same_template = false;
template <template <auto...> typename Tmp, auto... Tys1, auto... Tys2>
constexpr bool _has_same_template<Tmp<Tys1...>, Tmp<Tys2...>> = true;
template <
    template <typename...> typename Tmp, typename... Tys1, typename... Tys2>
constexpr bool _has_same_template<Tmp<Tys1...>, Tmp<Tys2...>> = true;

template <typename List, typename T>
struct _cat_if_same_template {
    using type = List;
};
template <
    template <typename...> typename Tmp, typename... Tys, typename... Args>
struct _cat_if_same_template<Tmp<Tys...>, Tmp<Args...>> {
    using type = Tmp<Tys..., Args...>;
};
template <
    template <stage, typename...> typename Tmp, stage Stage, typename... Tys,
    typename... Args>
struct _cat_if_same_template<Tmp<Stage, Tys...>, Tmp<Stage, Args...>> {
    using type = Tmp<Stage, Tys..., Args...>;
};
template <
    template <stage, auto...> typename Tmp, stage Stage, auto... Vals,
    auto... Args>
struct _cat_if_same_template<Tmp<Stage, Vals...>, Tmp<Stage, Args...>> {
    using type = Tmp<Stage, Vals..., Args...>;
};

ATOM_EXPORT template <typename TypeList, typename T>
struct cat_or_insert;
template <template <typename...> typename Tmp, typename... Tys, typename T>
requires(false || ... || _has_same_template<Tys, T>)
struct cat_or_insert<Tmp<Tys...>, T> {
    using type = Tmp<typename _cat_if_same_template<Tys, T>::type...>;
};
template <template <typename...> typename Tmp, typename... Tys, typename T>
requires(!(false || ... || _has_same_template<Tys, T>))
struct cat_or_insert<Tmp<Tys...>, T> {
    using type = Tmp<Tys..., T>;
};
ATOM_EXPORT template <typename TypeList, typename T>
using cat_or_insert_t = cat_or_insert<TypeList, T>::type;

ATOM_EXPORT template <typename TypeList, typename T>
struct get_if_exist;
template <template <typename...> typename Tmp, typename... Tys, typename T>
struct get_if_exist<Tmp<Tys...>, T> {
    using type = Tmp<>;
};

} // namespace _metafn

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

ATOM_EXPORT enum class accessibility : std::uint8_t {
    read,
    write
};

ATOM_EXPORT enum class access_domain : std::uint8_t {
    component,
    resource,
    global,
    change_tick
};

ATOM_EXPORT template <access_domain Domain, typename Request>
struct data_access {
    using type                             = Request::type;
    static constexpr access_domain domain  = Domain;
    static constexpr accessibility ability = Request::ability;
};

namespace internal {

template <typename Request>
struct component_access {
    using type = data_access<access_domain::component, Request>;
};

} // namespace internal

ATOM_EXPORT template <typename T>
struct request_accessibility;
template <typename T>
requires std::same_as<std::remove_cvref_t<T>, T>
struct request_accessibility<T> {
    using type                             = T;
    static constexpr accessibility ability = accessibility::read;
};
template <typename T>
struct request_accessibility<const T> : request_accessibility<T> {};
template <typename T>
struct request_accessibility<const T&> : request_accessibility<T> {};
template <typename T>
struct request_accessibility<T&> {
    using type                             = T;
    static constexpr accessibility ability = accessibility::write;
};

ATOM_EXPORT template <typename T>
struct requested_accessibility {
    using type = request_accessibility<T>;
};

/// @brief Base for parameter access specializations; unknown parameters are
/// exclusive.
ATOM_EXPORT template <bool Exclusive = false, typename... Accesses>
struct param_spec_base {
    using accesses                     = type_list<Accesses...>;
    static constexpr bool exclusive    = Exclusive;
    static constexpr bool command_list = false;
};

ATOM_EXPORT template <typename T>
struct param_spec : param_spec_base<true> {
    using accessibilities = type_list<>;
};

template <typename TypeList, typename T>
struct _count_if_is_type;
template <template <typename...> typename Tmp, typename... Args, typename T>
struct _count_if_is_type<Tmp<Args...>, T> {
    static constexpr std::size_t value = (std::same_as<Args, T> + ...);
};
template <template <auto...> typename Tmp, auto... Args, typename T>
struct _count_if_is_type<Tmp<Args...>, T> {
    static constexpr std::size_t value =
        (std::same_as<std::remove_cvref_t<decltype(Args)>, T> + ...);
};

} // namespace neutecs
