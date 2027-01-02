#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <concepts>
    #include <string>
    #include <tuple>
    #include <neutecs/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

extern "C++" int test_metafn_rebind() {
    // Moves the arguments into another template.
    static_assert(std::same_as<
                  type_list_rebind_t<
                      std::tuple, type_list<int, char, double, std::string>>,
                  std::tuple<int, char, double, std::string>>);

    return neutecs_test::result();
}
