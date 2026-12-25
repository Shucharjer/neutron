#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <concepts>
    #include <cstddef>
    #include <type_traits>
    #include <neutron/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutron;

template <typename A, typename B>
using smaller = std::bool_constant<(sizeof(A) < sizeof(B))>;

template <std::size_t Size, std::size_t Id>
struct sized_type {
    unsigned char storage[Size];
};

extern "C++" int test_metafn_sort() {
    // Sorts by a binary comparison metafunction.
    static_assert(std::same_as<
                  type_list_sort_t<smaller, type_list<char, int, short>>,
                  type_list<char, short, int>>);

    // Keeps the relative order of distinct types that compare equivalent.
    static_assert(std::same_as<
                  type_list_sort_t<
                      smaller,
                      type_list<
                          sized_type<3, 0>, sized_type<1, 0>,
                          sized_type<2, 0>, sized_type<1, 1>,
                          sized_type<3, 1>, sized_type<2, 1>>>,
                  type_list<
                      sized_type<1, 0>, sized_type<1, 1>,
                      sized_type<2, 0>, sized_type<2, 1>,
                      sized_type<3, 0>, sized_type<3, 1>>>);

    return neutron_test::result();
}
