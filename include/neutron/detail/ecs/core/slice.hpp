// private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
    #include <span>
    #include <tuple>
    #include <type_traits>
#endif
#include "neutron/detail/concepts/allocator.hpp"
#include "neutron/detail/ecs/core/archetype.hpp"
#include "neutron/detail/ecs/fwd.hpp"
#include "neutron/detail/metafn/element.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

/**
 * @brief A view of some columns of an archetype that follows its changes.
 *
 * It refers to the archetype's size, entity list and column slots instead of
 * copying them, so it stays valid across emplace, erase, transfer, reserve and
 * clear, even when they relocate the columns. Pointers read out of it, such as
 * `*buffers()[i]` or `entities()`, do not follow; read them again after such
 * changes.
 *
 * Moving or destroying the archetype invalidates the slice. A world never
 * moves its archetypes.
 */
ATOM_EXPORT template <component... Components>
class slice {

    static_assert(!(std::is_empty_v<Components> || ...));

    static_assert(
        !(std::is_reference_v<Components> || ...),
        "slice do not need to retain access information; using primitive types reduces binary bloat.");

public:
    using value_type      = std::tuple<Components...>;
    using reference       = value_type;
    using size_type       = std::size_t;
    using difference_type = std::ptrdiff_t;

    template <typename Alloc>
    slice(archetype<Alloc>& archetype) noexcept
        : size_(&archetype.size()), entities_(&archetype._entities()),
          bufs_([&archetype]<std::size_t... Is>(std::index_sequence<Is...>) {
              const auto buffers =
                  archetype.template view_buffers<Components...>();
              return std::array<void* const*, sizeof...(Components)>{
                  std::get<Is>(buffers)...
              };
          }(std::index_sequence_for<Components...>())) {}

    ATOM_ATTRS(ATOM_NODISCARD) constexpr size_type size() const noexcept {
        return *size_;
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr const entity_t* entities() const noexcept { return *entities_; }

    /// @brief Stable identity of the borrowed archetype while it lives.
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr const void* identity() const noexcept { return size_; }

    /// @brief Live slots containing T* for flat columns or T** for blocks.
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto buffers() const noexcept
        -> const std::array<void* const*, sizeof...(Components)>& {
        return bufs_;
    }

    /// @brief Contiguous live rows of column I from row to the next boundary.
    template <std::size_t I>
    requires(I < sizeof...(Components))
    ATOM_ATTRS(ATOM_NODISCARD)
    ATOM_CONSTEXPR_SINCE_CXX26 auto chunk(size_type row) const noexcept
        -> std::span<type_list_element_t<I, value_type>> {
        using value_type = type_list_element_t<I, value_type>;
        if (row >= size()) {
            return {};
        }
        auto count           = size() - row;
        constexpr auto limit = contiguous_limit_of<value_type>();
        if constexpr (limit != 0) {
            count = (std::min)(count, limit - row % limit);
        }
        return { _archetype::_row<value_type>(*bufs_[I], row), count };
    }

private:
    const std::size_t* size_;
    const entity_t* const* entities_;
    /// Column slots of the archetype; they follow its relocations.
    std::array<void* const*, sizeof...(Components)> bufs_;
};

ATOM_EXPORT template <component... Components, std_simple_allocator Alloc>
ATOM_ATTRS(ATOM_NODISCARD)
auto slice_of(archetype<Alloc>& archetype) noexcept {
    using component_list = type_list<std::remove_cvref_t<Components>...>;
    return type_list_rebind_t<slice, component_list>{ archetype };
}

} // namespace neutron
