#ifdef ATOM_USES_MODULES
import std;
import neutron;
#endif
#include "require.hpp"

// No tests yet.

extern "C++" int test_memory_uninitialized_move_if_noexcept() { return neutron_test::result(); }
