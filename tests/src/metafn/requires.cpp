#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <type_traits>
    #include <neutecs/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

extern "C++" int test_metafn_requires() {
    // True only when every element satisfies the predicate.
    static_assert(
        type_list_requires_recurse_v<std::is_integral, type_list<int, char>>);
    static_assert(!type_list_requires_recurse_v<
                  std::is_integral, type_list<int, double>>);

    return neutecs_test::result();
}
