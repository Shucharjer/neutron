// expect: systems_of_worlds_in_different_run_envs_access_the_same_global
// Worlds of different run_envs run each stage at the same time when run
// together, here `startup`, in which both write the same global.
#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <cstddef>
    #include <memory>
    #include <neutron/ecs.hpp>
#endif

using namespace neutron;

void write_flag(global<int&>) {}

constexpr auto first  = world_desc | add_systems<stage::startup, &write_flag>;
constexpr auto second = first | execute<individual>;

int main() {
    run_envs_for<std::allocator<std::byte>, first, second> envs;
    static_cast<void>(envs);
}
