#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <mutex>
    #include <neutron/parallel.hpp>
#endif
#include "require.hpp"

using namespace neutron;

namespace {

void test_try_lock_succeeds_after_guard_unlocks() {
    spinlock lock;

    { const std::lock_guard guard{ lock }; }
    const std::unique_lock guard{ lock, std::try_to_lock };

    require(guard.owns_lock());
}

} // namespace

extern "C++" int test_parallel_spinlock() {
    test_try_lock_succeeds_after_guard_unlocks();
    return neutron_test::result();
}
