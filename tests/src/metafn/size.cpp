#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <neutecs/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

extern "C++" int test_metafn_size() {
    // Number of elements.
    static_assert(type_list_size_v<type_list<int, char, double>> == 3);
    static_assert(type_list_size_v<type_list<>> == 0);
    static_assert(value_list_size_v<value_list<1, 2, 3>> == 3);

    return neutecs_test::result();
}
