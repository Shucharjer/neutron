// With modules, an implementation unit of neutron that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <cstddef>
    #include <memory>
    #include <memory_resource>
    #include <new>
    #include <ranges>
    #include <span>
    #include <type_traits>
    #include <utility>
    #include <neutron/detail/ecs/utility/anchor.hpp>
#endif
#include "require.hpp"

using namespace neutron;

// data() returns a reference to the live pointer, so it follows reallocation.
static_assert(
    std::is_same_v<decltype(std::declval<anchor<int>&>().data()), int* const&>);
static_assert(std::is_same_v<
              decltype((std::declval<anchor<int>&>().data())), int* const&>);
static_assert(std::is_same_v<
              decltype(std::declval<const anchor<int>&>().data()),
              const int* const&>);
static_assert(std::is_same_v<
              decltype((std::declval<const anchor<int>&>().data())),
              const int* const&>);

namespace {

using int_anchor = anchor<int, std::allocator<int>>;

constexpr std::size_t reserved_capacity = 8;

void test_reserve_preserves_elements() {
    int_anchor values;
    values.emplace_back(3);
    values.push_back(5);

    values.reserve(reserved_capacity);

    require(values.size() == 2);
    require(values[0] == 3);
    require(values[1] == 5);
    require(values.capacity() >= reserved_capacity);
    require(*values.data() == 3);
    require(values.back() == 5);
}

void test_data_reference_follows_reallocation() {
    int_anchor values;
    values.emplace_back(3);
    values.push_back(5);
    auto* const& live_ptr       = values.data();
    const auto* before_relocate = live_ptr;

    values.reserve(reserved_capacity);

    require(live_ptr == values.data());
    require(live_ptr != before_relocate);

    const auto& const_values     = values;
    const auto* const& const_ptr = const_values.data();
    require(const_ptr == values.data());
}

void test_span_writes_through_to_storage() {
    int_anchor values;
    values.emplace_back(3);
    values.push_back(5);
    values.reserve(reserved_capacity);
    std::span<int> span(values);

    require(span.size() == 2);
    require(span[0] == 3);
    require(span[1] == 5);

    span[1] = 9;

    require(span[1] == 9);
    require(values[1] == 9);
    require(values.back() == 9);

    int sum = 0;
    for (int value : values) {
        sum += value;
    }
    require(sum == 3 + 9);
}

void test_copies_own_their_elements() {
    int_anchor values;
    values.emplace_back(3);
    values.emplace_back(4);
    auto copy   = values;
    copy.back() = 2;
    require(values.back() == 4);

    int_anchor target;
    auto* const& live = target.data();
    require(&(target = copy) == &target);
    require(live != copy.data());
    require(*live == 3);
    const auto* storage = live;
    copy.pop_back();
    require(target.size() == 2 && target.back() == 2);
    const auto& alias = target;
    target            = alias;
    require(target.back() == 2);
    target = copy;
    require(target.data() == storage);
    require(target.size() == 1 && target.back() == 3);
    copy.clear();
    target = copy;
    require(target.empty());
}

struct allocated_value {
    using allocator_type = std::pmr::polymorphic_allocator<>;
    int value;

    allocated_value(int number, allocator_type) : value(number) {}
    allocated_value(const allocated_value&) noexcept = default;
    allocated_value(const allocated_value& other, allocator_type)
        : value(other.value) {
        if (value == 2) {
            throw std::bad_alloc{};
        }
    }
};

void test_allocator_copy_failure_preserves_storage() {
    using values = anchor<
        allocated_value, std::pmr::polymorphic_allocator<allocated_value>>;
    values source;
    source.reserve(2);
    source.emplace_back(1);
    source.emplace_back(2);
    values target;
    target.reserve(2);
    target.emplace_back(4);
    const auto* storage = target.data();
    bool thrown         = false;
    ATOM_TRY { target = source; }
    ATOM_CATCH(const std::bad_alloc&) { thrown = true; }
    require(thrown);
    require(target.data() == storage);
    require(target.size() == 1 && target.back().value == 4);
    require(source.size() == 2 && source.back().value == 2);

    source.back().value = 3;
    target              = source;
    require(target.data() == storage);
    require(target.size() == 2 && target.back().value == 3);
    source.pop_back();
    target = source;
    require(target.data() == storage);
    require(target.capacity() == 2);
    require(target.size() == 1 && target.back().value == 1);
    source.clear();
    target = source;
    require(target.empty() && target.capacity() == 2);
    require(target.data() == storage);

    source.reserve(3);
    source.emplace_back(1);
    source.emplace_back(3);
    source.emplace_back(4);
    target = source;
    require(target.capacity() >= source.size());
    require(target.size() == 3 && target.back().value == 4);
}

void test_moved_to_anchor_owns_the_elements() {
    int_anchor values;
    values.emplace_back(3);
    values.push_back(9);

    int_anchor moved(std::move(values));

    require(moved.size() == 2);
    require(moved[0] == 3);
    require(moved[1] == 9);

    moved.pop_back();

    require(moved.size() == 1);
    require(moved.back() == 3);

    moved.clear();

    require(moved.empty());
}

void test_push_back_grows_geometrically() {
    int_anchor values;
    std::size_t reallocations = 0;
    const int* last           = nullptr;
    for (int i = 0; i < 1024; ++i) {
        values.push_back(i);
        if (values.data() != last) {
            ++reallocations;
            last = values.data();
        }
    }
    require(reallocations <= 12);
}

} // namespace

extern "C++" int test_ecs_utility_anchor() {
    test_reserve_preserves_elements();
    test_data_reference_follows_reallocation();
    test_span_writes_through_to_storage();
    test_copies_own_their_elements();
    test_allocator_copy_failure_preserves_storage();
    test_moved_to_anchor_owns_the_elements();
    test_push_back_grows_geometrically();
    return neutron_test::result();
}
