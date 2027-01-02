// With modules, an implementation unit of neutecs that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <concepts>
    #include <type_traits>
    #include <neutecs/detail/ecs/compile-time/collect_params.hpp>
    #include <neutecs/ecs.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

// Not in the global namespace, where `shutdown` clashes with the winsock
// function declared by <windows.h>.
namespace {
using enum stage;
} // namespace

template <>
inline constexpr bool ::neutecs::as_component<int> = true;

void noop() {
    //
}

void query_int(query<with<int>>) {
    //
}

void query_int_with_cmds(query<with<int>>, commands cmds) {
    //
}

namespace {

struct extra {
    using component_concept = component_tag;
    int value{};
};

void write_both(query<with<int&, extra&>>) {}
void watch_int(query<with<const int&>, changed<int>>) {}
void write_extra(query<with<extra&>>) {}

constexpr auto plain   = world_desc | add_systems<update, write_both>;
constexpr auto partial = plain | add_systems<postupdate, watch_int> |
                         add_systems<preupdate, write_extra>;
template <auto Descriptor, typename Node>
using cache_for = internal::node_cache<
    std::allocator<std::byte>, Node, std::remove_cvref_t<decltype(Descriptor)>>;
using both  = systuple<update, write_both, with<int&, extra&>>;
using other = systuple<preupdate, write_extra, with<extra&>>;
static_assert(std::same_as<cache_for<plain, both>::writes, type_list<>>);
static_assert(std::same_as<cache_for<partial, both>::writes, type_list<int&>>);
static_assert(std::same_as<cache_for<partial, other>::writes, type_list<>>);
static_assert(std::same_as<
              decltype(std::declval<cache_for<plain, both>::type&>().slices()),
              std::span<const slice<int, extra>>>);

} // namespace

extern "C++" int test_ecs_compile_time_query_cache() {
    // A system without queries contributes nothing to the cache.
    {
        constexpr auto desc =
            world_desc | enable_events | add_systems<events, noop>;
        using deducing = query_cache_of<std::remove_cvref_t<decltype(desc)>>;
        static_assert(std::same_as<deducing, type_list<>>);
    }

    // Each query parameter is cached; other parameters are ignored.
    {
        constexpr auto desc =
            world_desc | enable_events | add_systems<events, query_int>;
        using deducing = query_cache_of<std::remove_cvref_t<decltype(desc)>>;
        static_assert(std::same_as<deducing, type_list<query<with<int>>>>);
    }

    {
        constexpr auto desc = world_desc | enable_events |
                              add_systems<events, query_int_with_cmds>;
        using deducing = query_cache_of<std::remove_cvref_t<decltype(desc)>>;
        static_assert(std::same_as<deducing, type_list<query<with<int>>>>);
    }

    return neutecs_test::result();
}
