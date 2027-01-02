#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <tuple>
    #include <neutecs/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

extern "C++" int test_metafn_same() {
    // Detects specializations of the same template.
    static_assert(
        type_list_has_same_template_v<std::tuple<int>, std::tuple<char>>);
    static_assert(!type_list_has_same_template_v<int, std::tuple<char>>);

    return neutecs_test::result();
}
