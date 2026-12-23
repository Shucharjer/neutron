#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <neutron/ecs.hpp>
#endif
#include "require.hpp"

using namespace neutron;

// Not in the global namespace, where `shutdown` clashes with the winsock
// function declared by <windows.h>.
namespace {
using enum stage;
} // namespace

namespace {

void test_world_without_systems_is_constructible() {
    constexpr auto desc = world_desc | add_systems<update>;

    basic_world<std::remove_cvref_t<decltype(desc)>> world;
}

} // namespace

extern "C++" int test_ecs_core_world() {
    test_world_without_systems_is_constructible();
    return neutron_test::result();
}
