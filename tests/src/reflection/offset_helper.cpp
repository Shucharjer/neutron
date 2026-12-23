// With modules, an implementation unit of neutron that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <cstddef>
    #include <cstdint>
    #include <neutron/detail/reflection/offset_helper.hpp>
#endif
#include "require.hpp"

// With reflection, only the legacy reflection uses `offset_helper`, so the
// module does not contain it.
#if !(defined(ATOM_USES_MODULES) && ATOM_HAS_REFLECTION)

using neutron::_refl::_offset_mapping;
using neutron::_refl::offset_helper;

namespace {

std::size_t offset_of_member(std::uint8_t offset_helper::* member) {
    alignas(offset_helper) std::byte storage[sizeof(offset_helper)]{}; // NOLINT
    auto* helper = reinterpret_cast<offset_helper*>(storage);
    return static_cast<std::size_t>(
        reinterpret_cast<std::byte*>(&(helper->*member)) - storage);
}

void test_every_offset_maps_to_member_at_that_offset() {
    // Includes offsets past the first mapping table.
    for (std::size_t offset = 0; offset != sizeof(offset_helper); ++offset) {
        require(offset_of_member(_offset_mapping(offset)) == offset);
    }
}

} // namespace

#endif

extern "C++" int test_reflection_offset_helper() {
#if !(defined(ATOM_USES_MODULES) && ATOM_HAS_REFLECTION)
    test_every_offset_maps_to_member_at_that_offset();
#endif
    return neutron_test::result();
}
