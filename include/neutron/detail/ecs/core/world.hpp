// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#include "neutron/detail/ecs/fwd.hpp"

#ifndef ATOM_BUILDING_MODULE
    #include <cstddef>
    #include <memory>
    #include <vector>
#endif
#include "neutron/detail/concepts/allocator.hpp"
#include "neutron/detail/ecs/compile-time/collect_params/local.hpp"
#include "neutron/detail/ecs/compile-time/collect_params/query.hpp"
#include "neutron/detail/ecs/compile-time/collect_params/res.hpp"
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/ecs/compile-time/queries.hpp"
#include "neutron/detail/ecs/core/archetype.hpp"
#include "neutron/detail/ecs/core/command_buffer.hpp"
#include "neutron/detail/ecs/core/world_base.hpp"
#include "neutron/detail/ecs/utility/byte_allocator.hpp"
#include "neutron/detail/memory/rebind_alloc.hpp"
#include "neutron/detail/metafn/convert.hpp"
#include "neutron/detail/metafn/export.hpp"
#include "neutron/detail/metafn/rebind.hpp"
#include "neutron/detail/metafn/size.hpp"
#include "neutron/detail/metafn/unique.hpp"
#include "neutron/detail/tuple/shared_tuple.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <
    typename Desc, unfancy_allocator Alloc = std::allocator<std::byte>>
class basic_world;

template <typename Alloc>
constexpr bool _is_byte_allocator =
    std::same_as<typename std::allocator_traits<Alloc>::value_type, std::byte>;

template <typename Descriptor, unfancy_allocator Alloc>
requires internal::byte_allocator<Alloc>
class basic_world<Descriptor, Alloc> : public world_base<Alloc> {
    template <stage Stage, auto, typename>
    friend struct construct_from_world_t;
    friend struct world_accessor;

    template <typename TypeList>
    using _shared_tuple = type_list_rebind_t<shared_tuple, TypeList>;

    auto _base() & noexcept -> world_base<Alloc>& {
        return *static_cast<world_base<Alloc>*>(this);
    }

    auto _base() const& noexcept -> const world_base<Alloc>& {
        return *static_cast<const world_base<Alloc>*>(this);
    }

    template <typename Ty>
    using _allocator_t = rebind_alloc_t<Alloc, Ty>;

    template <typename Ty>
    using _vector_t = ::std::vector<Ty, _allocator_t<Ty>>;

public:
    using descriptor_type = Descriptor;
    using allocator_type  = Alloc;
    using archetype       = ::neutron::archetype<Alloc>;
    using command_buffer  = ::neutron::command_buffer<Alloc>;

    template <typename Al = Alloc>
    constexpr explicit basic_world(const Al& alloc = {})
        : basic_world(
              std::make_index_sequence<type_list_size_v<queriors_type>>{},
              alloc) {}

private:
    template <typename Query>
    struct _to_querior {
        using type = Query::template querior_type<Alloc>;
    };

    /// @brief One cached querior per distinct query requested by a system.
    using queriors_type = type_list_convert_t<
        _to_querior, unique_type_list_t<query_cache_of<descriptor_type>>>;
    using resources_type = unique_type_list_t<type_list_convert_t<
        std::remove_cvref,
        type_list_export_as_t<
            res, collect_params_of<descriptor_type, res, false>>>>;
    using locals_type =
        collect_params_with_sys_of<descriptor_type, local, false>;

    template <std::size_t... Is, typename Al>
    constexpr basic_world(std::index_sequence<Is...>, const Al& alloc)
        : world_base<Alloc>(alloc),
          queries_((static_cast<void>(Is), alloc)...) {}

    // Called where nothing else uses the world, see `basic_querior::sync`.
    void _sync_queriors() {
        constexpr auto count = type_list_size_v<queriors_type>;
        if constexpr (count != 0) {
            [this]<std::size_t... Is>(std::index_sequence<Is...>) {
                (queries_.template get<Is>().sync(*this), ...);
            }(std::make_index_sequence<count>());
        }
    }

    ATOM_NO_UNIQUE_ADDR _shared_tuple<queriors_type> queries_;
    ATOM_NO_UNIQUE_ADDR _shared_tuple<resources_type> resources_;
    ATOM_NO_UNIQUE_ADDR _shared_tuple<locals_type> locals_;
};

ATOM_EXPORT template <typename Desc, unfancy_allocator Alloc>
class basic_world : public basic_world<Desc, rebind_alloc_t<Alloc, std::byte>> {
public:
    using basic_world<Desc, rebind_alloc_t<Alloc, std::byte>>::basic_world;
};

} // namespace neutron
