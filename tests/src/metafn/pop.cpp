#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <concepts>
    #include <neutecs/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

extern "C++" int test_metafn_pop() {
    // Removes the first element.
    static_assert(std::same_as<
                  type_list_pop_first_t<type_list<int, char, double>>,
                  type_list<char, double>>);

    return neutecs_test::result();
}
