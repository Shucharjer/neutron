// expect: a system may specify individual only once
#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <neutron/ecs.hpp>
#endif

using namespace neutron;
void system_fn() {}
using traits =
    system_traits<decltype(system_spec{ &system_fn, individual, individual })>;
static_assert(traits::count == 0);
int main() {}
