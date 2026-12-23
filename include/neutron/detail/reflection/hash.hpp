// IWYU pragma: private, include <neutron/reflection.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <concepts>
    #include <cstddef>
    #include <ranges>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/metafn/convert.hpp"
#include "neutron/detail/metafn/element.hpp"
#include "neutron/detail/metafn/make.hpp"
#include "neutron/detail/metafn/sort.hpp"
#include "neutron/detail/metafn/unique.hpp"
#include "neutron/detail/reflection/hash_t.hpp"
#include "neutron/detail/reflection/refl.hpp"
#include "neutron/detail/utility/immediately.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

/**
 * @brief A helper struct taht pairs a type with a hash value.
 *
 * This struct is typically used as an intermediate representation during type
 * list sorting or hashing operations.
 *
 * @tparam Ty The original data type.
 * @tparam Hash The compile-time hash value assiciated with the type.
 */
ATOM_EXPORT template <typename Ty, auto Hash>
struct hash_pair {
    using type                  = Ty;
    static constexpr auto value = Hash;
};

ATOM_EXPORT template <typename LHashPair, typename RHashPair>
struct hash_less {
    constexpr static bool value = LHashPair::value < RHashPair::value;
};

ATOM_EXPORT template <typename LHashPair, typename RHashPair>
struct hash_greater {
    constexpr static bool value = LHashPair::value > RHashPair::value;
};

namespace _hash {

template <std::size_t Count>
struct permutation {
    std::array<std::size_t, Count> order{};
    std::array<std::size_t, Count> inverse{};
    bool collision = false;

    consteval explicit permutation(std::array<hash_t, Count> hashes) {
        for (std::size_t index = 0; index < Count; ++index) {
            auto pos = index;
            while (pos && hashes[index] < hashes[order[pos - 1]]) {
                order[pos] = order[pos - 1];
                --pos;
            }
            if (pos && hashes[index] == hashes[order[pos - 1]]) {
                collision = true;
                return;
            }
            order[pos] = index;
        }
        for (std::size_t pos = 0; pos < Count; ++pos) {
            inverse[order[pos]] = pos;
        }
    }
};

template <template <typename, typename> typename Compare, typename List>
struct sort {
    using type = type_list_sort_t<Compare, List>;
};

template <hash_t... Hashes>
inline constexpr permutation<sizeof...(Hashes)> indices{ { Hashes... } };

template <template <typename...> typename List, typename... Pairs>
requires(sizeof...(Pairs) > 2) &&
        (std::same_as<decltype(Pairs::value), const hash_t> && ...) &&
        (!indices<Pairs::value...>.collision)
struct sort<hash_less, List<Pairs...>> {
    static constexpr auto& mapping = indices<Pairs::value...>;

    template <std::size_t... Is>
    static auto reorder(std::index_sequence<Is...>)
#if ATOM_HAS_CXX26 && defined(__cpp_pack_indexing)
        -> List<Pairs...[mapping.order[Is]]...>;
#elif __has_builtin(__type_pack_element)
        -> List<__type_pack_element<mapping.order[Is], Pairs...>...>;
#else
        -> List<type_list_element_t<mapping.order[Is], List<Pairs...>>...>;
#endif
    using type = decltype(reorder(std::index_sequence_for<Pairs...>{}));
};

} // namespace _hash

/**
 * @brief Generates a sorted type list based on the hash values of its elements.
 *
 * This meta-function tasks a TypeList, computes a hash for each contained type.
 * sorts them using the specified `Compare` policy, and extracts the original
 * types.
 *
 * @tparam TypeList The input type lsit (e.g., `type_list<int, float>`).
 * @tparam Hasher The hashing function/functor to apply to type names.
 * @tparam Compare The comparsion policy to use for sorting.
 *
 * @note Requires `TypeList` to satisfy `unique_type_list_t`.
 */
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    template <typename, typename> typename Compare = hash_less>
requires std::same_as<unique_type_list_t<TypeList>, TypeList>
struct hash_list;
template <
    template <typename...> typename Template, typename... Tys, auto Hasher,
    template <typename, typename> typename Compare>
struct hash_list<Template<Tys...>, Hasher, Compare> {
    using _sort = _hash::sort<
        Compare, Template<hash_pair<Tys, Hasher(name_of<Tys>())>...>>;
    using sort_result = typename _sort::type;
    using type        = type_list_convert_t<std::type_identity_t, sort_result>;
};

/// @brief Alias template for `hash_list::type`
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    template <typename, typename> typename Compare = hash_less>
using hash_list_t = typename hash_list<TypeList, Hasher, Compare>::type;

/**
 * @brief Extracts a value_list of hash values from a sorted TypeList.
 *
 * Sorts the input types by hash and then produces a `value_list` containing
 * the computed hash integers.
 *
 * @tparam TypeList The input type list.
 * @tparam Hasher The hashing function to use.
 * @tparam Compare The sorting comparison policy.
 */
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    template <typename, typename> typename Compare = hash_less>
struct hash_value {
    using hash_list = hash_list_t<TypeList, Hasher, Compare>;
    template <typename>
    struct _to_vlist;
    template <template <typename...> typename Template, typename... Pairs>
    struct _to_vlist<Template<Pairs...>> {
        using type = value_list<Pairs::value...>;
    };
    using type = _to_vlist<typename neutron::hash_list<
        TypeList, Hasher, Compare>::sort_result>::type;
};

/// @brief Alias template for `hash_value::type`
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    template <typename, typename> typename Compare = hash_less>
using hash_value_t = hash_value<TypeList, Hasher, Compare>::type;

/**
 * @brief Maps original types to their positions in the sorted hash sequence.
 *
 * This utility generates a `std::index_sequence` representing the new indices
 * of the original types after they have been sorted by their hash values.
 *
 * @tparam TypeList The input type list.
 * @tparam Hasher The hashing function to use.
 * @tparam Compare The sorting comparison policy.
 */
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    template <typename, typename> typename Compare = hash_less>
struct hash_sequence {
    using hash_list = hash_list_t<TypeList, Hasher, Compare>;

    template <typename Ty>
    static constexpr std::size_t find() noexcept {
        return []<std::size_t... Is>(std::index_sequence<Is...>) {
            std::size_t index = 0;
            (...,
             (index = std::is_same_v<Ty, type_list_element_t<Is, hash_list>>
                          ? Is
                          : index));
            return index;
        }(std::make_index_sequence<type_list_size_v<hash_list>>());
    }

    using type =
        std::remove_pointer_t<decltype([]<std::size_t... Is>(
                                           std::index_sequence<Is...>) {
            using sorter = neutron::hash_list<TypeList, Hasher, Compare>::_sort;
            if constexpr (requires { sorter::mapping; }) {
                return static_cast<
                    std::index_sequence<sorter::mapping.inverse[Is]...>*>(
                    nullptr);
            } else {
                return static_cast<std::index_sequence<
                    find<type_list_element_t<Is, TypeList>>()...>*>(nullptr);
            }
        }(std::make_index_sequence<type_list_size_v<TypeList>>()))>;
};

/// @brief Alias template for `hash_sequence::type`
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    template <typename, typename> typename Compare = hash_less>
using hash_sequence_t = hash_sequence<TypeList, Hasher, Compare>::type;

/**
 * @brief Creates a compile-time array of hash values for the given TypeList.
 *
 * @tparam TypeList The input type list.
 * @tparam Hasher The hashing function.
 * @tparam Compare The sorting policy.
 * @return A `std::array` (or similar) containing the sorted hash values.
 */
ATOM_EXPORT template <
    typename TypeList, auto Hasher = internal::hash,
    template <typename, typename> typename Compare = hash_less>
ATOM_ATTRS(ATOM_NODISCARD)
consteval auto make_hash_array() noexcept {
    if constexpr (type_list_size_v<TypeList> == 0) {
        return std::array<hash_t, 0>{};
    } else {
        return make_array<hash_value_t<TypeList, Hasher, Compare>>();
    }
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
    template <typename, typename> typename Compare = hash_less>
ATOM_ATTRS(ATOM_NODISCARD)
consteval long_hash_t make_array_hash() noexcept {
    auto array = make_hash_array<TypeList, Hasher, Compare>();
    return internal::hash_combine(array);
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
