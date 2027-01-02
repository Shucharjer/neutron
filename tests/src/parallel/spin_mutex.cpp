#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <mutex>
    #include <neutecs/parallel.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

namespace {

void test_try_lock_succeeds_after_guard_unlocks() {
    spin_mutex mutex;

    { const std::lock_guard guard{ mutex }; }
    const std::unique_lock guard{ mutex, std::try_to_lock };

    require(guard.owns_lock());
}

} // namespace

extern "C++" int test_parallel_spin_mutex() {
    test_try_lock_succeeds_after_guard_unlocks();
    return neutecs_test::result();
}
