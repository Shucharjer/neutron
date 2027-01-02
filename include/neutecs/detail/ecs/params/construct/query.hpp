// IWYU pragma: private, include <neutecs/ecs.hpp>
#pragma once
#include "neutecs/detail/ecs/compile-time/collect_params/query.hpp"
#include "neutecs/detail/ecs/concepts/stage.hpp"
#include "neutecs/detail/ecs/core/world_accessor.hpp"
#include "neutecs/detail/ecs/fwd.hpp"
#include "neutecs/detail/ecs/params/construct.hpp"
#include "neutecs/detail/metafn/has.hpp"

namespace neutecs {

template <stage Stage, auto Sys, typename... Filters>
struct construct_from_world_t<Stage, Sys, query<Filters...>> {
    using arg_t = query<Filters...>;

    template <internal::world World>
    auto operator()(World& world) const -> arg_t {
        using params = query_cache_of<typename World::descriptor_type>;
        static_assert(
            type_list_has_v<params, arg_t>,
            "the query is not requested by any system of this world");

        using node = internal::node_cache<
            typename World::allocator_type, systuple<Stage, Sys, Filters...>,
            typename World::descriptor_type>;
        using querior_t = node::type;
        // Synchronized by the runtime before the stage, see
        // `basic_querior::sync`.
        auto& querior = get_first<querior_t>(world_accessor::queries(world));
        return arg_t{ querior };
    }
};

} // namespace neutecs
