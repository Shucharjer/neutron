#include "neutron/detail/utility/macros.hpp"
#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <array>
    #include <memory>
    #include <new>
    #include <neutron/detail/memory/using_allocator.hpp>
#endif
#include "require.hpp"

namespace {

struct tracked {
    static inline int alive  = 0;
    static inline int budget = -1;

    tracked() {
        if (budget == 0) {
            throw std::bad_alloc{};
        }
        --budget;
        ++alive;
    }
    tracked(const tracked&) : tracked() {}
    tracked(tracked&&)                 = delete;
    tracked& operator=(const tracked&) = delete;
    tracked& operator=(tracked&&)      = delete;
    ~tracked() noexcept { --alive; }
};

struct throwing_iterator {
    const tracked* ptr;
    const tracked& operator*() const noexcept { return *ptr; }
    throwing_iterator& operator++() { throw std::bad_alloc{}; }
    bool operator==(const throwing_iterator&) const = default;
};

void test_partial_construction_rolls_back() {
    std::allocator<tracked> alloc;
    std::array<tracked, 2> elements;
    auto* source = elements.data();
    auto* dst    = neutron::allocate(alloc, 2);
    auto check   = [](auto construct) {
        tracked::budget = 1;
        bool thrown     = false;
        ATOM_TRY { construct(); }
        ATOM_CATCH(const std::bad_alloc&) { thrown = true; }
        require(thrown);
        require(tracked::alive == 2);
    };
    check([&] {
        neutron::uninitialized_default_construct_n_using_allocator(
            alloc, dst, 2);
    });
    check([&] {
        neutron::uninitialized_value_construct_n_using_allocator(alloc, dst, 2);
    });
    check([&] {
        neutron::uninitialized_fill_n_using_allocator(alloc, dst, 2, *source);
    });
    check([&] {
        neutron::uninitialized_copy_using_allocator(
            alloc, source, source + 2, dst);
    });
    check([&] {
        neutron::uninitialized_copy_using_allocator(
            alloc, throwing_iterator{ source }, throwing_iterator{ source + 2 },
            dst);
    });
    neutron::deallocate(alloc, dst, 2);
}

void test_successful_construction() {
    std::allocator<int> alloc;
    auto* dst = neutron::allocate(alloc, 2);
    require(
        neutron::uninitialized_value_construct_n_using_allocator(
            alloc, dst, 2) == dst + 2);
    require(dst[0] == 0 && dst[1] == 0);
    std::destroy_n(dst, 2);
    require(
        neutron::uninitialized_fill_n_using_allocator(alloc, dst, 2, 4) ==
        dst + 2);
    require(dst[0] == 4 && dst[1] == 4);
    std::destroy_n(dst, 2);
    neutron::deallocate(alloc, dst, 2);
}

} // namespace

extern "C++" int test_memory_using_allocator() {
    test_partial_construction_rolls_back();
    require(tracked::alive == 0);
    test_successful_construction();
    return neutron_test::result();
}
