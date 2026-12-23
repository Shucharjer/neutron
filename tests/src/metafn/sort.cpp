#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <concepts>
    #include <type_traits>
    #include <neutron/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutron;

template <typename A, typename B>
using smaller = std::bool_constant<(sizeof(A) < sizeof(B))>;

extern "C++" int test_metafn_sort() {
    // Sorts by a binary comparison metafunction.
    static_assert(std::same_as<
                  type_list_sort_t<smaller, type_list<char, int, short>>,
                  type_list<char, short, int>>);

    return neutron_test::result();
}
