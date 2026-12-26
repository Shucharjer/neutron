#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <concepts>
    #include <neutron/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutron;

extern "C++" int
    test_metafn_dedup() { // Removes duplicates, keeping the first occurrence.
    static_assert(std::same_as<
                  dedup_type_list_t<type_list<int, char, int, double, char>>,
                  type_list<int, char, double>>);

    static_assert(std::same_as<
                  dedup_value_list_t<value_list<1, 2, 1, 3, 2>>,
                  value_list<1, 2, 3>>);
    static_assert(std::same_as<
                  dedup_type_list_t<type_list<int&, int, const int, int&>>,
                  type_list<int&, int, const int>>);
    static_assert(std::same_as<
                  dedup_value_list_t<value_list<1, 1U, 1, true, 1U>>,
                  value_list<1, 1U, true>>);
    static_assert(std::same_as<
                  dedup_value_list<value_list<2, 1, 3>, value_list<1, 1>>::type,
                  value_list<1, 1, 2, 3>>);

    return neutron_test::result();
}
