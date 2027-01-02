#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <concepts>
    #include <tuple>
    #include <utility>
    #include <neutecs/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

extern "C++" int test_metafn_substitute() {
    static_assert(std::same_as<
                  type_list_substitute_t<std::pair<int, const int>, int, long>,
                  std::pair<long, const int>>);
    static_assert(std::same_as<
                  type_list_substitute_t<type_list<>, int, long>, type_list<>>);

    // Replaces every occurrence of a type.
    static_assert(
        std::same_as<
            type_list_substitute_t<std::tuple<int, float, int>, int, long>,
            std::tuple<long, float, long>>);

    return neutecs_test::result();
}
