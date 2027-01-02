// IWYU pragma: private, include <neutecs/ecs.hpp>
#pragma once
#include "neutecs/detail/ecs/compile-time/collect_params.hpp"
#include "neutecs/detail/ecs/params/query.hpp"
#include "neutecs/detail/metafn/has.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <descriptor Desc>
using query_cache_of = collect_params_of<Desc, query, false>;

/*! @cond TURN_OFF_DOXYGEN */

namespace internal {

template <typename Cache, typename Node>
struct observed_cache : Cache {
    using Cache::Cache;

    void sync(auto& world) {
        Cache::sync(world, &_basic_querior::observer_key<Node>);
    }
};

template <typename Queries>
struct observed_components;

template <typename... Queries>
struct observed_components<type_list<Queries...>> {
    using type = dedup_type_list_t<
        type_list_cat_t<type_list<>, typename Queries::changed_components...>>;
};

template <typename Alloc, typename Node, typename Descriptor>
struct node_cache;

template <
    typename Alloc, stage Stage, auto Sys, typename Descriptor,
    typename... Filters>
struct node_cache<Alloc, systuple<Stage, Sys, Filters...>, Descriptor> {
    using parameter = query<Filters...>;
    using observed  = observed_components<query_cache_of<Descriptor>>::type;

    template <typename Component>
    struct tracked :
        std::bool_constant<
            _query::writable<Component>::value &&
            type_list_has_v<observed, std::remove_cvref_t<Component>>> {};

    using writes =
        type_list_filter_t<tracked, typename parameter::nempty_comp_list>;
    static constexpr bool reads =
        type_list_size_v<typename parameter::changed_components> != 0;
    static constexpr bool plain =
        !reads && type_list_size_v<writes> == 0 &&
        type_list_size_v<typename parameter::fetchable_filters> == 0;
    using cache =
        _basic_querior::basic_querior<Alloc, true, plain, writes, Filters...>;
    using type = std::conditional_t<
        reads, observed_cache<cache, systuple<Stage, Sys, Filters...>>, cache>;
};

} // namespace internal

/*! @endcond */

} // namespace neutecs
