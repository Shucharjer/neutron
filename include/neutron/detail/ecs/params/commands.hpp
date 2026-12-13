// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/ecs/fwd.hpp"

#ifndef ATOM_BUILDING_MODULE
    #include <cstddef>
    #include <memory>
    #include <memory_resource>
#endif
#include "neutron/detail/concepts/allocator.hpp"
#include "neutron/detail/ecs/concepts/component.hpp"
#include "neutron/detail/ecs/concepts/entity.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <unfancy_allocator Alloc = std::allocator<std::byte>>
class basic_commands {
public:
    constexpr basic_commands(world_base<Alloc>& world) noexcept
        : world_(&world) {}

    entity_t spawn() { return world_->spawn(); }

    template <component... Components>
    requires(std::same_as<Components, std::remove_cvref_t<Components>> && ...)
    entity_t spawn() {
        return world_->template spawn<Components...>();
    }

    template <component... Components>
    entity_t spawn(Components&&... components) {
        return world_->spawn(std::forward<Components>(components)...);
    }

    template <component... Components>
    void add_components(entity_t entity) {
        return world_->template add_components<Components...>(entity);
    }

    template <component... Components>
    void add_components(entity_t entity, Components&&... components) {
        return world_->add_components(
            entity, std::forward<Components>(components)...);
    }

    template <component... Components>
    void remove_components(entity_t entity) {
        return world_->template remove_components<Components...>(entity);
    }

    void kill(entity_t entity) { return world_->kill(entity); }

private:
    world_base<Alloc>* world_;
};

ATOM_EXPORT using commands = basic_commands<std::allocator<std::byte>>;

namespace pmr {

ATOM_EXPORT using commands =
    basic_commands<std::pmr::polymorphic_allocator<std::byte>>;
}

template <typename Alloc>
struct param_spec<basic_commands<Alloc>> : param_spec_base<true> {};

} // namespace neutron
