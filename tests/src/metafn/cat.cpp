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

extern "C++" int test_metafn_cat() {
    // Concatenates lists of the same kind in order.
    static_assert(
        std::same_as<
            type_list_cat_t<type_list<int, char>, type_list<double, float>>,
            type_list<int, char, double, float>>);

    static_assert(std::same_as<
                  value_list_cat_t<value_list<1, 2>, value_list<3>>,
                  value_list<1, 2, 3>>);

    // Flattens a list of lists into one inner list.
    static_assert(std::same_as<
                  type_list_list_cat_t<
                      type_list<std::tuple<int, char>, std::tuple<double>>>,
                  type_list<std::tuple<int, char, double>>>);

    static_assert(std::same_as<
                  type_list_value_list_cat_t<
                      type_list<value_list<1, 2>, value_list<3>>>,
                  type_list<value_list<1, 2, 3>>>);

    // Tagged lists keep a single tag.
    static_assert(
        std::same_as<
            tagged_type_list_cat_t<
                tagged_type_list<int, char>, tagged_type_list<int, double>>,
            tagged_type_list<int, char, double>>);

    static_assert(std::same_as<
                  type_list_cat_t<
                      std::tuple<int>, std::tuple<>, std::tuple<double>,
                      std::tuple<char>>,
                  std::tuple<int, double, char>>);
    static_assert(std::same_as<
                  value_list_cat_t<value_list<1>, value_list<>, value_list<2U>>,
                  value_list<1, 2U>>);
    static_assert(
        std::same_as<
            tagged_type_list_cat_t<
                tagged_type_list<int, char>, tagged_type_list<int, double>,
                tagged_type_list<int, bool>>,
            tagged_type_list<int, char, double, bool>>);

    return neutecs_test::result();
}
