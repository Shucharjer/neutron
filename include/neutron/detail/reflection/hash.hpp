// IWYU pragma: private, include <neutron/reflection.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <concepts>
    #include <cstddef>
    #include <functional>
    #include <ranges>
    #include <string_view>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/metafn/dedup.hpp"
#include "neutron/detail/metafn/definition.hpp"
#include "neutron/detail/metafn/element.hpp"
#include "neutron/detail/reflection/hash_t.hpp"
#include "neutron/detail/reflection/refl.hpp"
#include "neutron/detail/utility/immediately.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

namespace _hash {

template <std::size_t Count>
struct permutation {
    std::array<std::size_t, Count> order{};
    std::array<std::size_t, Count> inverse{};

    template <typename Hash, typename Compare>
    consteval permutation(
        const std::array<Hash, Count>& hashes, Compare compare) {
        for (std::size_t index = 0; index < Count; ++index) {
            order[index] = index;
        }
        std::array<std::size_t, Count> right{};
        const auto sort = [&](auto& self, std::size_t first,
                              std::size_t last) -> void {
            while (last - first > 2) {
                const auto pivot  = order[first];
                auto middle       = first;
                std::size_t count = 0;
                for (auto index = first + 1; index < last; ++index) {
                    const auto item = order[index];
                    if (compare(hashes[item], hashes[pivot])) {
                        order[middle++] = item;
                    } else {
                        right[count++] = item;
                    }
                }
                order[middle] = pivot;
                for (std::size_t index = 0; index < count; ++index) {
                    order[middle + 1 + index] = right[index];
                }
                if (middle - first < count) {
                    self(self, first, middle);
                    first = middle + 1;
                } else {
                    self(self, middle + 1, last);
                    last = middle;
                }
            }
            if (last - first == 2 &&
                !compare(hashes[order[first]], hashes[order[first + 1]])) {
                std::swap(order[first], order[first + 1]);
            }
        };
        sort(sort, 0, Count);
        for (std::size_t pos = 0; pos < Count; ++pos) {
            inverse[order[pos]] = pos;
        }
    }
};

template <typename TypeList, auto Hasher, typename Compare, typename Indices>
struct sorted;

template <
    template <typename...> typename List, typename... Types, auto Hasher,
    typename Compare, std::size_t... Indices>
struct sorted<
    List<Types...>, Hasher, Compare, std::index_sequence<Indices...>> {
    using hash_type = std::remove_cvref_t<decltype(Hasher(std::string_view{}))>;
    static constexpr std::array<hash_type, sizeof...(Types)> hashes{ Hasher(
        name_of<Types>())... };
    static constexpr permutation<sizeof...(Types)> mapping{ hashes, Compare{} };

    template <std::size_t Index>
    using sorted_type =
        type_list_element_t<mapping.order[Index], List<Types...>>;

    template <std::size_t Index>
    static constexpr hash_type sorted_hash = hashes[mapping.order[Index]];

public:
    using type     = List<sorted_type<Indices>...>;
    using values   = value_list<sorted_hash<Indices>...>;
    using sequence = std::index_sequence<mapping.inverse[Indices]...>;
    static constexpr std::array<hash_type, sizeof...(Types)> array{
        sorted_hash<Indices>...
    };
};

} // namespace _hash

/// @brief Sorts unique types by comparing the hashes of their names.
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    typename Compare = std::less<>>
requires std::same_as<dedup_type_list_t<TypeList>, TypeList>
struct hash_list;

template <
    template <typename...> typename List, typename... Types, auto Hasher,
    typename Compare>
struct hash_list<List<Types...>, Hasher, Compare> :
    _hash::sorted<
        List<Types...>, Hasher, Compare, std::index_sequence_for<Types...>> {};

/// @brief Alias template for `hash_list::type`.
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    typename Compare = std::less<>>
using hash_list_t = hash_list<TypeList, Hasher, Compare>::type;

/// @brief Hash values in sorted order.
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    typename Compare = std::less<>>
struct hash_value {
    using hash_list = hash_list_t<TypeList, Hasher, Compare>;
    using type      = neutron::hash_list<TypeList, Hasher, Compare>::values;
};

/// @brief Alias template for `hash_value::type`.
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    typename Compare = std::less<>>
using hash_value_t = hash_value<TypeList, Hasher, Compare>::type;

/// @brief Maps each input type to its position in the sorted list.
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    typename Compare = std::less<>>
struct hash_sequence {
    using hash_list = hash_list_t<TypeList, Hasher, Compare>;
    using type      = neutron::hash_list<TypeList, Hasher, Compare>::sequence;

    template <typename Ty>
    static constexpr std::size_t find() noexcept {
        using sorted = neutron::hash_list<TypeList, Hasher, Compare>;
        return []<template <typename...> typename List, typename... Types>(
                   List<Types...>*) {
            std::size_t input_index  = 0;
            std::size_t sorted_index = 0;
            const bool found =
                ((std::is_same_v<Ty, Types>
                      ? (sorted_index = sorted::mapping.inverse[input_index],
                         true)
                      : (++input_index, false)) ||
                 ...);
            return found ? sorted_index : 0;
        }(static_cast<TypeList*>(nullptr));
    }
};

/// @brief Alias template for `hash_sequence::type`.
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    typename Compare = std::less<>>
using hash_sequence_t = hash_sequence<TypeList, Hasher, Compare>::type;

/// @brief Creates a compile-time array of sorted hash values.
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    typename Compare = std::less<>>
ATOM_ATTRS(ATOM_NODISCARD)
consteval auto make_hash_array() noexcept {
    return hash_list<TypeList, Hasher, Compare>::array;
}

/**
 * @brief Computes a single combined hash value for the entire TypeList.
 *
 * Generates the sorted hash array and combines all values into a single
 * `long_hash_t` fingerprint at compile time.
 *
 * @tparam TypeList The input type list.
 * @tparam Hasher The hashing function.
 * @tparam Compare The sorting policy.
 * @return The combined hash value of the sorted type list.
 */
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    typename Compare = std::less<>>
ATOM_ATTRS(ATOM_NODISCARD)
consteval long_hash_t make_array_hash() noexcept {
    return internal::hash_combine(hash_list<TypeList, Hasher, Compare>::array);
}

/**
 * @brief Combines a range of hash values into a single hash.
 *
 * Runtime version of the hash combination utility.
 * @param range A range of values to combine.
 * @return The combined hash value.
 */
ATOM_EXPORT template <std::ranges::range Range>
ATOM_ATTRS(ATOM_NODISCARD)
constexpr long_hash_t hash_combine(Range&& range) noexcept {
    return internal::hash_combine(std::forward<Range>(range));
}

/**
 * @brief Combines a range of hash values into a single hash
 * (Immediate/Consteval version).
 *
 * Forces compile-time evaluation of the hash combination.
 * @param immediately Tag to trigger consteval context.
 * @param range A range of values to combine.
 * @return The combined hash value computed at compile time.
 */
ATOM_EXPORT template <std::ranges::range Range>
ATOM_ATTRS(ATOM_NODISCARD)
consteval long_hash_t hash_combine(immediately_t, const Range& range) noexcept {
    return internal::hash_combine(range);
}

} // namespace neutron
