#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <concepts>
    #include <cstddef>
    #include <new>
    #include <tuple>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/lockfree/hardware_destructive_interference_size.hpp"
#include "neutron/detail/metafn/at.hpp"
#include "neutron/detail/tuple/first.hpp"
#include "neutron/detail/tuple/last.hpp"
#include "neutron/detail/utility/macros.hpp"

#ifdef __clang__
#elif defined(__GNUC__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Winterference-size"
#endif

namespace neutron {

/**
 * @class shared_tuple
 * @brief Tuple, but with pseudo-sharing considered.
 *
 * @tparam
 */
ATOM_EXPORT template <typename...>
class shared_tuple;

template <>
class shared_tuple<> {};

template <typename T, typename... Rest>
requires(sizeof...(Rest) != 0)
class shared_tuple<T, Rest...> {
    struct alignas(hdi_size) _aligned_t {
        T value;

        constexpr _aligned_t() noexcept(
            std::is_nothrow_default_constructible_v<T>) = default;

        template <typename Arg>
        requires std::constructible_from<T, Arg>
        constexpr _aligned_t(Arg&& arg) noexcept(
            std::is_nothrow_constructible_v<T, Arg>)
            : value(std::forward<Arg>(arg)) {}
    };

    _aligned_t current_;

    shared_tuple<Rest...> others_;

public:
    constexpr shared_tuple() noexcept(
        std::is_nothrow_default_constructible_v<_aligned_t> &&
        std::is_nothrow_default_constructible_v<shared_tuple<Rest...>>) =
        default;

    template <typename Arg, typename... Others>
    constexpr shared_tuple(Arg&& arg, Others&&... others) noexcept(
        std::is_nothrow_constructible_v<_aligned_t, Arg> &&
        std::is_nothrow_constructible_v<shared_tuple<Rest...>, Others...>)
        : current_(std::forward<Arg>(arg)),
          others_(std::forward<Others>(others)...) {}

    template <std::size_t Index>
    requires(Index <= sizeof...(Rest))
    constexpr auto& get() & noexcept {
        if constexpr (Index == 0) {
            return current_.value;
        } else {
            return others_.template get<Index - 1>();
        }
    }

    template <std::size_t Index>
    requires(Index <= sizeof...(Rest))
    constexpr const auto& get() const& noexcept {
        if constexpr (Index == 0) {
            return current_.value;
        } else {
            return others_.template get<Index - 1>();
        }
    }

    template <std::size_t Index>
    requires(Index <= sizeof...(Rest))
    constexpr auto&& get() && noexcept {
        if constexpr (Index == 0) {
            return std::move(current_.value);
        } else {
            return std::move(others_).template get<Index - 1>();
        }
    }

    template <std::size_t Index>
    requires(Index <= sizeof...(Rest))
    constexpr const auto&& get() const&& noexcept {
        if constexpr (Index == 0) {
            return std::move(current_.value);
        } else {
            return std::move(others_).template get<Index - 1>();
        }
    }
};

// an empty shared_tuple would cost 1 byte which uses an external line.
// so we need specifiy it.

template <typename T>
class alignas(hdi_size) shared_tuple<T> {
    T value_;

public:
    constexpr shared_tuple() noexcept(
        std::is_nothrow_default_constructible_v<T>) = default;

    template <typename Arg>
    requires std::constructible_from<T, Arg>
    constexpr shared_tuple(Arg&& arg) noexcept(
        std::is_nothrow_constructible_v<T, Arg>)
        : value_(std::forward<Arg>(arg)) {}

    template <std::size_t Index>
    requires(Index == 0)
    constexpr T& get() & noexcept {
        return value_;
    }

    template <std::size_t Index>
    requires(Index == 0)
    constexpr const T& get() const& noexcept {
        return value_;
    }

    template <std::size_t Index>
    requires(Index == 0)
    constexpr T&& get() && noexcept {
        return std::move(value_);
    }

    template <std::size_t Index>
    requires(Index == 0)
    constexpr const T&& get() const&& noexcept {
        return std::move(value_);
    }
};

ATOM_EXPORT template <typename Ty, typename... Tys>
requires(
    tuple_first_v<Ty, shared_tuple<Tys...>> != static_cast<std::size_t>(-1))
constexpr Ty& get_first(shared_tuple<Tys...>&& tup) noexcept {
    return std::move(tup)
        .template get<tuple_first_v<Ty, shared_tuple<Tys...>>>();
}

ATOM_EXPORT template <typename Ty, typename... Tys>
requires(
    tuple_first_v<Ty, shared_tuple<Tys...>> != static_cast<std::size_t>(-1))
constexpr Ty& get_first(shared_tuple<Tys...>& tup) noexcept {
    return tup.template get<tuple_first_v<Ty, shared_tuple<Tys...>>>();
}

ATOM_EXPORT template <typename Ty, typename... Tys>
requires(
    tuple_first_v<Ty, shared_tuple<Tys...>> != static_cast<std::size_t>(-1))
constexpr const Ty& get_first(const shared_tuple<Tys...>& tup) noexcept {
    return tup.template get<tuple_first_v<Ty, shared_tuple<Tys...>>>();
}

ATOM_EXPORT template <typename Ty, typename... Tys>
requires(tuple_last_v<Ty, shared_tuple<Tys...>> != static_cast<std::size_t>(-1))
constexpr Ty& get_last(shared_tuple<Tys...>&& tup) noexcept {
    return std::move(tup)
        .template get<tuple_last_v<Ty, shared_tuple<Tys...>>>();
}

ATOM_EXPORT template <typename Ty, typename... Tys>
requires(tuple_last_v<Ty, shared_tuple<Tys...>> != static_cast<std::size_t>(-1))
constexpr Ty& get_last(shared_tuple<Tys...>& tup) noexcept {
    return tup.template get<tuple_last_v<Ty, shared_tuple<Tys...>>>();
}

ATOM_EXPORT template <typename Ty, typename... Tys>
requires(tuple_last_v<Ty, shared_tuple<Tys...>> != static_cast<std::size_t>(-1))
constexpr const Ty& get_last(const shared_tuple<Tys...>& tup) noexcept {
    return tup.template get<tuple_last_v<Ty, shared_tuple<Tys...>>>();
}

} // namespace neutron

namespace std {

template <typename... Tys>
struct tuple_size<neutron::shared_tuple<Tys...>> {
    constexpr static std::size_t value = sizeof...(Tys);
};

template <std::size_t Index, typename... Tys>
struct tuple_element<Index, neutron::shared_tuple<Tys...>> {
    using type = neutron::type_at<Index, Tys...>;
};

} // namespace std

#ifdef __clang__
#elif defined(__GNUC__)
    #pragma GCC diagnostic pop
#endif
