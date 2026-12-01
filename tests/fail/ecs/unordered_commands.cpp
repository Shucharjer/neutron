// expect: system_with_commands_is_not_ordered_with_another
// A system taking `commands` is not ordered with another one of its stage.
#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <cstddef>
    #include <memory>
    #include <neutron/ecs.hpp>
#endif

using namespace neutron;

void spawn(commands) {}
void other() {}

constexpr auto desc = world_desc | add_systems<stage::update, &spawn, &other>;

int main() {
    auto world = make_world<desc>();
    static_cast<void>(world);
}
