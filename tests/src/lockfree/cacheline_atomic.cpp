#ifndef ATOM_USES_MODULES
    #include <neutecs/lockfree.hpp>
#else
import std;
import neutecs;
#endif

extern "C++" int test_lockfree_cacheline_atomic() {
    return 0;
}
