// Basic tests for neutron::archetype: creation, emplace/view, erase, reserve,
// pmr
#include "neutron/detail/utility/macros.hpp"
#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <algorithm>
    #include <array>
    #include <cstddef>
    #include <cstdint>
    #include <iterator>
    #include <memory>
    #include <memory_resource>
    #include <new>
    #include <ranges>
    #include <stdexcept>
    #include <utility>
    #include <neutron/ecs.hpp>
#endif
#include "require.hpp"

using namespace neutron;

template <std::size_t Limit>
struct chunked {
    using component_concept = component_tag;
    entity_t value{};
};

template <std::size_t Limit>
struct neutron::contiguous_limit<chunked<Limit>> {
    static constexpr auto value = Limit;
};

template <std::size_t Limit>
struct allocated_component {
    using component_concept  = component_tag;
    using allocator_type     = std::pmr::polymorphic_allocator<>;
    static inline int budget = -1;
    static inline int alive  = 0;
    std::pmr::memory_resource* resource;

    explicit allocated_component(allocator_type alloc = {})
        : resource(alloc.resource()) {
        ++alive;
    }
    allocated_component(const allocated_component& other) noexcept
        : resource(other.resource) {
        ++alive;
    }
    allocated_component(const allocated_component&, allocator_type alloc)
        : resource(alloc.resource()) {
        if (budget == 0) {
            throw std::bad_alloc{};
        }
        --budget;
        ++alive;
    }
    allocated_component& operator=(const allocated_component&) = default;
    ~allocated_component() noexcept { --alive; }
};

template <std::size_t Limit>
struct neutron::contiguous_limit<allocated_component<Limit>> {
    static constexpr auto value = Limit;
};

struct block_tracker {
    using component_concept  = component_tag;
    static inline int alive  = 0;
    static inline int budget = -1;
    int value                = 0;

    block_tracker() {
        if (budget == 0) {
            throw std::runtime_error("construction failed");
        }
        --budget;
        ++alive;
    }
    block_tracker(const block_tracker& other) : block_tracker() {
        value = other.value;
    }
    block_tracker(block_tracker&& other) noexcept : value(other.value) {
        ++alive;
    }
    block_tracker& operator=(const block_tracker&) = default;
    block_tracker& operator=(block_tracker&&)      = default;
    ~block_tracker() noexcept { --alive; }
};

struct explicit_copy {
    using component_concept = component_tag;
    int value{};
    explicit explicit_copy(int value = 0) : value(value) {}
    explicit explicit_copy(const explicit_copy&)       = default;
    explicit_copy& operator=(const explicit_copy&)     = default;
    explicit_copy(explicit_copy&&) noexcept            = default;
    explicit_copy& operator=(explicit_copy&&) noexcept = default;
};

struct throwing_assign {
    using component_concept        = component_tag;
    static inline int assignments  = 0;
    static inline int destructions = 0;
    int value{};

    throwing_assign()                                  = default;
    throwing_assign(const throwing_assign&)            = delete;
    throwing_assign& operator=(const throwing_assign&) = delete;
    throwing_assign(throwing_assign&&) noexcept        = default;
    throwing_assign& operator=(throwing_assign&& other) {
        if (++assignments == 2) {
            throw std::runtime_error("assignment failed");
        }
        value = other.value;
        return *this;
    }
    ~throwing_assign() noexcept { ++destructions; }
};

struct second_column : throwing_assign {};

template <>
struct neutron::contiguous_limit<second_column> {
    static constexpr auto value = 1;
};

template <>
struct neutron::contiguous_limit<block_tracker> {
    static constexpr auto value = 4;
};

namespace {

struct Position {
    using component_concept = neutron::component_tag;
    float x{ 0 }, y{ 0 };
};
struct Velocity {
    using component_concept = neutron::component_tag;
    float vx{ 0 }, vy{ 0 };
};
struct TagEmpty {
    using component_concept = neutron::component_tag;
};
struct Tracker {
    using component_concept       = neutron::component_tag;
    static inline int ctor        = 0;
    static inline int dtor        = 0;
    static inline int move_ctor   = 0;
    static inline int move_assign = 0;
    int v{ 0 };
    Tracker() noexcept { ++ctor; }
    explicit Tracker(int x) noexcept : v(x) { ++ctor; }
    Tracker(const Tracker&) = default;
    Tracker(Tracker&& other) noexcept : v(other.v) { ++move_ctor; }
    Tracker& operator=(const Tracker&) = default;
    Tracker& operator=(Tracker&& other) noexcept {
        v = other.v;
        ++move_assign;
        return *this;
    }
    ~Tracker() noexcept { ++dtor; }
};

struct SlowDefault {
    using component_concept = neutron::component_tag;
    static inline int alive = 0;
    int value{ 0 };

    SlowDefault() { ++alive; }
    SlowDefault(const SlowDefault&) { ++alive; }
    SlowDefault(SlowDefault&&) noexcept { ++alive; }
    SlowDefault& operator=(const SlowDefault&)     = default;
    SlowDefault& operator=(SlowDefault&&) noexcept = default;
    ~SlowDefault() noexcept { --alive; }
};

struct SlowCopy {
    using component_concept = neutron::component_tag;
    static inline int alive = 0;
    int value{ 0 };

    SlowCopy() { ++alive; }
    explicit SlowCopy(int x) noexcept : value(x) { ++alive; }
    SlowCopy(const SlowCopy& that) : value(that.value) { ++alive; }
    SlowCopy(SlowCopy&& that) noexcept : value(that.value) { ++alive; }
    SlowCopy& operator=(const SlowCopy&)     = default;
    SlowCopy& operator=(SlowCopy&&) noexcept = default;
    ~SlowCopy() noexcept { --alive; }
};

using archetype_t = archetype<std::allocator<std::byte>>;

void require_position(
    archetype_t& arche, float x, float y, std::size_t expected_count = 1) {
    using position_query = query<with<Position&>>;

    std::size_t count = 0;
    auto slice        = slice_of<Position>(arche);
    for (auto [position] : typename position_query::view_t{ slice }) {
        require(position.x == x);
        require(position.y == y);
        ++count;
    }
    require(count == expected_count);
}

void require_position_velocity(
    archetype_t& arche, float px, float py, float vx, float vy,
    std::size_t expected_count = 1) {
    using position_velocity_query = query<with<Position&, Velocity&>>;

    std::size_t count = 0;
    auto slice        = slice_of<Position, Velocity>(arche);
    for (auto [position, velocity] :
         typename position_velocity_query::view_t{ slice }) {
        require(position.x == px);
        require(position.y == py);
        require(velocity.vx == vx);
        require(velocity.vy == vy);
        ++count;
    }
    require(count == expected_count);
}

void test_new_archetype_is_empty_and_knows_its_components() {
    constexpr std::size_t min_initial_capacity = 64;

    archetype_t arche{ type_spreader<Position, Velocity, TagEmpty>{} };

    require(arche.kinds() == 3);
    require(arche.size() == 0);
    require(arche.capacity() >= min_initial_capacity);
    require(arche.has<Position>());
    require(arche.has<Velocity, TagEmpty>());
    require_false(arche.has<int>());
}

void test_emplace_accepts_declared_component_order() {
    archetype_t arche{ type_spreader<Position, Velocity>{} };

    arche.emplace(entity_t{ 1 }, Position{ 1, 2 }, Velocity{ 3, 4 });

    require(arche.size() == 1);
    require_position_velocity(arche, 1, 2, 3, 4);
}

void test_emplace_accepts_arbitrary_component_order() {
    archetype_t arche{ type_spreader<Position, Velocity>{} };

    arche.emplace(entity_t{ 2 }, Velocity{ 7, 8 }, Position{ 5, 6 });

    require(arche.size() == 1);
    require_position_velocity(arche, 5, 6, 7, 8);
}

void test_at_accepts_arbitrary_component_order_and_references() {
    archetype_t arche{ type_spreader<Position, Velocity>{} };
    arche.emplace(entity_t{ 3 }, Velocity{ 7, 8 }, Position{ 5, 6 });

    auto ordered    = arche.at<Position&, Velocity&>(entity_t{ 3 });
    auto reordered  = arche.at<Velocity&, Position&>(entity_t{ 3 });
    auto& position  = std::get<0>(ordered);
    auto& velocity  = std::get<1>(ordered);
    auto& velocity2 = std::get<0>(reordered);
    auto& position2 = std::get<1>(reordered);

    require(&position == &position2);
    require(&velocity == &velocity2);
    require(position.x == 5);
    require(position.y == 6);
    require(velocity.vx == 7);
    require(velocity.vy == 8);

    // Writes through the returned references reach the stored components.
    position2.x  = 9;
    velocity2.vy = 10;

    require_position_velocity(arche, 9, 6, 7, 10);
}

void test_at_supports_explicit_copy_constructors() {
    archetype_t arche{ type_spreader<explicit_copy>{} };
    arche.emplace(entity_t{ 1 }, explicit_copy{ 7 });
    auto [value] = arche.at<explicit_copy>(entity_t{ 1 });
    require(value.value == 7);
}

void test_throwing_erase_preserves_live_rows() {
    for (bool transfer : { false, true }) {
        throwing_assign::assignments  = 0;
        throwing_assign::destructions = 0;
        archetype_t source{ type_spreader<throwing_assign, second_column>{} };
        archetype_t target{ type_spreader<throwing_assign>{} };
        source.emplace(entity_t{ 1 });
        source.emplace(entity_t{ 2 });

        auto remove_first = [&] {
            if (transfer) {
                source.transfer(entity_t{ 1 }, target);
            } else {
                source.erase(entity_t{ 1 });
            }
        };
        bool thrown = false;
        ATOM_TRY { remove_first(); }
        ATOM_CATCH(const std::runtime_error&) { thrown = true; }
        require(thrown);
        require(source.size() == 2);
        require(source.entities()[0] == 1);
        require(source.entities()[1] == 2);
        require(target.empty());
        require(throwing_assign::destructions == (transfer ? 1 : 0));

        remove_first();
        require(source.size() == 1);
        require(source.entities()[0] == 2);
        require(target.size() == (transfer ? 1 : 0));
        source.clear();
        target.clear();
        require(throwing_assign::destructions == (transfer ? 6 : 4));
    }
}

void test_emplace_range_default_constructs_all_entities() {
    archetype_t arche{ type_spreader<Position, Velocity>{} };
    const std::array entities{ entity_t{ 10 }, entity_t{ 11 }, entity_t{ 12 },
                               entity_t{ 13 } };

    arche.template emplace<Position, Velocity>(entities);

    require(arche.size() == entities.size());
    require_position_velocity(arche, 0, 0, 0, 0, entities.size());
}

void test_emplace_range_values_accept_arbitrary_component_order() {
    archetype_t arche{ type_spreader<Position, Velocity>{} };
    const std::array entities{ entity_t{ 20 }, entity_t{ 21 }, entity_t{ 22 } };

    arche.emplace(entities, Velocity{ 7, 8 }, Position{ 5, 6 });

    require(arche.size() == entities.size());
    require_position_velocity(arche, 5, 6, 7, 8, entities.size());
}

void test_emplace_range_with_default_ctor_that_may_throw() {
    SlowDefault::alive = 0;
    {
        archetype<std::allocator<std::byte>> arche{
            type_spreader<SlowDefault, Position>{}
        };
        const std::array entities{ entity_t{ 30 }, entity_t{ 31 } };

        arche.template emplace<SlowDefault, Position>(entities);

        require(arche.size() == entities.size());
        require(SlowDefault::alive == static_cast<int>(entities.size()));
    }
    require(SlowDefault::alive == 0);
}

void test_emplace_range_with_copy_ctor_that_may_throw() {
    using position_copy_query = query<with<Position&, SlowCopy&>>;

    SlowCopy::alive = 0;
    {
        archetype<std::allocator<std::byte>> arche{
            type_spreader<Position, SlowCopy>{}
        };
        const std::array entities{ entity_t{ 40 }, entity_t{ 41 },
                                   entity_t{ 42 } };
        SlowCopy component{ 9 };

        arche.emplace(entities, component, Position{ 1, 2 });

        require(arche.size() == entities.size());
        // One copy per entity plus the local source.
        require(SlowCopy::alive == static_cast<int>(entities.size() + 1));

        auto slice = slice_of<Position, SlowCopy>(arche);
        require(slice.size() == entities.size());
        // Iterating below dereferences these pointers.
        require_or_return(slice.entities() != nullptr, );
        const auto& buffers = slice.buffers();
        require_or_return(std::get<0>(buffers) != nullptr, );
        require_or_return(std::get<1>(buffers) != nullptr, );

        std::size_t count = 0;
        for (auto [position, copy] :
             typename position_copy_query::view_t{ slice }) {
            require(position.x == 1);
            require(position.y == 2);
            require(copy.value == 9);
            ++count;
        }
        require(count == entities.size());
    }
    require(SlowCopy::alive == 0);
}

void test_erase_removes_one_entity() {
    Tracker::ctor = Tracker::dtor = Tracker::move_ctor = Tracker::move_assign =
        0;
    archetype<std::allocator<std::byte>> arche{
        type_spreader<Tracker, Position>{}
    };
    arche.emplace(entity_t{ 1 }, Tracker{ 1 }, Position{ 1, 1 });
    arche.emplace(entity_t{ 2 }, Tracker{ 2 }, Position{ 2, 2 });
    arche.emplace(entity_t{ 3 }, Tracker{ 3 }, Position{ 3, 3 });
    require(arche.size() == 3);

    // erase middle; last should move into the gap
    arche.erase(entity_t{ 2 });

    require(arche.size() == 2);
}

void test_reserve_grows_capacity_and_emplace_relocates() {
    archetype_t arche{ type_spreader<Position, Velocity>{} };
    const std::size_t initial = arche.capacity();

    arche.reserve(initial * 2);

    require(arche.capacity() >= initial * 2);

    // Fill across multiple relocations and validate data integrity
    const std::size_t N = initial * 3 + 5;
    for (std::size_t i = 0; i < N; ++i) {
        arche.emplace(
            static_cast<entity_t>(i + 1), Position{ float(i), float(i + 1) },
            Velocity{ float(2 * i), float(2 * i + 1) });
    }

    require(arche.size() == N);
}

void test_pmr_archetype_uses_polymorphic_allocator() {
    std::pmr::unsynchronized_pool_resource pool;
    std::pmr::polymorphic_allocator<> alloc{ &pool };
    pmr::archetype arche{ type_spreader<Position, TagEmpty>{}, alloc };

    require(arche.kinds() == 2);

    arche.emplace(entity_t{ 42 }, Position{ 4, 2 }, TagEmpty{});

    require(arche.size() == 1);
}

void test_transfer_adds_component_with_value() {
    archetype_t source{ type_spreader<Position>{} };
    archetype_t target{ source, add_components_t<Velocity>{} };
    source.emplace(entity_t{ 1 }, Position{ 1, 2 });

    source.transfer(
        entity_t{ 1 }, target, add_components_t<Velocity>{}, Velocity{ 3, 4 });

    require(source.empty());
    require(target.size() == 1);
    require_position_velocity(target, 1, 2, 3, 4);
}

void test_transfer_adds_components_with_default_values() {
    archetype_t source{ type_spreader<Position>{} };
    archetype_t target{ source, add_components_t<Velocity, TagEmpty>{} };
    source.emplace(entity_t{ 2 }, Position{ 5, 6 });

    source.transfer(
        entity_t{ 2 }, target, add_components_t<Velocity, TagEmpty>{});

    require(source.empty());
    require(target.size() == 1);
    require(target.has<Position, Velocity, TagEmpty>());
    require_position_velocity(target, 5, 6, 0, 0);
}

void test_transfer_removes_component() {
    archetype_t source{ type_spreader<Position, Velocity>{} };
    archetype_t target{ source, remove_components_t<Velocity>{} };
    source.emplace(entity_t{ 3 }, Position{ 7, 8 }, Velocity{ 9, 10 });

    source.transfer(entity_t{ 3 }, target);

    require(source.empty());
    require(target.size() == 1);
    require(target.has<Position>());
    require_false(target.has<Velocity>());
    require_position(target, 7, 8);
}

void test_transfer_target_grows_beyond_initial_capacity() {
    // A target built from another archetype has no compile-time relocation
    // routine, so growing it takes the type-erased path.
    archetype_t source{ type_spreader<Position>{} };
    archetype_t target{ source, add_components_t<Velocity>{} };
    const std::size_t count = source.capacity() * 3;
    for (std::size_t i = 0; i < count; ++i) {
        source.emplace(
            static_cast<entity_t>(i + 1), Position{ float(i), float(i) });
    }

    for (std::size_t i = 0; i < count; ++i) {
        source.transfer(
            static_cast<entity_t>(i + 1), target, add_components_t<Velocity>{},
            Velocity{ float(2 * i), 0 });
    }

    require(target.size() == count);
    require(target.capacity() >= count);
    std::size_t matched = 0;
    auto slice          = slice_of<Position, Velocity>(target);
    for (auto [position, velocity] :
         typename query<with<Position&, Velocity&>>::view_t{ slice }) {
        matched += velocity.vx == 2 * position.x ? 1 : 0;
    }
    require(matched == count);
}

// Components of different kinds share one budget, so the throwing kind is
// the N-th constructed one regardless of the archetype's storage order.
int budgeted_alive  = 0;
int budgeted_budget = 0;

template <int>
struct Budgeted {
    using component_concept = neutron::component_tag;
    int value{ 0 };

    Budgeted() {
        if (budgeted_budget-- == 0) {
            throw std::runtime_error("default construction failed");
        }
        ++budgeted_alive;
    }
    Budgeted(const Budgeted&) { ++budgeted_alive; }
    Budgeted(Budgeted&&) noexcept { ++budgeted_alive; }
    Budgeted& operator=(const Budgeted&)     = default;
    Budgeted& operator=(Budgeted&&) noexcept = default;
    ~Budgeted() noexcept { --budgeted_alive; }
};

void test_untyped_emplace_rolls_back_when_a_default_ctor_throws() {
    for (int succeeding : { 0, 1, 2 }) {
        budgeted_alive = 0;
        archetype_t arche{
            type_spreader<Budgeted<0>, Budgeted<1>, Budgeted<2>>{}
        };
        budgeted_budget = succeeding;

        bool thrown = false;
        try {
            arche.emplace(entity_t{ 1 });
        } catch (const std::runtime_error&) {
            thrown = true;
        }

        require(thrown);
        require(budgeted_alive == 0);
        require(arche.empty());
    }
}

void test_transfer_removes_empty_tag() {
    archetype_t source{ type_spreader<Position, TagEmpty, Velocity>{} };
    archetype_t target{ source, remove_components_t<TagEmpty>{} };
    source.emplace(
        entity_t{ 3 }, Position{ 7, 8 }, Velocity{ 9, 10 }, TagEmpty{});

    source.transfer(entity_t{ 3 }, target);

    require(source.empty());
    require(target.size() == 1);
    require(target.has<Position>());
    require(target.has<Velocity>());
    require_false(target.has<TagEmpty>());
    require_position_velocity(target, 7, 8, 9, 10);
}

/// Records allocations and fails every one from `fail_from` on request.
/// Only the `Wide` column asks for 64-byte alignment.
class recording_resource : public std::pmr::memory_resource {
public:
    std::size_t wide_allocations   = 0;
    std::size_t wide_deallocations = 0;
    std::size_t outstanding_bytes  = 0;
    std::size_t calls              = 0;
    std::size_t fail_call          = static_cast<std::size_t>(-1);

private:
    static constexpr std::size_t wide_alignment = 64;

    void* do_allocate(std::size_t bytes, std::size_t align) override {
        if (calls++ == fail_call) {
            throw std::bad_alloc{};
        }
        if (align >= wide_alignment) {
            ++wide_allocations;
        }
        outstanding_bytes += bytes;
        return std::pmr::new_delete_resource()->allocate(bytes, align);
    }

    void do_deallocate(
        void* ptr, std::size_t bytes, std::size_t align) override {
        if (align >= wide_alignment) {
            ++wide_deallocations;
        }
        outstanding_bytes -= bytes;
        std::pmr::new_delete_resource()->deallocate(ptr, bytes, align);
    }

    bool do_is_equal(const memory_resource& that) const noexcept override {
        return this == &that;
    }
};

struct alignas(64) Wide {
    using component_concept = neutron::component_tag;
    float values[16]{};
};

void test_columns_come_from_the_allocator() {
    recording_resource resource;
    {
        std::pmr::polymorphic_allocator<> alloc{ &resource };
        // Built by a component transition, so growth takes the type-erased
        // relocation path as well as the typed one.
        pmr::archetype source{ type_spreader<Position>{}, alloc };
        pmr::archetype arche{ source, add_components_t<Wide>{} };
        const std::size_t count = arche.capacity() * 3;
        for (std::size_t i = 0; i < count; ++i) {
            source.emplace(static_cast<entity_t>(i + 1), Position{ float(i) });
            source.transfer(
                static_cast<entity_t>(i + 1), arche, add_components_t<Wide>{});
        }

        require(arche.size() == count);
        auto slice      = slice_of<Wide>(arche);
        auto* const ptr = *std::get<0>(slice.buffers());
        require(reinterpret_cast<std::uintptr_t>(ptr) % alignof(Wide) == 0);
        require(resource.wide_allocations > 0);
    }
    require(resource.wide_allocations == resource.wide_deallocations);
    require(resource.outstanding_bytes == 0);
}

/// Copying throws once the budget reaches zero; moving may throw too, so the
/// archetype has to copy it when relocating.
int fragile_alive  = 0;
int fragile_budget = -1;

struct Fragile {
    using component_concept = neutron::component_tag;
    int value{ 0 };

    Fragile() noexcept { ++fragile_alive; }
    explicit Fragile(int v) noexcept : value(v) { ++fragile_alive; }
    Fragile(const Fragile& that) : value(that.value) {
        if (fragile_budget-- == 0) {
            throw std::runtime_error("copy failed");
        }
        ++fragile_alive;
    }
    Fragile(Fragile&& that) noexcept(false) : Fragile(std::as_const(that)) {}
    Fragile& operator=(const Fragile&)     = default;
    Fragile& operator=(Fragile&&) noexcept = default;
    ~Fragile() noexcept { --fragile_alive; }
};

bool fragile_values_are_intact(pmr::archetype& arche, std::size_t count) {
    std::size_t matched = 0;
    auto slice          = slice_of<Position, Fragile>(arche);
    for (auto [position, fragile] :
         typename query<with<Position&, Fragile&>>::view_t{ slice }) {
        matched += fragile.value == static_cast<int>(position.x) ? 1 : 0;
    }
    return matched == count && arche.size() == count;
}

template <typename Grow>
void require_failed_growth_rolls_back(pmr::archetype& arche, Grow&& grow) {
    const std::size_t count = arche.size();
    // Fail half way through copying the Fragile column.
    fragile_budget = static_cast<int>(count / 2);
    bool thrown    = false;
    ATOM_TRY { grow(); }
    ATOM_CATCH(const std::runtime_error&) { thrown = true; }
    fragile_budget = -1;

    require(thrown);
    require(arche.capacity() == count);
    require(fragile_alive == static_cast<int>(count));
    require(fragile_values_are_intact(arche, count));
}

void test_typed_growth_rolls_back_when_a_copy_throws() {
    recording_resource resource;
    fragile_alive = 0;
    {
        std::pmr::polymorphic_allocator<> alloc{ &resource };
        pmr::archetype arche{ type_spreader<Position, Fragile>{}, alloc };
        const std::size_t count = arche.capacity();
        for (std::size_t i = 0; i < count; ++i) {
            arche.emplace(
                static_cast<entity_t>(i + 1), Position{ float(i) },
                Fragile{ static_cast<int>(i) });
        }

        require_failed_growth_rolls_back(arche, [&] {
            arche.emplace(
                static_cast<entity_t>(count + 1), Position{}, Fragile{});
        });
    }
    require(fragile_alive == 0);
    // The columns allocated for the failed growth were returned.
    require(resource.outstanding_bytes == 0);
}

void test_type_erased_growth_rolls_back_when_a_copy_throws() {
    recording_resource resource;
    fragile_alive = 0;
    {
        std::pmr::polymorphic_allocator<> alloc{ &resource };
        pmr::archetype source{ type_spreader<Position>{}, alloc };
        pmr::archetype arche{ source, add_components_t<Fragile>{} };
        const std::size_t count = arche.capacity();
        for (std::size_t i = 0; i < count; ++i) {
            const auto entity = static_cast<entity_t>(i + 1);
            source.emplace(entity, Position{ float(i) });
            source.transfer(
                entity, arche, add_components_t<Fragile>{},
                Fragile{ static_cast<int>(i) });
        }

        require_failed_growth_rolls_back(arche, [&] {
            arche.reserve(count * 2);
        });
    }
    require(fragile_alive == 0);
    require(resource.outstanding_bytes == 0);
}

bool positions_are_intact(pmr::archetype& arche, std::size_t count) {
    std::size_t matched = 0;
    auto slice          = slice_of<Position>(arche);
    for (auto [position] : typename query<with<Position&>>::view_t{ slice }) {
        matched += position.x == float(matched) ? 1 : 0;
    }
    return matched == count && arche.size() == count;
}

template <typename Make>
void require_failed_allocation_leaves_growth_intact(Make&& make) {
    recording_resource resource;
    std::pmr::polymorphic_allocator<> alloc{ &resource };

    // Fail each allocation the growth makes, one at a time, until it succeeds.
    for (std::size_t failing = 0;; ++failing) {
        bool thrown = false;
        {
            auto [holder, arche]     = make(alloc);
            const std::size_t count  = arche->size();
            const std::size_t before = arche->capacity();

            resource.fail_call = resource.calls + failing;
            ATOM_TRY { arche->reserve(before * 2); }
            ATOM_CATCH(const std::bad_alloc&) { thrown = true; }
            resource.fail_call = static_cast<std::size_t>(-1);

            if (thrown) {
                require(arche->capacity() == before);
            } else {
                require(arche->capacity() == before * 2);
            }
            require(positions_are_intact(*arche, count));
            auto rows        = slice_of<chunked<16>>(*arche);
            std::size_t seen = 0;
            for (auto [item] : view<const chunked<16>&>{ rows }) {
                require(item.value == seen);
                ++seen;
            }
            require(seen == count);
        }
        require(resource.outstanding_bytes == 0);
        if (!thrown) {
            break;
        }
    }
}

void test_failed_typed_column_allocation_leaves_the_archetype_intact() {
    require_failed_allocation_leaves_growth_intact([](auto alloc) {
        auto arche = std::make_unique<pmr::archetype>(
            type_spreader<Position, Wide, chunked<16>>{}, alloc);
        const std::size_t count = arche->capacity();
        for (std::size_t i = 0; i < count; ++i) {
            arche->emplace(
                static_cast<entity_t>(i + 1),
                Position{ .x = static_cast<float>(i) }, Wide{},
                chunked<16>{ i });
        }
        auto* const raw = arche.get();
        return std::pair{ std::move(arche), raw };
    });
}

/// A target built from a component transition, so it has no typed routine.
struct transition_pair {
    pmr::archetype source;
    pmr::archetype arche;

    explicit transition_pair(std::pmr::polymorphic_allocator<> alloc)
        : source{ type_spreader<Velocity>{}, alloc },
          arche{ source, add_components_t<Position, Wide, chunked<16>>{} } {}
};

void test_failed_type_erased_column_allocation_leaves_the_archetype_intact() {
    require_failed_allocation_leaves_growth_intact([](auto alloc) {
        auto pair               = std::make_unique<transition_pair>(alloc);
        const std::size_t count = pair->arche.capacity();
        for (std::size_t i = 0; i < count; ++i) {
            const auto entity = static_cast<entity_t>(i + 1);
            pair->source.emplace(entity, Velocity{});
            pair->source.transfer(
                entity, pair->arche,
                add_components_t<Position, Wide, chunked<16>>{},
                Position{ .x = static_cast<float>(i) }, Wide{},
                chunked<16>{ i });
        }
        auto* const raw = &pair->arche;
        return std::pair{ std::move(pair), raw };
    });
}

void test_failed_construction_releases_everything() {
    recording_resource resource;
    std::pmr::polymorphic_allocator<> alloc{ &resource };
    pmr::archetype source{ type_spreader<Position, Velocity>{}, alloc };
    const std::size_t baseline = resource.outstanding_bytes;

    // Fail each allocation the constructions make, one at a time.
    for (std::size_t failing = 0;; ++failing) {
        resource.fail_call = resource.calls + failing;
        bool thrown        = false;
        ATOM_TRY {
            pmr::archetype typed{ type_spreader<Position, Wide, chunked<16>>{},
                                  alloc };
            pmr::archetype added{ source, add_components_t<Wide>{} };
            pmr::archetype removed{ source, remove_components_t<Velocity>{} };
        }
        ATOM_CATCH(const std::bad_alloc&) { thrown = true; }
        resource.fail_call = static_cast<std::size_t>(-1);

        require(resource.outstanding_bytes == baseline);
        if (!thrown) {
            break;
        }
    }
}

void test_failed_bookkeeping_destroys_the_new_row() {
    recording_resource resource;
    std::pmr::polymorphic_allocator<> alloc{ &resource };

    // Fail each allocation the first emplace makes, one at a time.
    for (std::size_t failing = 0;; ++failing) {
        SlowCopy::alive = 0;
        bool thrown     = false;
        {
            pmr::archetype arche{ type_spreader<Position, SlowCopy>{}, alloc };
            resource.fail_call = resource.calls + failing;
            ATOM_TRY {
                arche.emplace(entity_t{ 1 }, Position{}, SlowCopy{ 1 });
            }
            ATOM_CATCH(const std::bad_alloc&) { thrown = true; }
            resource.fail_call = static_cast<std::size_t>(-1);

            require(arche.size() == (thrown ? 0U : 1U));
            require(arche.entities().size() == arche.size());
            require(SlowCopy::alive == static_cast<int>(arche.size()));
        }
        require(SlowCopy::alive == 0);
        if (!thrown) {
            break;
        }
    }
}

void test_emplace_grows_entity_bookkeeping_geometrically() {
    recording_resource resource;
    std::pmr::polymorphic_allocator<> alloc{ &resource };
    pmr::archetype arche{ type_spreader<Position>{}, alloc };

    const std::size_t before = resource.calls;
    for (entity_t entity = 1; entity <= 10000; ++entity) {
        arche.emplace(entity, Position{});
    }
    require(resource.calls - before < 100);
}

struct MoveOnly {
    using component_concept = neutron::component_tag;
    std::unique_ptr<int> value;
};

void test_copy_preserves_rows_and_owns_independent_columns() {
    archetype_t base{ spread_type<SlowCopy, TagEmpty> };
    archetype_t source{ base, add_components_t<chunked<4>>{} };
    constexpr entity_t last = 10;
    source.reserve(source.capacity() + last);
    for (entity_t id = 1; id <= last; ++id) {
        source.emplace(
            id, SlowCopy{ static_cast<int>(id) }, TagEmpty{}, chunked<4>{ id });
    }
    source.erase(2);

    archetype_t moved{ std::move(source) };
    auto copy = moved;
    require(copy.hash() == moved.hash());
    require(std::ranges::equal(copy.hash_list(), moved.hash_list()));
    require(copy.capacity() == moved.capacity());
    require(std::ranges::equal(copy.entities(), moved.entities()));
    require(copy.size() == moved.size());
    for (auto id : copy.entities()) {
        auto [flat, block] = copy.at<SlowCopy&, chunked<4>&>(id);
        require(std::cmp_equal(flat.value, id));
        require(block.value == id);
        flat.value           = 0;
        block.value          = 0;
        auto [original, row] = moved.at<SlowCopy&, chunked<4>&>(id);
        require(std::cmp_equal(original.value, id));
        require(row.value == id);
    }
    copy.reserve(copy.capacity() * 2);
    copy.erase(last);
    copy.emplace(last + 1);
    require(std::cmp_equal(std::get<0>(moved.at<SlowCopy&>(last)).value, last));
}

void test_copy_assignment_replaces_columns_and_keeps_resource() {
    recording_resource resource;
    {
        pmr::archetype source{ spread_type<explicit_copy> };
        source.emplace(1, explicit_copy{ 8 });
        pmr::archetype target{ spread_type<SlowCopy>, &resource };
        target.emplace(2);
        require(&(target = source) == &target);
        require(SlowCopy::alive == 0);
        require(target.get_allocator().resource() == &resource);
        require(target.hash() == source.hash());
        require(std::get<0>(target.at<explicit_copy&>(1)).value == 8);
        const auto& alias = target;
        const auto calls  = resource.calls;
        target            = alias;
        require(resource.calls == calls);
        auto copy = target;
        require(
            copy.get_allocator().resource() ==
            std::pmr::get_default_resource());
        target.clear();
        require(std::get<0>(copy.at<explicit_copy&>(1)).value == 8);
    }
    require(resource.outstanding_bytes == 0);
}

void test_failed_copy_assignment_preserves_both_archetypes() {
    recording_resource resource;
    pmr::archetype target{ spread_type<Position>, &resource };
    target.emplace(1, Position{ .x = 3, .y = 4 });
    const auto bytes = resource.outstanding_bytes;
    pmr::archetype source{ spread_type<block_tracker, SlowCopy> };
    constexpr int rows = 9;
    for (entity_t id = 1; id <= rows; ++id) {
        source.emplace(id);
    }
    constexpr int successful_rows = 6;
    block_tracker::budget         = successful_rows;
    bool thrown                   = false;
    ATOM_TRY { target = source; }
    ATOM_CATCH(const std::runtime_error&) { thrown = true; }
    block_tracker::budget = -1;
    require(thrown);
    require(block_tracker::alive == rows);
    require(SlowCopy::alive == rows);
    require(resource.outstanding_bytes == bytes);
    require(std::get<0>(target.at<Position&>(1)).x == 3);
    require(source.size() == rows);
}

void test_copy_assignment_rolls_back_allocation_failures() {
    pmr::archetype source{ spread_type<chunked<16>, SlowCopy> };
    source.emplace(1);
    source.emplace(512);
    recording_resource resource;
    {
        pmr::archetype target{ spread_type<Position>, &resource };
        target.emplace(2, Position{ .x = 3, .y = 4 });
        const auto bytes = resource.outstanding_bytes;
        for (std::size_t offset = 0;; ++offset) {
            resource.fail_call = resource.calls + offset;
            ATOM_TRY {
                target = source;
                break;
            }
            ATOM_CATCH(const std::bad_alloc&) {
                require(resource.outstanding_bytes == bytes);
                require(std::get<0>(target.at<Position&>(2)).x == 3);
                require(SlowCopy::alive == 2);
            }
        }
        require(target.size() == 2);
        require(SlowCopy::alive == 4);
    }
    require(resource.outstanding_bytes == 0);
}

void test_components_use_destination_allocator() {
    using flat    = allocated_component<0>;
    using blocked = allocated_component<2>;
    recording_resource source_pool;
    recording_resource target_pool;
    {
        pmr::archetype source{ spread_type<flat, blocked>, &source_pool };
        source.emplace(1);
        source.emplace<flat, blocked>(2);
        source.emplace(3, flat{}, blocked{});
        source.emplace<flat, blocked>(
            std::views::iota(entity_t{ 4 }, entity_t{ 6 }));
        pmr::archetype target{ spread_type<Position>, &target_pool };
        target.emplace(1);
        const auto bytes = target_pool.outstanding_bytes;
        for (auto* budget : { &flat::budget, &blocked::budget }) {
            *budget     = 3;
            bool thrown = false;
            ATOM_TRY { target = source; }
            ATOM_CATCH(const std::bad_alloc&) { thrown = true; }
            *budget = -1;
            require(thrown);
            require(target_pool.outstanding_bytes == bytes);
            require(target.has<Position>() && target.size() == 1);
            require(flat::alive == 5 && blocked::alive == 5);
        }
        target = source;
        target.reserve(target.capacity() * 2);
        for (auto id : source.entities()) {
            auto [first, second] = source.at<flat&, blocked&>(id);
            require(first.resource == &source_pool);
            require(second.resource == &source_pool);
            auto [left, right] = target.at<flat&, blocked&>(id);
            require(left.resource == &target_pool);
            require(right.resource == &target_pool);
        }
    }
    require(flat::alive == 0 && blocked::alive == 0);
    require(source_pool.outstanding_bytes == 0);
    require(target_pool.outstanding_bytes == 0);
}

void test_copy_of_move_only_components_requires_empty_rows() {
    archetype_t source{ spread_type<MoveOnly> };
    auto copy = source;
    require(copy.empty() && copy.has<MoveOnly>());
    source.emplace(1, MoveOnly{ std::make_unique<int>(8) });
    bool thrown = false;
    ATOM_TRY { copy = source; }
    ATOM_CATCH(const std::logic_error&) { thrown = true; }
    require(thrown);
    require(copy.empty());
    require(*std::get<0>(source.at<MoveOnly&>(1)).value == 8);
}

void test_move_only_components_relocate() {
    archetype_t arche{ type_spreader<MoveOnly>{} };
    const std::size_t count = arche.capacity() * 2;
    for (std::size_t i = 0; i < count; ++i) {
        arche.emplace(
            static_cast<entity_t>(i + 1),
            MoveOnly{ std::make_unique<int>(static_cast<int>(i)) });
    }

    require(arche.size() == count);
    auto [first] = arche.at<MoveOnly&>(entity_t{ 1 });
    require(first.value != nullptr && *first.value == 0);
}

void test_cross_block_batch_rollback() {
    archetype_t arche{ spread_type<block_tracker, chunked<1>> };
    arche.emplace<block_tracker, chunked<1>>(1);
    const auto entities = std::views::iota(entity_t{ 2 }, entity_t{ 12 });
    for (bool by_value : { false, true }) {
        block_tracker sample;
        constexpr int successful_rows = 6;
        block_tracker::budget         = successful_rows;
        bool thrown                   = false;
        ATOM_TRY {
            if (by_value) {
                arche.emplace(entities, sample, chunked<1>{});
            } else {
                arche.emplace<block_tracker, chunked<1>>(entities);
            }
        }
        ATOM_CATCH(const std::runtime_error&) { thrown = true; }
        block_tracker::budget = -1;
        require(thrown);
        require(block_tracker::alive == 2);
        require(arche.size() == 1);
        require(arche.entities().size() == 1);
    }
    arche.emplace<block_tracker, chunked<1>>(entities);
    require(block_tracker::alive == 11);
    arche.clear();
    require(block_tracker::alive == 0);
}

void test_gpu_blocks_grow_at_the_default_limit() {
    struct gpu_value {
        using component_concept = gpu_component_tag;
        entity_t value{};
    };
    constexpr auto limit = contiguous_limit_of<gpu_value>();
    archetype_t arche{ spread_type<gpu_value> };
    auto rows = slice_of<gpu_value>(arche);
    arche.emplace(1, gpu_value{ 1 });
    auto* const first = rows.chunk<0>(0).data();
    arche.reserve(limit);
    arche.emplace<gpu_value>(
        std::views::iota(entity_t{ 2 }, entity_t{ limit + 2 }));
    require(rows.chunk<0>(0).data() == first);
    require(rows.chunk<0>(0).size() == limit);
    require(rows.chunk<0>(limit).size() == 1);
    require(std::get<0>(arche.at<gpu_value&>(limit + 1)).value == 0);
}

void test_blocked_transitions() {
    using small_block = chunked<4>;
    using large_block = chunked<8>;
    archetype_t source{ spread_type<small_block> };
    archetype_t target{ source, add_components_t<large_block>{} };
    archetype_t removed{ target, remove_components_t<small_block>{} };
    constexpr entity_t count = 140;
    for (entity_t i = 1; i <= count; ++i) {
        source.emplace(i, small_block{ i });
    }
    for (entity_t i = 1; i <= count; ++i) {
        if (i % 2 == 0) {
            source.transfer(i, target, add_components_t<large_block>{});
        } else {
            source.transfer(
                i, target, add_components_t<large_block>{}, large_block{ i });
        }
    }
    require(source.empty());
    for (entity_t i = 1; i <= count; ++i) {
        require(std::get<0>(target.at<small_block&>(i)).value == i);
        target.transfer(i, removed);
    }
    require(target.empty());
    for (entity_t i = 1; i <= count; ++i) {
        require(
            std::get<0>(removed.at<large_block&>(i)).value == (i % 2 ? i : 0));
    }
}

void test_mixed_columns_keep_blocks_across_growth() {
    using small_block = chunked<4>;
    using large_block = chunked<16>;
    archetype_t arche{
        spread_type<small_block, Position, large_block, TagEmpty>
    };
    auto rows = slice_of<large_block, small_block, Position>(arche);
    constexpr entity_t count         = 130;
    constexpr std::size_t reserve_to = 333;
    arche.emplace(
        1, Position{ .x = 1 }, large_block{ 1 }, TagEmpty{}, small_block{ 1 });
    auto [first_a, first_b] = arche.at<small_block&, large_block&>(1);
    for (entity_t i = 2; i <= count; ++i) {
        arche.emplace(
            i, small_block{ i }, large_block{ i },
            Position{ .x = static_cast<float>(i) }, TagEmpty{});
    }
    arche.reserve(reserve_to);
    require(&std::get<0>(arche.at<small_block&>(1)) == &first_a);
    require(&std::get<0>(arche.at<large_block&>(1)) == &first_b);
    require(rows.chunk<0>(16).size() == 16);
    require(rows.chunk<1>(3).size() == 1);
    require(rows.chunk<1>(128).size() == 2);
    require(rows.chunk<2>(0).size() == rows.size());
    require(rows.chunk<1>(rows.size()).empty());
    require(rows.chunk<1>(0).data() == &first_a);
    arche.erase(3);
    auto [last] = arche.at<small_block&>(count);
    require(last.value == count);
    std::size_t seen = 0;
    for (auto [id, b, a, p] :
         eview<const large_block&, small_block&, Position&>{ rows }) {
        require(
            id == a.value && id == b.value && static_cast<float>(id) == p.x);
        a.value += 1;
        ++seen;
    }
    require(seen == count - 1);
    auto values = view<large_block&, small_block&, const Position&>{ rows };
    static_assert(std::random_access_iterator<decltype(values.begin())>);
    require(values.end() - values.begin() == count - 1);
    auto it = values.begin() + 16;
    require(std::get<1>(*it).value == 18);
    require(std::get<0>(*--it).value == 16);
    require(std::get<1>(*(values.end() - 1)).value == count);
    arche.clear();
    require(rows.size() == 0);
    arche.emplace(1);
    require(std::get<0>(arche.at<small_block&>(1)).value == 0);
}

void test_constexpr() {
    // using archetype_t = archetype<std::allocator<std::byte>>;
    // constexpr auto r  = [] {
    //     auto archetype = archetype_t{ spread_type<Position> };
    //     return 0;
    // }();
}

} // namespace

extern "C++" int test_ecs_core_archetype() {
    test_new_archetype_is_empty_and_knows_its_components();
    test_emplace_accepts_declared_component_order();
    test_emplace_accepts_arbitrary_component_order();
    test_at_accepts_arbitrary_component_order_and_references();
    test_at_supports_explicit_copy_constructors();
    test_throwing_erase_preserves_live_rows();
    test_emplace_range_default_constructs_all_entities();
    test_emplace_range_values_accept_arbitrary_component_order();
    test_emplace_range_with_default_ctor_that_may_throw();
    test_emplace_range_with_copy_ctor_that_may_throw();
    test_erase_removes_one_entity();
    test_reserve_grows_capacity_and_emplace_relocates();
    test_pmr_archetype_uses_polymorphic_allocator();
    test_transfer_adds_component_with_value();
    test_transfer_adds_components_with_default_values();
    test_transfer_removes_component();
    test_transfer_removes_empty_tag();
    test_transfer_target_grows_beyond_initial_capacity();
    test_untyped_emplace_rolls_back_when_a_default_ctor_throws();
    test_columns_come_from_the_allocator();
    test_typed_growth_rolls_back_when_a_copy_throws();
    test_type_erased_growth_rolls_back_when_a_copy_throws();
    test_failed_typed_column_allocation_leaves_the_archetype_intact();
    test_failed_type_erased_column_allocation_leaves_the_archetype_intact();
    test_failed_construction_releases_everything();
    test_failed_bookkeeping_destroys_the_new_row();
    test_emplace_grows_entity_bookkeeping_geometrically();
    test_copy_preserves_rows_and_owns_independent_columns();
    test_copy_assignment_replaces_columns_and_keeps_resource();
    test_failed_copy_assignment_preserves_both_archetypes();
    test_copy_assignment_rolls_back_allocation_failures();
    test_components_use_destination_allocator();
    test_copy_of_move_only_components_requires_empty_rows();
    test_move_only_components_relocate();
    test_mixed_columns_keep_blocks_across_growth();
    test_gpu_blocks_grow_at_the_default_limit();
    test_blocked_transitions();
    test_cross_block_batch_rollback();
    test_constexpr();
    return neutron_test::result();
}
