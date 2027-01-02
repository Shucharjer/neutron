#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <concepts>
    #include <tuple>
    #include <variant>
    #include <neutecs/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

extern "C++" int test_metafn_export() {
    // Collects the arguments of matching specializations; others are dropped.
    static_assert(
        std::same_as<
            type_list_export_t<
                std::tuple,
                type_list<int, std::tuple<char>, std::tuple<double, float>>>,
            std::tuple<char, double, float>>);

    static_assert(
        std::same_as<
            type_list_export_as_t<
                std::tuple, type_list<int, std::tuple<char>>, std::variant>,
            std::variant<char>>);

    static_assert(
        std::same_as<
            value_list_export_t<
                value_list, type_list<value_list<1, 2>, int, value_list<3>>>,
            value_list<1, 2, 3>>);

    return neutecs_test::result();
}
