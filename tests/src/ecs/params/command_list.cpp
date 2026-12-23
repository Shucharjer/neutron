#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <neutron/ecs.hpp>
#endif
#include "require.hpp"

// Placeholder: only checks that the ECS header compiles.
extern "C++" int test_ecs_params_command_list() { return neutron_test::result(); }
