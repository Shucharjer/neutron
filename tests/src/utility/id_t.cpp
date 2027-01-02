#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <atomic>
    #include <cstdint>
    #include <limits>
    #include <type_traits>
    #include <neutecs/utility.hpp>
#endif
#include "require.hpp"
#if __has_include(<sys/types.h>)
    #ifndef ATOM_USES_MODULES
        #include <sys/types.h>
    #endif
#endif

namespace {

// The width is selected by UTILS_LONG_ID.
#ifndef UTILS_LONG_ID
static_assert(std::is_same_v<neutecs::id_t, std::uint32_t>);
#else
static_assert(std::is_same_v<neutecs::id_t, std::uint64_t>);
#endif

// The alias is re-exported into the global namespace.
static_assert(std::is_same_v<::id_t, neutecs::id_t>);

// Usable as a cheap, atomically shared counter
static_assert(std::is_unsigned_v<neutecs::id_t>);
static_assert(std::is_trivially_copyable_v<neutecs::id_t>);
static_assert(std::atomic<neutecs::id_t>::is_always_lock_free);

void test_increment_past_max_wraps_to_zero() {
    neutecs::id_t value = (std::numeric_limits<neutecs::id_t>::max)();

    ++value;

    require(value == 0);
}

} // namespace

extern "C++" int test_utility_id_t() {
    test_increment_past_max_wraps_to_zero();
    return neutecs_test::result();
}
