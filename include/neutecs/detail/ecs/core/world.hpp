// IWYU pragma: private, include <neutecs/ecs.hpp>
#pragma once
#include "neutecs/detail/ecs/fwd.hpp"

#ifndef ATOM_BUILDING_MODULE
    #include <cstddef>
    #include <memory>
    #include <vector>
#endif
#include "neutecs/detail/concepts/allocator.hpp"
#include "neutecs/detail/ecs/compile-time/collect_params/local.hpp"
#include "neutecs/detail/ecs/compile-time/collect_params/query.hpp"
#include "neutecs/detail/ecs/compile-time/collect_params/res.hpp"
#include "neutecs/detail/ecs/compile-time/descriptor.hpp"
#include "neutecs/detail/ecs/compile-time/queries.hpp"
#include "neutecs/detail/ecs/core/archetype.hpp"
#include "neutecs/detail/ecs/core/command_buffer.hpp"
#include "neutecs/detail/ecs/core/world_base.hpp"
#include "neutecs/detail/memory/rebind_alloc.hpp"
#include "neutecs/detail/metafn/convert.hpp"
#include "neutecs/detail/metafn/dedup.hpp"
#include "neutecs/detail/metafn/export.hpp"
#include "neutecs/detail/metafn/rebind.hpp"
#include "neutecs/detail/metafn/size.hpp"
#include "neutecs/detail/tuple/shared_tuple.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <
    typename Desc, unfancy_allocator Alloc = std::allocator<std::byte>>
class basic_world;

template <typename Descriptor, unfancy_byte_allocator Alloc>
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
    using archetype       = ::neutecs::archetype<Alloc>;
    using command_buffer  = ::neutecs::command_buffer<Alloc>;

    template <typename Al = Alloc>
    constexpr explicit basic_world(const Al& alloc = {})
        : basic_world(
              std::make_index_sequence<type_list_size_v<queriors_type>>{},
              alloc) {}

private:
    template <typename Query>
    struct _to_querior {
        using type = internal::node_cache<Alloc, Query, Descriptor>::type;
    };

    using queriors_type  = dedup_type_list_t<type_list_convert_t<
        _to_querior,
        collect_params_with_sys_of<descriptor_type, query, false>>>;
    using resources_type = dedup_type_list_t<type_list_convert_t<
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

} // namespace neutecs
