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

extern "C++" int test_metafn_insert_inplace() {
    // Appends `std::tuple<Ty>` when no matching `std::tuple<...>` is present.
    static_assert(std::same_as<
                  insert_type_list_inplace_t<
                      std::tuple, int, type_list<char, double>>,
                  type_list<char, double, std::tuple<int>>>);

    // Merges `Ty` into the existing `std::tuple<...>` element in place.
    static_assert(std::same_as<
                  insert_type_list_inplace_t<
                      std::tuple, int, type_list<std::tuple<char>, double>>,
                  type_list<std::tuple<char, int>, double>>);

    // Tagged variants append a new tagged list or merge into the existing one.
    static_assert(std::same_as<
                  insert_tagged_type_list_inplace_t<
                      int, type_list<char, double>, float>,
                  type_list<char, double, tagged_type_list<int, float>>>);

    static_assert(
        std::same_as<
            insert_tagged_type_list_inplace_t<
                int, type_list<tagged_type_list<int, char>, double>, float>,
            type_list<tagged_type_list<int, char, float>, double>>);

    static_assert(std::same_as<
                  insert_tagged_value_list_inplace_t<int, type_list<char>, 42>,
                  type_list<char, tagged_value_list<int, 42>>>);

    static_assert(std::same_as<
                  insert_tagged_value_list_inplace_t<
                      int, type_list<tagged_value_list<int, 1>, char>, 42>,
                  type_list<tagged_value_list<int, 1, 42>, char>>);

    static_assert(std::same_as<
                  insert_range_tagged_value_list_inplace_t<
                      int, type_list<char>, tagged_value_list, 1, 2, 3>,
                  type_list<char, tagged_value_list<int, 1, 2, 3>>>);

    using initial = type_list<char, tagged_value_list<int, 2>>;
    static_assert(std::same_as<
                  insert_range_tagged_value_list_inplace_t<
                      int, initial, tagged_value_list>,
                  initial>);
    static_assert(std::same_as<
                  insert_range_tagged_value_list_inplace_t<
                      int, initial, tagged_value_list, 4U, true>,
                  type_list<char, tagged_value_list<int, 2, 4U, true>>>);

    return neutecs_test::result();
}
