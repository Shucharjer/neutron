// expect: a system may specify invoke_parallel only once
#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <neutron/ecs.hpp>
#endif

using namespace neutron;
void system_fn() {}
using traits = system_traits<decltype(system_spec{
    &system_fn, invoke_parallel<2>, invoke_parallel<4> })>;
static_assert(traits::count == 0);
int main() {}
