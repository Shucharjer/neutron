#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <concepts>
    #include <cstddef>
    #include <ranges>
    #include <span>
    #include <tuple>
    #include <utility>
    #include <neutron/ecs.hpp>
    #include <neutron/metafn.hpp>
#endif
#include "require.hpp"

using namespace neutron;

// Not in the global namespace, where `shutdown` clashes with the winsock
// function declared by <windows.h>.
namespace {
using enum stage;
} // namespace

template <>
inline constexpr bool ::neutron::as_component<int> = true;

using read_query  = query<with<const int&>>;
using write_query = query<with<int&>>;
static_assert(
    std::same_as<
        decltype(std::declval<read_query::slice_t>().template chunk<0>(0)),
        std::span<const int>>);
static_assert(
    std::same_as<
        decltype(std::declval<write_query::slice_t>().template chunk<0>(0)),
        std::span<int>>);
static_assert(sizeof(read_query::slice_t) == sizeof(slice<int>));
static_assert(
    sizeof(query<with<const int&>, changed<int>>) == 2 * sizeof(void*));
static_assert(
    sizeof(view<const int&>) == sizeof(void*) + sizeof(std::ptrdiff_t));
static_assert(
    sizeof(eview<const int&>) == (2 * sizeof(void*)) + sizeof(std::ptrdiff_t));

template <std::size_t Limit>
struct gpu_column {
    using component_concept = gpu_component_tag;
    int value{};
};

template <std::size_t Limit>
struct neutron::contiguous_limit<gpu_column<Limit>> {
    static constexpr auto value = Limit;
};

void test_query_buffers() {
    using input        = gpu_column<4>;
    using output       = gpu_column<2>;
    using query_type   = query<with<const input&, output&, int>>;
    using buffers_type = std::tuple<
        std::span<const input>, std::span<output>, std::span<const int>>;
    basic_world<world_descriptor_t<>> world;
    constexpr int count  = 7;
    constexpr int offset = 10;
    for (int i = 0; i < count; ++i) {
        world.spawn(input{ i }, output{}, i + offset);
    }

    query_type::manual_querior_type querior{ world };
    auto slices = query_type{ querior }.slices();
    static_assert(
        std::same_as<
            std::ranges::range_value_t<decltype(slices.base())>, std::size_t>);
    static_assert(std::same_as<
                  std::ranges::range_value_t<
                      decltype(query_type{ querior }.get().base().base())>,
                  std::size_t>);
    require_or_return(slices.size() == 1, );
    const auto rows = slices.front();
    static_assert(
        !std::constructible_from<view<input&, output&, int&>, decltype(rows)>);
    static_assert(std::same_as<decltype(rows.buffers()), buffers_type>);
    static_assert(
        std::same_as<decltype(rows.entities()), std::span<const entity_t>>);
    require(rows.size() == count);
    require(rows.chunk<0>().size() == 4);
    require(rows.chunk<1>().size() == 2);
    require(rows.chunk<2>().size() == count);
    require(std::get<0>(rows.buffers(1)).size() == 1);
    require(std::get<1>(rows.buffers(count)).empty());
    require(std::get<2>(rows.buffers(count + 1)).empty());

    for (std::size_t row = 0; row < rows.size();) {
        auto [src, dst, flat] = rows.buffers(row);
        require_or_return(src.size() == (row == count - 1 ? 1U : 2U), );
        require(dst.size_bytes() == src.size() * sizeof(output));
        require(flat.size() == src.size());
        for (std::size_t i = 0; i < src.size(); ++i) {
            require(src[i].value == static_cast<int>(row + i));
            dst[i].value = src[i].value + flat[i];
        }
        row += src.size();
    }

    std::size_t row = 0;
    for (auto [entity, src, dst, flat] :
         query_type{ querior }.get_with_entity()) {
        require(entity == rows.entities()[row]);
        require(&src == rows.chunk<0>(row).data());
        require(&dst == rows.chunk<1>(row).data());
        require(dst.value == (2 * static_cast<int>(row)) + offset);
        ++row;
    }
    require(row == count);
    world.clear();
    require(rows.size() == 0);
    require(std::get<0>(rows.buffers()).empty());
}

void test_changed_filter_reports_each_row_once() {
    struct position {
        using component_concept = component_tag;
        int value{};
    };
    struct untouched {
        using component_concept = component_tag;
        int value{};
    };
    using query_type = query<with<position&>, changed<position>>;

    basic_world<world_descriptor_t<>> world;
    const auto first_entity = world.spawn(position{ 1 }, untouched{});
    world.spawn(position{ 2 }, untouched{});

    query_type::manual_querior_type querior{ world };
    query_type qry{ querior };
    std::size_t first = 0;
    for (auto [value] : qry.get()) {
        ++first;
        value.value += 10;
    }
    require(first == 2);
    auto& archetype = world_accessor::archetypes(world).begin()->second;
    require(!archetype.changed(hash_of<untouched>(), first_entity));

    std::size_t second = 0;
    for (auto [value] : qry.get()) {
        static_cast<void>(value);
        ++second;
    }
    require(second == 0);

    world.spawn(position{ 3 }, untouched{});
    std::size_t third = 0;
    for (auto [value] : qry.get()) {
        require(value.value == 3);
        ++third;
    }
    require(third == 1);
}

void test_changed_filter_uses_gpu_chunks() {
    using component  = gpu_column<4>;
    using query_type = query<with<component&>, changed<component>>;

    basic_world<world_descriptor_t<>> world;
    const auto first = world.spawn(component{ 0 });
    world.spawn(component{ 1 });
    world.spawn(component{ 2 });
    world.spawn(component{ 3 });
    world.spawn(component{ 4 });

    query_type::manual_querior_type querior{ world };
    query_type qry{ querior };
    for (auto [value] : qry.get()) {
        static_cast<void>(value);
    }

    auto& archetypes = world_accessor::archetypes(world);
    auto& archetype  = archetypes.begin()->second;
    archetype.mark_changed(hash_of<component>(), first);

    std::size_t count = 0;
    for (auto [value] : qry.get()) {
        static_cast<void>(value);
        ++count;
    }
    require(count == 4);
}

struct blocked_cpu {
    using component_concept = component_tag;
    int value{};
};

template <>
struct neutron::contiguous_limit<blocked_cpu> {
    static constexpr auto value = 4;
};

void test_changed_buffers() {
    using gpu    = gpu_column<4>;
    using upload = query<
        with<const gpu&, const blocked_cpu&>, changed<gpu>,
        changed<const gpu&>>;
    using cpu = query<with<const blocked_cpu&>, changed<blocked_cpu>>;
    basic_world<world_descriptor_t<>> world;
    for (int index = 0; index < 10; ++index) {
        world.spawn(gpu{ index }, blocked_cpu{ index });
    }
    upload::manual_querior_type chunks{ world };
    cpu::manual_querior_type rows{ world };
    require(std::ranges::distance(upload{ chunks }.chunks()) == 3);
    require(std::ranges::distance(cpu{ rows }.entities()) == 10);
    auto& storage = world_accessor::archetypes(world).begin()->second;
    storage.mark_changed_at(hash_of<gpu>(), 6);
    storage.mark_changed_at(hash_of<gpu>(), 7);
    storage.mark_changed_at(hash_of<gpu>(), 9);
    storage.mark_changed_at(hash_of<blocked_cpu>(), 6);
    auto pending     = upload{ chunks }.chunks();
    std::size_t next = 4;
    for (auto [offset, buffers] : pending) {
        auto [positions, values] = buffers;
        static_assert(std::same_as<decltype(positions), std::span<const gpu>>);
        require(offset == next);
        require(positions.size() == (offset == 4 ? 4U : 2U));
        require(
            positions.data() == slice_of<gpu>(storage).chunk<0>(offset).data());
        require(values.size() == positions.size());
        next += positions.size();
    }
    require(next == 10);
    require(std::ranges::distance(upload{ chunks }.get()) == 0);
    require(std::ranges::distance(cpu{ rows }.get_with_entity()) == 1);
    storage.reserve(128);
    world.spawn(gpu{ 10 }, blocked_cpu{ 10 });
    require(std::ranges::distance(upload{ chunks }.get()) == 3);
    require(std::ranges::distance(cpu{ rows }.get()) == 1);
}

struct visible {
    static inline bool enabled = false;
    [[nodiscard]] bool fetch(const auto&, entity_t) const noexcept {
        return enabled;
    }
};

void test_delayed_visibility() {
    using filtered = query<with<const int&>, changed<int>, visible>;
    basic_world<world_descriptor_t<>> world;
    world.spawn(1);
    filtered::manual_querior_type cache{ world };
    visible::enabled = false;
    require(std::ranges::distance(filtered{ cache }.entities()) == 0);
    visible::enabled = true;
    require(std::ranges::distance(filtered{ cache }.entities()) == 1);
    require(std::ranges::distance(filtered{ cache }.entities()) == 0);
    world.spawn(2, gpu_column<4>{});
    read_query::manual_querior_type full{ world };
    require(std::ranges::distance(read_query{ full }.chunks()) == 2);
    const void* previous = nullptr;
    for (auto [owner, offset, buffers] : read_query{ full }.chunks<true>()) {
        require(owner != previous);
        require(offset == 0);
        previous = owner;
    }
    filtered::manual_querior_type refreshed{ world };
    require(std::ranges::distance(filtered{ refreshed }.chunks()) == 1);
}

void test_write_propagation() {
    using input     = gpu_column<4>;
    using transform = query<with<const input&, int&>, changed<input>>;
    using consumer  = query<with<const int&>, changed<int>>;
    basic_world<world_descriptor_t<>> world;
    for (int index = 0; index < 6; ++index) {
        world.spawn(input{ index }, index);
    }
    consumer::manual_querior_type downstream{ world };
    transform::manual_querior_type upstream{ world };
    write_query::manual_querior_type writer{ world };
    auto count = [&] {
        return std::ranges::distance(consumer{ downstream }.entities());
    };
    auto& storage = world_accessor::archetypes(world).begin()->second;
    auto deferred = consumer{ downstream }.entities();
    static_cast<void>(deferred.begin());
    require(count() == 6);
    auto unused = write_query{ writer }.get();
    static_cast<void>(unused);
    require(count() == 0);
    for (auto [output] : write_query{ writer }.get()) {
        ++output;
        break;
    }
    require(count() == 1);
    for (auto [source, output] : transform{ upstream }.get()) {
        output = source.value;
    }
    require(count() == 6);
    storage.mark_changed_at(hash_of<input>(), 2);
    for (auto [entity, source, output] :
         transform{ upstream }.get_with_entity()) {
        output = source.value;
    }
    require(count() == 4);
    storage.mark_changed_at(hash_of<input>(), 5);
    for (auto [offset, columns] : transform{ upstream }.chunks()) {
        ++std::get<1>(columns).front();
    }
    require(count() == 2);
    storage.mark_changed_at(hash_of<input>(), 2);
    for (auto row : transform{ upstream }.get()) {
        static_cast<void>(row);
        break;
    }
    require(count() == 1);
    require(std::ranges::distance(transform{ upstream }.entities()) == 3);
    require(count() == 0);
}

void test_gpu_writer_split_across_buffers() {
    using source   = gpu_column<4>;
    using smaller  = gpu_column<2>;
    using writer   = query<with<source&, const smaller&>, changed<source>>;
    using observer = query<with<const source&>, changed<source>>;
    basic_world<world_descriptor_t<>> world;
    for (int index = 0; index < 4; ++index) {
        world.spawn(source{ index }, smaller{});
    }
    writer::manual_querior_type writes{ world };
    observer::manual_querior_type reads{ world };
    require(std::ranges::distance(observer{ reads }.chunks()) == 1);
    for (auto [row, buffers] : writer{ writes }.chunks()) {
        ++std::get<0>(buffers).front().value;
    }
    require(std::ranges::distance(writer{ writes }.chunks()) == 0);
    require(std::ranges::distance(observer{ reads }.chunks()) == 1);
}

void test_single_gpu_swap_erase() {
    using single = gpu_column<1>;
    using upload = query<with<const single&>, changed<single>>;
    basic_world<world_descriptor_t<>> world;
    const auto first = world.spawn(single{ 1 });
    world.spawn(single{ 2 });
    upload::manual_querior_type cache{ world };
    require(std::ranges::distance(upload{ cache }.chunks()) == 2);
    world.kill(first);
    require(std::ranges::distance(upload{ cache }.chunks()) == 1);
}

void test_changed_filters_observe_independently() {
    struct first {
        using component_concept = component_tag;
        int value{};
    };
    struct second {
        using component_concept = component_tag;
        int value{};
    };
    using combined_query = query<with<first&, second&>, changed<first, second>>;
    using second_query   = query<with<second&>, changed<second>>;

    basic_world<world_descriptor_t<>> world;
    const auto entity = world.spawn(first{}, second{});
    combined_query::manual_querior_type combined_querior{ world };
    second_query::manual_querior_type second_querior{ world };
    combined_query combined{ combined_querior };
    second_query second_only{ second_querior };
    for (auto [value, other] : combined.get()) {
        static_cast<void>(value);
        static_cast<void>(other);
    }
    for (auto [value] : second_only.get()) {
        static_cast<void>(value);
    }

    auto& archetype = world_accessor::archetypes(world).begin()->second;
    archetype.mark_changed(hash_of<second>(), entity);
    std::size_t combined_count = 0;
    for (auto [value, other] : combined.get()) {
        static_cast<void>(value);
        static_cast<void>(other);
        ++combined_count;
    }
    require(combined_count == 0);
    std::size_t second_count = 0;
    for (auto [value] : second_only.get()) {
        static_cast<void>(value);
        ++second_count;
    }
    require(second_count == 1);
    archetype.mark_changed<first>(entity);
    require(std::ranges::distance(combined.entities()) == 1);
    require(std::ranges::distance(combined.entities()) == 0);
}

void test_clear_and_grow_preserve_change_invariants() {
    using source   = gpu_column<4>;
    using smaller  = gpu_column<2>;
    using writer   = query<with<source&, const smaller&>, changed<source>>;
    using observer = query<with<const source&>, changed<source>>;

    basic_world<world_descriptor_t<>> world;
    for (int index = 0; index < 4; ++index) {
        world.spawn(source{ index }, smaller{ index });
    }
    writer::manual_querior_type writes{ world };
    observer::manual_querior_type reads{ world };

    // Populate `own` publications and partially consume a block (`resume !=
    // 0`).
    for (auto [row, buffers] : writer{ writes }.chunks()) {
        ++std::get<0>(buffers).front().value;
    }
    for (auto [item] : observer{ reads }.get()) {
        static_cast<void>(item);
        break;
    }

    auto& storage = world_accessor::archetypes(world).begin()->second;
    storage.clear();
    require(std::ranges::distance(writer{ writes }.chunks()) == 0);
    require(std::ranges::distance(observer{ reads }.get()) == 0);

    // Spawn beyond initial capacity (64) to exercise `grow()` and verify
    // previously cleared `own` / `resume` / `clock_seen` never hide new rows.
    constexpr int regrown_count = 70;
    for (int index = 0; index < regrown_count; ++index) {
        const auto entity = world.spawn(source{ index }, smaller{ index });
        require(storage.changed<source>(entity));
    }
    require(std::ranges::distance(observer{ reads }.get()) == regrown_count);
    require(std::ranges::distance(observer{ reads }.get()) == 0);

    storage.mark_all_changed<source>();
    require(std::ranges::distance(observer{ reads }.get()) == regrown_count);
    require(std::ranges::distance(observer{ reads }.get()) == 0);

    storage.mark_changed_at<source>(68);
    require(std::ranges::distance(observer{ reads }.get()) == 2);
    require(std::ranges::distance(observer{ reads }.get()) == 0);
}

void test_storage_filter_querior_propagates_writes() {
    basic_world<world_descriptor_t<>> world;
    world.spawn(1);
    world.spawn(2);

    using observer_t = query<with<const int&>, changed<int>>;
    basic_querior<std::allocator<std::byte>, with<int>> storage_querior{
        world
    };
    observer_t::manual_querior_type obs_querior{ world };

    require(std::ranges::distance(observer_t{ obs_querior }.entities()) == 2);
    require(std::ranges::distance(observer_t{ obs_querior }.entities()) == 0);

    for (auto [val] : write_query{ storage_querior }.get()) {
        val += 5;
        break;
    }
    require(std::ranges::distance(observer_t{ obs_querior }.entities()) == 1);
}

void qfn(query<with<int>> qry) {}

extern "C++" int test_ecs_params_query() {
    test_query_buffers();
    test_changed_filter_reports_each_row_once();
    test_changed_filter_uses_gpu_chunks();
    test_changed_buffers();
    test_delayed_visibility();
    test_write_propagation();
    test_single_gpu_swap_erase();
    test_gpu_writer_split_across_buffers();
    test_changed_filters_observe_independently();
    test_clear_and_grow_preserve_change_invariants();
    test_storage_filter_querior_propagates_writes();

    // The requested accessibility keeps the value category of the component.
    {
        using query_with_int_t = query<with<int>>;
        using spec             = param_spec<query_with_int_t>;
        using with_comps       = spec::with_comps;
        using withany_comps    = spec::withany_comps;

        using requested_with_comps = spec::accessibilities;
        using accessibility_of_int =
            type_list_element_t<0, requested_with_comps>;
        static_assert(
            std::same_as<accessibility_of_int, request_accessibility<int>>);
    }

    {
        using query_with_int_t = query<with<int&>>;
        using spec             = param_spec<query_with_int_t>;
        using with_comps       = spec::with_comps;
        using withany_comps    = spec::withany_comps;

        using requested_with_comps = spec::accessibilities;
        using accessibility_of_int =
            type_list_element_t<0, requested_with_comps>;
        static_assert(
            std::same_as<accessibility_of_int, request_accessibility<int&>>);
    }

    {
        using query_with_int_t = query<with<const int&>>;
        using spec             = param_spec<query_with_int_t>;
        using with_comps       = spec::with_comps;
        using withany_comps    = spec::withany_comps;

        using requested_with_comps = spec::accessibilities;
        using accessibility_of_int =
            type_list_element_t<0, requested_with_comps>;
        static_assert(std::same_as<
                      accessibility_of_int, request_accessibility<const int&>>);
    }

    return neutron_test::result();
}
