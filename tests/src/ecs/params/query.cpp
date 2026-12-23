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

void qfn(query<with<int>> qry) {}

extern "C++" int test_ecs_params_query() {
    test_query_buffers();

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
