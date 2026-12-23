// With modules, an implementation unit of neutron that imports std, see
// `internal_tests`.
#include "neutron/detail/utility/macros.hpp"
#ifndef ATOM_USES_MODULES
    #include <array>
    #include <cstddef>
    #include <stdexcept>
    #include <neutron/ecs.hpp>
    #include "neutron/detail/ecs/core/world_accessor.hpp"
#endif
#include "require.hpp"

using namespace neutron;

auto entity_archetype(auto& world, entity_t entity) {
    return world_accessor::entities(world)[static_cast<std::size_t>(entity)]
        .second;
}

template <typename... Filters>
using manual_querior = basic_querior<std::allocator<std::byte>, Filters...>;

struct Position {
    using component_concept = neutron::component_tag;
    float x{ 0 };
    float y{ 0 };
};

struct Velocity {
    using component_concept = neutron::component_tag;
    float x{ 0 };
    float y{ 0 };
};

struct Tag {
    using component_concept = neutron::component_tag;
};

struct ThrowOnDefault {
    using component_concept = neutron::component_tag;

    int value{ 0 };

    ThrowOnDefault() { throw std::runtime_error("default failed"); }
    ThrowOnDefault(const ThrowOnDefault&)                        = default;
    ThrowOnDefault(ThrowOnDefault&&) noexcept                    = default;
    auto operator=(const ThrowOnDefault&) -> ThrowOnDefault&     = default;
    auto operator=(ThrowOnDefault&&) noexcept -> ThrowOnDefault& = default;
};

struct RetryComponent {
    using component_concept = neutron::component_tag;
    static inline bool fail = false;
    int value{ 42 };

    RetryComponent() {
        if (fail) {
            throw std::runtime_error("construction failed");
        }
    }

    RetryComponent(const RetryComponent& other) : RetryComponent() {
        value = other.value;
    }
    RetryComponent(RetryComponent&&) noexcept            = default;
    RetryComponent& operator=(RetryComponent&&) noexcept = default;
};

void require_position_only(
    auto& world, float x, float y, std::size_t expected_count = 1) {
    manual_querior<with<Position&>> querior{ world };
    query<with<Position&>> qry{ querior };

    std::size_t count = 0;
    for (auto [position] : qry.get()) {
        require(position.x == x);
        require(position.y == y);
        ++count;
    }
    require(count == expected_count);
}

void require_position_velocity(
    auto& world, float px, float py, float vx, float vy,
    std::size_t expected_count = 1) {
    manual_querior<with<Position&, Velocity&>> querior{ world };
    query<with<Position&, Velocity&>> qry{ querior };

    std::size_t count = 0;
    for (auto [position, velocity] : qry.get()) {
        require(position.x == px);
        require(position.y == py);
        require(velocity.x == vx);
        require(velocity.y == vy);
        ++count;
    }
    require(count == expected_count);
}

void require_entity_has_no_archetype(auto& world, entity_t entity) {
    const auto index = static_cast<std::size_t>(entity);
    auto& entities   = world_accessor::entities(world);
    require(index < entities.size());
    require(entities[index].first == entity);
    require(entities[index].second == nullptr);
}

void test_add_components_with_values() {
    basic_world<world_descriptor_t<>> world;
    const auto entity = world.spawn(Position{ 1, 2 }, Tag{});

    world.add_components(entity, Velocity{ 3, 4 });

    auto* archetype = entity_archetype(world, entity);
    require(archetype->template has<Position, Velocity, Tag>());
    require_position_velocity(world, 1, 2, 3, 4);
}

void test_remove_components_one_kind_at_a_time() {
    basic_world<world_descriptor_t<>> world;
    const auto entity = world.spawn(Position{ 1, 2 }, Velocity{ 3, 4 }, Tag{});

    world.remove_components<Tag>(entity);

    auto* archetype = entity_archetype(world, entity);
    require(archetype->template has<Position>());
    require(archetype->template has<Velocity>());
    require_false(archetype->template has<Tag>());
    require_position_velocity(world, 1, 2, 3, 4);

    world.remove_components<Position>(entity);

    archetype = entity_archetype(world, entity);
    require_false(archetype->template has<Position>());
    require(archetype->template has<Velocity>());

    manual_querior<with<Velocity&>> querior{ world };
    query<with<Velocity&>> qry{ querior };
    std::size_t count = 0;
    for (auto [velocity] : qry.get()) {
        require(velocity.x == 3);
        require(velocity.y == 4);
        ++count;
    }
    require(count == 1);

    world.remove_components<Velocity>(entity);
    require_entity_has_no_archetype(world, entity);
}

void test_add_components_without_values() {
    basic_world<world_descriptor_t<>> world;
    const auto entity = world.spawn(Position{ 2, 3 });

    world.add_components<Velocity, Tag>(entity);

    auto* archetype = entity_archetype(world, entity);
    require(archetype->template has<Position, Velocity, Tag>());
    require_position_velocity(world, 2, 3, 0, 0);

    world.remove_components<Velocity, Tag>(entity);

    archetype = entity_archetype(world, entity);
    require(archetype->template has<Position>());
    require_false(archetype->template has<Velocity>());
    require_false(archetype->template has<Tag>());
    require_position_only(world, 2, 3);
}

void test_add_components_overlap_is_noop() {
    basic_world<world_descriptor_t<>> world;
    const auto entity = world.spawn(Position{ 5, 6 });

    world.add_components(entity, Position{ 9, 9 }, Velocity{ 7, 8 });
    world.add_components<Position, Tag>(entity);

    auto* archetype = entity_archetype(world, entity);
    require(archetype->template has<Position, Velocity, Tag>());
    require_position_velocity(world, 5, 6, 7, 8);
}

void test_remove_missing_components_is_noop() {
    basic_world<world_descriptor_t<>> world;
    const auto entity = world.spawn(Position{ 5, 6 }, Velocity{ 7, 8 }, Tag{});

    world.remove_components<Tag>(entity);
    world.remove_components<Tag>(entity);

    auto* archetype = entity_archetype(world, entity);
    require(archetype->template has<Position, Velocity>());
    require_false(archetype->template has<Tag>());
    require_position_velocity(world, 5, 6, 7, 8);
}

void test_remove_after_add_noop_uses_distinct_transition_cache() {
    basic_world<world_descriptor_t<>> world;
    const auto entity = world.spawn(Position{ 1, 2 }, Tag{});

    world.add_components<Tag>(entity);
    world.remove_components<Tag>(entity);

    auto* archetype = entity_archetype(world, entity);
    require(archetype->template has<Position>());
    require_false(archetype->template has<Tag>());
    require_position_only(world, 1, 2);
}

void test_add_after_remove_noop_uses_distinct_transition_cache() {
    basic_world<world_descriptor_t<>> world;
    const auto entity = world.spawn(Position{ 3, 4 });

    world.remove_components<Tag>(entity);
    world.add_components<Tag>(entity);

    auto* archetype = entity_archetype(world, entity);
    require(archetype->template has<Position, Tag>());
    require_position_only(world, 3, 4);
}

void test_command_buffer_adds_components_to_future_entity() {
    basic_world<world_descriptor_t<>> world;
    command_block_pool<std::allocator<std::byte>> pool;
    command_buffer<> buffer{ &pool };

    const auto future = buffer.spawn(Position{ 10, 11 });
    buffer.add_components(future, Velocity{ 12, 13 });
    buffer.add_components<Tag>(future);
    buffer.apply(world);

    auto& entities        = world_accessor::entities(world);
    auto* const archetype = entities[1].second;
    require(archetype->template has<Position, Velocity, Tag>());
    require_position_velocity(world, 10, 11, 12, 13);
}

void test_command_buffer_removes_components_from_future_entity() {
    basic_world<world_descriptor_t<>> world;
    command_block_pool<std::allocator<std::byte>> pool;
    command_buffer<> buffer{ &pool };

    const auto future = buffer.spawn(Position{ 20, 21 }, Velocity{ 22, 23 });
    buffer.remove_components<Velocity>(future);
    buffer.apply(world);

    auto& entities        = world_accessor::entities(world);
    auto* const archetype = entities[1].second;
    require(archetype->template has<Position>());
    require_false(archetype->template has<Velocity>());
    require_position_only(world, 20, 21);
}

void test_spawn_n_without_components() {
    basic_world<world_descriptor_t<>> world;
    auto entities = world.spawn_n(4);

    require(entities.size() == 4);

    entity_t expected = 1;
    std::size_t count = 0;
    for (entity_t entity : entities) {
        require(entity == expected++);
        require(world.is_alive(entity));
        require_entity_has_no_archetype(world, entity);
        ++count;
    }
    require(count == 4);
}

void test_spawn_n_with_default_components() {
    basic_world<world_descriptor_t<>> world;
    auto entities = world.template spawn_n<Position, Velocity, Tag>(3);

    require(entities.size() == 3);

    auto iter             = entities.begin();
    auto* const archetype = entity_archetype(world, *iter);
    require(archetype->template has<Position, Velocity, Tag>());

    std::size_t count = 0;
    for (entity_t entity : entities) {
        require(entity_archetype(world, entity) == archetype);
        require(world.is_alive(entity));
        ++count;
    }
    require(count == 3);
    require_position_velocity(world, 0, 0, 0, 0, 3);
}

void test_spawn_n_with_component_values() {
    basic_world<world_descriptor_t<>> world;
    auto entities =
        world.spawn_n(2, Position{ 7, 8 }, Velocity{ 9, 10 }, Tag{});

    require(entities.size() == 2);

    auto iter             = entities.begin();
    auto* const archetype = entity_archetype(world, *iter);
    require(archetype->template has<Position, Velocity, Tag>());

    std::size_t count = 0;
    for (entity_t entity : entities) {
        require(entity_archetype(world, entity) == archetype);
        require(world.is_alive(entity));
        ++count;
    }
    require(count == 2);
    require_position_velocity(world, 7, 8, 9, 10, 2);
}

void test_spawn_n_rolls_back_archetype_slots_on_exception() {
    basic_world<world_descriptor_t<>> world;
    auto entities = world.spawn_n(3);

    bool threw = false;
    try {
        world.template spawn_n<ThrowOnDefault>(3);
    } catch (const std::runtime_error&) {
        threw = true;
    }

    require(threw);

    for (entity_t entity : entities) {
        require_entity_has_no_archetype(world, entity);
    }

    auto& slots = world_accessor::entities(world);
    for (std::size_t index = 1; index < slots.size(); ++index) {
        require(slots[index].second == nullptr);
    }
}

void test_failed_archetype_creation_updates_cached_queries() {
    using query_type = query<with<const RetryComponent&>>;
    auto check       = [](auto spawn, std::size_t expected) {
        basic_world<world_descriptor_t<>> world;
        query_type::cached_querior_type querior{ world };
        RetryComponent::fail = true;
        bool thrown          = false;
        ATOM_TRY { spawn(world); }
        ATOM_CATCH(const std::runtime_error&) { thrown = true; }
        require(thrown);
        querior.sync(world);

        RetryComponent::fail = false;
        spawn(world);
        querior.sync(world);
        std::size_t seen = 0;
        for (auto [entity, component] :
             query_type{ querior }.get_with_entity()) {
            require(world.is_alive(entity));
            require(component.value == 42);
            ++seen;
        }
        require(seen == expected);
    };
    const RetryComponent value;
    check(
        [](auto& world) {
            world.template spawn<RetryComponent>();
        },
        1);
    check(
        [](auto& world) {
            world.template spawn_n<RetryComponent>(3);
        },
        3);
    check(
        [&](auto& world) {
            world.spawn(value);
        },
        1);
    check(
        [&](auto& world) {
            world.spawn_n(3, value);
        },
        3);
}

void test_kill_range_kills_every_entity() {
    basic_world<world_descriptor_t<>> world;
    auto entities = world.spawn_n(3, Position{ 1, 2 }, Velocity{ 3, 4 }, Tag{});

    world.kill(entities);

    for (entity_t entity : entities) {
        require_false(world.is_alive(entity));
    }
}

void test_spawn_n_mixed_reuse_and_append() {
    basic_world<world_descriptor_t<>> world;
    auto initial = world.spawn_n(4);

    std::array<entity_t, 2> released{};
    auto initial_iter = initial.begin();
    released[0]       = *initial_iter++;
    released[1]       = *initial_iter++;

    world.kill(released);
    require_false(world.is_alive(released[0]));
    require_false(world.is_alive(released[1]));

    auto next = world.spawn_n(4);
    require(next.size() == 4);

    auto iter                = next.begin();
    const auto reused_first  = *iter++;
    const auto reused_second = *iter++;
    const auto fresh_first   = *iter++;
    const auto fresh_second  = *iter++;

    require(
        static_cast<index_t>(reused_first) ==
        static_cast<index_t>(released[1]));
    require(
        static_cast<index_t>(reused_second) ==
        static_cast<index_t>(released[0]));
    require(reused_first != released[1]);
    require(reused_second != released[0]);
    require(fresh_first == 5);
    require(fresh_second == 6);
}

void test_is_alive_tracks_generation() {
    basic_world<world_descriptor_t<>> world;

    const auto entity = world.spawn(Position{ 1, 2 });
    require(world.is_alive(entity));

    world.kill(entity);
    require_false(world.is_alive(entity));

    const auto recycled = world.spawn();
    require(world.is_alive(recycled));
    require_false(world.is_alive(entity));
    require(static_cast<index_t>(recycled) == static_cast<index_t>(entity));
    require(recycled != entity);
}

void test_add_components_to_many_entities_keeps_their_values() {
    basic_world<world_descriptor_t<>> world;
    // More than an archetype's initial capacity, so the {Position, Velocity}
    // archetype created by the transition has to grow.
    constexpr std::size_t count = 200;
    std::array<entity_t, count> entities{};
    for (std::size_t i = 0; i < count; ++i) {
        entities[i] = world.spawn(Position{ float(i), 0 });
    }

    for (std::size_t i = 0; i < count; ++i) {
        world.add_components(entities[i], Velocity{ float(2 * i), 0 });
    }

    manual_querior<with<Position&, Velocity&>> querior{ world };
    query<with<Position&, Velocity&>> qry{ querior };
    std::size_t matched = 0;
    for (auto [position, velocity] : qry.get()) {
        matched += velocity.x == 2 * position.x ? 1 : 0;
    }
    require(matched == count);
}

void test_without_filter_excludes_archetypes() {
    basic_world<world_descriptor_t<>> world;
    world.spawn(Position{ 1, 0 });
    world.spawn(Position{ 2, 0 }, Velocity{});
    world.spawn(Position{ 3, 0 }, Tag{});

    manual_querior<with<Position&>, without<Velocity>> querior{ world };
    query<with<Position&>, without<Velocity>> qry{ querior };
    float sum = 0;
    for (auto [position] : qry.get()) {
        sum += position.x;
    }
    require(sum == 4);
}

extern "C++" int test_ecs_core_world_base() {
    test_add_components_to_many_entities_keeps_their_values();
    test_without_filter_excludes_archetypes();
    test_add_components_with_values();
    test_remove_components_one_kind_at_a_time();
    test_add_components_without_values();
    test_add_components_overlap_is_noop();
    test_remove_missing_components_is_noop();
    test_remove_after_add_noop_uses_distinct_transition_cache();
    test_add_after_remove_noop_uses_distinct_transition_cache();
    test_command_buffer_adds_components_to_future_entity();
    test_command_buffer_removes_components_from_future_entity();
    test_spawn_n_without_components();
    test_spawn_n_with_default_components();
    test_spawn_n_with_component_values();
    test_spawn_n_rolls_back_archetype_slots_on_exception();
    test_failed_archetype_creation_updates_cached_queries();
    test_kill_range_kills_every_entity();
    test_spawn_n_mixed_reuse_and_append();
    test_is_alive_tracks_generation();
    return neutron_test::result();
}
