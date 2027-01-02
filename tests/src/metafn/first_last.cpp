#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <concepts>
    #include <neutecs/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

extern "C++" int test_metafn_first_last() {
    // First and last element of a list.
    static_assert(
        std::same_as<type_list_first_t<type_list<int, char, double>>, int>);
    static_assert(
        std::same_as<type_list_last_t<type_list<int, char, double>>, double>);

    return neutecs_test::result();
}
