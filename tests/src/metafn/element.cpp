#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <concepts>
    #include <neutron/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutron;

extern "C++" int test_metafn_element() {
    // Indexed access is zero-based.
    static_assert(std::same_as<
                  type_list_element_t<0, type_list<int, char, double>>, int>);
    static_assert(
        std::same_as<
            type_list_element_t<2, type_list<int, char, double>>, double>);

    static_assert(value_list_element_v<0, value_list<1, 2, 3>> == 1);
    static_assert(value_list_element_v<2, value_list<1, 2, 3>> == 3);
    static_assert(std::same_as<
                  decltype(value_list_element_v<1, value_list<0, 2U, false>>),
                  const unsigned int>);

    return neutron_test::result();
}
