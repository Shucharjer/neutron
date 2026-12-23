#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <concepts>
    #include <memory>
    #include <string>
    #include <type_traits>
    #include <neutron/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutron;

struct empty {};

template <auto V>
struct is_even : std::bool_constant<(V % 2 == 0)> {};

extern "C++" int test_metafn_filter() {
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
