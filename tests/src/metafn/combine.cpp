#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <concepts>
    #include <tuple>
    #include <utility>
    #include <neutron/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutron;

extern "C++" int test_metafn_combine() {
    // Merges elements that are specializations of the same template.
    static_assert(
        std::same_as<
            type_list_conbine_t<type_list<std::tuple<int>, std::tuple<char>>>,
            type_list<std::tuple<int, char>>>);

    // Specializations of other templates are kept apart.
    static_assert(
        std::same_as<
            type_list_conbine_t<type_list<
                std::tuple<int>, std::tuple<char>, std::pair<double, long>>>,
            type_list<std::tuple<int, char>, std::pair<double, long>>>);

    static_assert(std::same_as<type_list_conbine_t<type_list<>>, type_list<>>);
    static_assert(std::same_as<
                  type_list_conbine_t<std::tuple<
                      type_list<int>, std::tuple<char>, type_list<double>,
                      std::tuple<long>>>,
                  std::tuple<type_list<int, double>, std::tuple<char, long>>>);

    return neutron_test::result();
}
