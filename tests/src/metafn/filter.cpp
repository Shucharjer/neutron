#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <concepts>
    #include <cstddef>
    #include <memory>
    #include <string>
    #include <type_traits>
    #include <utility>
    #include <neutron/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutron;

struct empty {};

template <auto V>
struct is_even : std::bool_constant<(V % 2 == 0)> {};

template <typename Number>
using even_type = is_even<Number::value>;

template <std::size_t... Indices>
consteval bool check_filter(std::index_sequence<Indices...>) {
    using types =
        type_list<std::integral_constant<std::size_t, 2 * Indices>...>;
    using values = value_list<(2 * Indices)...>;
    return std::same_as<type_list_filter_t<even_type, types>, types> &&
           std::same_as<value_list_filter_t<is_even, values>, values>;
}

extern "C++" int test_metafn_filter() {
    static_assert(check_filter(std::index_sequence<>{}));
    static_assert(check_filter(std::make_index_sequence<32>{}));
    static_assert(std::same_as<
                  type_list_filter_t<
                      std::is_integral, type_list<int, double, int, char>>,
                  type_list<int, int, char>>);
    static_assert(
        std::same_as<
            value_list_filter_t<is_even, value_list<1, 3>>, value_list<>>);
    static_assert(std::same_as<
                  value_list_filter_t<is_even, value_list<4, 3, 2U, 4>>,
                  value_list<4, 2U, 4>>);

    // Keeps the elements matching a predicate.
    static_assert(
        std::same_as<
            type_list_filter_t<
                std::is_empty,
                type_list<
                    empty, std::allocator<std::byte>, int, char, std::string>>,
            type_list<empty, std::allocator<std::byte>>>);

    static_assert(std::same_as<
                  value_list_filter_t<is_even, value_list<1, 2, 3, 4>>,
                  value_list<2, 4>>);

    // Falls back to the default when nothing matches.
    static_assert(std::same_as<
                  type_list_filter_nempty_t<
                      std::is_pointer, type_list<int, char>, void>,
                  void>);

    static_assert(std::same_as<
                  type_list_filter_nempty_t<
                      std::is_integral, type_list<int, char>, void>,
                  type_list<int, char>>);

    // Keeps the tagged lists with the given tag.
    static_assert(
        std::same_as<
            type_list_filter_tagged_t<
                int, type_list<
                         tagged_type_list<int, char>,
                         tagged_type_list<float, double>,
                         tagged_value_list<int, 1>>>,
            type_list<tagged_type_list<int, char>, tagged_value_list<int, 1>>>);

    static_assert(std::same_as<
                  type_list_filter_tagged_nempty_t<
                      float, type_list<tagged_type_list<int, char>>, void>,
                  void>);

    return neutron_test::result();
}
