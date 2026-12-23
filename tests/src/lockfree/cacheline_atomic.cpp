#ifndef ATOM_USES_MODULES
    #include <neutron/lockfree.hpp>
#else
import std;
import neutron;
#endif

extern "C++" int test_lockfree_cacheline_atomic() {
    return 0;
}
