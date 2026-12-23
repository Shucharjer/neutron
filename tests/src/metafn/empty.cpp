#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <concepts>
    #include <tuple>
    #include <neutron/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutron;

extern "C++" int test_metafn_empty() {
    // Produces the same template with no arguments.
    static_assert(
        std::same_as<empty_type_list_t<std::tuple<int, char>>, std::tuple<>>);
    static_assert(
        std::same_as<empty_value_list_t<value_list<1, 2>>, value_list<>>);

    // Detects specializations without arguments.
    static_assert(is_empty_template_v<std::tuple<>>);
    static_assert(is_empty_template_v<value_list<>>);
    static_assert(!is_empty_template_v<std::tuple<int>>);

    return neutron_test::result();
}
