// expect: systems_of_worlds_in_one_group_access_the_same_global
// Two worlds of one group write the same global in the same stage.
#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <cstddef>
    #include <memory>
    #include <neutecs/ecs.hpp>
#endif

using namespace neutecs;

void write_flag(global<int&>) {}

constexpr auto first  = world_desc | add_systems<stage::update, &write_flag>;
constexpr auto second = first | set_identifier<"second">;

int main() {
    run_envs_for<std::allocator<std::byte>, first, second> envs;
    static_cast<void>(envs);
}
