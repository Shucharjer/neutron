#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <concepts>
    #include <tuple>
    #include <neutecs/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

extern "C++" int test_metafn_append() {
    // Appends an empty instance of the template to the list.
    static_assert(std::same_as<
                  append_type_list_t<std::tuple, type_list<int, char>>,
                  type_list<int, char, std::tuple<>>>);

    static_assert(std::same_as<
                  append_value_list_t<value_list, type_list<int, char>>,
                  type_list<int, char, value_list<>>>);

    return neutecs_test::result();
}
