#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#endif
#include "require.hpp"

// No tests yet.

extern "C++" int test_memory_uninitialized_move_if_noexcept() { return neutecs_test::result(); }
