#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <concepts>
    #include <cstdint>
    #include <memory>
    #include <memory_resource>
    #include <neutecs/memory.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

namespace {

using alloc_t     = std::allocator<std::byte>;
using pmr_alloc_t = std::pmr::polymorphic_allocator<std::byte>;

// Rebinding keeps the allocator template and replaces the value type.
static_assert(
    std::same_as<
        rebind_alloc_t<alloc_t, std::uint64_t>, std::allocator<std::uint64_t>>);
static_assert(std::same_as<
              rebind_alloc_t<pmr_alloc_t, std::uint64_t>,
              std::pmr::polymorphic_allocator<std::uint64_t>>);

} // namespace

extern "C++" int test_memory_rebind_alloc() { return neutecs_test::result(); }
