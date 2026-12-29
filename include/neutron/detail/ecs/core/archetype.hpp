// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#include "neutron/detail/ecs/fwd.hpp"

#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <cstddef>
    #include <cstdint>
    #include <memory>
    #include <memory_resource> // IWYU pragma: keep, for std::pmr::polymorphic_allocator
    #include <span>
    #include <tuple>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/algorithm/branchless_lower_bound.hpp"
#include "neutron/detail/concepts/allocator.hpp"
#include "neutron/detail/containers/shift_map_impl.hpp"
#include "neutron/detail/ecs/concepts/component.hpp"
#include "neutron/detail/ecs/concepts/entity.hpp"
#include "neutron/detail/ecs/core/archetype/column.hpp"
#include "neutron/detail/ecs/core/change_table.hpp"
#include "neutron/detail/ecs/utility/anchor.hpp"
#include "neutron/detail/metafn/definition.hpp"
#include "neutron/detail/metafn/element.hpp"
#include "neutron/detail/metafn/from.hpp"
#include "neutron/detail/metafn/rebind.hpp"
#include "neutron/detail/metafn/size.hpp"
#include "neutron/detail/ranges/concepts.hpp"
#include "neutron/detail/reflection/hash.hpp"
#include "neutron/detail/tuple/rmcvref_first.hpp"
#include "neutron/detail/utility/immediately.hpp"
#include "neutron/detail/utility/macros.hpp"
#include "neutron/detail/utility/spreader.hpp"

namespace neutron {

ATOM_EXPORT template <component...>
class slice;

// NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic)
// NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays)
// NOLINTBEGIN(modernize-avoid-c-arrays)

ATOM_EXPORT template <component... Comp>
struct add_components_t {};
ATOM_EXPORT template <component... Comp>
struct remove_components_t {};

/**
 * @brief Represents a homogeneous collection of entities sharing the same set
 * of components.
 *
 * An archetype stores components in Structure-of-Arrays (SoA) layout. Each
 * nonempty component has an independent flat or blocked column selected by
 * `contiguous_limit_of<T>()`.
 * @tparam Alloc Allocator type conforming to `unfancy_byte_allocator`; other
 * allocators leave the primary template undefined.
 */
ATOM_EXPORT template <unfancy_allocator Alloc = std::allocator<std::byte>>
class archetype;

template <unfancy_byte_allocator Alloc>
class archetype<Alloc> {

    template <component...>
    friend class slice;
    template <unfancy_allocator>
    friend class _world_base::world_base;
    friend struct _archetype::change_access;

    template <typename Ty>
    using _allocator_t = rebind_alloc_t<Alloc, Ty>;

    static constexpr std::size_t initial_capacity =
        _archetype::_initial_capacity;

public:
    using size_type        = std::size_t;
    using difference_type  = std::ptrdiff_t;
    using allocator_type   = Alloc;
    using allocator_traits = std::allocator_traits<allocator_type>;

private:
    using _hash_type     = hash_t;
    using _kind_fns      = _archetype::_kind_fn<Alloc>;
    using _alloc_fn      = _kind_fns::alloc_fn;
    using _relocate_fn   = _kind_fns::relocate_fn;
    using _dealloc_fn    = _kind_fns::dealloc_fn;
    using _ctor_fn       = _kind_fns::ctor_fn;
    using _cpy_ctor_fn   = _kind_fns::cpy_ctor_fn;
    using _mov_ctor_fn   = _kind_fns::mov_ctor_fn;
    using _mov_assign_fn = _kind_fns::mov_assign_fn;
    using _dtor_fn       = _kind_fns::dtor_fn;

    template <typename T>
    using _kind = _archetype::_kind_ops<Alloc, T>;

    template <component... Components>
    struct _kind_table : _archetype::_kind_table<Alloc, Components...> {};

public:
    /**
     * @brief Constructs an archetype from a list of component types.
     *
     * @tparam Components Component types, already sorted by hash.
     * @param[in] tag     Tag type `neutron::immediately_t` for disambiguation.
     * @param[in] list    Type list of components.
     * @param[in] alloc   Allocator instance.
     */
    template <component... Components, typename Al = Alloc>
    requires(sizeof...(Components) != 0)
    ATOM_CONSTEXPR_SINCE_CXX26 archetype(
        immediately_t, type_list<Components...>, const Al& alloc = {});

    /**
     * @brief Convenience constructor accepting a `type_spreader`.
     *
     * Internally sorts the component types before delegation.
     */
    template <component... Components, typename Al = Alloc>
    requires(sizeof...(Components) != 0)
    explicit ATOM_CONSTEXPR_SINCE_CXX26
        archetype(type_spreader<Components...>, const Al& alloc = {});

    /// @brief Constructs the archetype `that` would have with `Components`.
    template <component... Components>
    ATOM_CONSTEXPR_SINCE_CXX26
        archetype(const archetype& that, add_components_t<Components...>);

    /// @brief Constructs the archetype `that` would have without
    /// `Components`.
    template <component... Components>
    ATOM_CONSTEXPR_SINCE_CXX26
        archetype(const archetype& that, remove_components_t<Components...>);

    /// @brief Copies the layout, entities and component columns.
    /// @throws std::logic_error if a stored row contains a noncopyable value.
    ATOM_CONSTEXPR_SINCE_CXX26 archetype(const archetype& that);

    ATOM_CONSTEXPR_SINCE_CXX26
    archetype(const archetype& that, const allocator_type& alloc);

    ATOM_CONSTEXPR_SINCE_CXX26 archetype& operator=(const archetype& that);

    ATOM_CONSTEXPR_SINCE_CXX20 archetype(archetype&& that) noexcept;

    archetype& operator=(archetype&&) = delete;

    /**
     * @brief Destroys every live component and releases all storage.
     */
    ATOM_CONSTEXPR_SINCE_CXX26 ~archetype() noexcept;

    /**
     * @brief Checks whether the archetype contains the specified
     * component(s).
     *
     * @tparam Args Component type(s) to query.
     * @return `true` if all queried types are present; otherwise `false`.
     */
    template <typename... Args>
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto has() const noexcept {
        using sorted_list = hash_list_t<type_list<Args...>>;
        return _has_impl<sorted_list>();
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    ATOM_CONSTEXPR_SINCE_CXX26 auto emplace(entity_t entity);

    template <component... Components>
    ATOM_ATTRS(ATOM_NODISCARD)
    ATOM_CONSTEXPR_SINCE_CXX26 auto emplace(entity_t entity);

    template <component... Components>
    ATOM_ATTRS(ATOM_NODISCARD)
    ATOM_CONSTEXPR_SINCE_CXX26 auto emplace(auto&& range)
    requires compatible_range<decltype(range), entity_t>;

    template <component... Components>
    ATOM_ATTRS(ATOM_NODISCARD)
    ATOM_CONSTEXPR_SINCE_CXX26
        auto emplace(entity_t entity, Components&&... components);

    template <component... Components>
    ATOM_ATTRS(ATOM_NODISCARD)
    ATOM_CONSTEXPR_SINCE_CXX26
        auto emplace(auto&& range, Components&&... components)
    requires compatible_range<decltype(range), entity_t>;

    ATOM_CONSTEXPR_SINCE_CXX26 void erase(entity_t entity);

    template <component... Components>
    requires(!std::is_empty_v<std::remove_cvref_t<Components>> && ...)
    ATOM_ATTRS(ATOM_NODISCARD)
    ATOM_CONSTEXPR_SINCE_CXX26 auto at(entity_t entity)
        -> std::tuple<Components...> {
        const auto index = entity2index_.at(entity);
        return std::apply(
            [index](auto... slots) -> std::tuple<Components...> {
                return std::tuple<Components...>(
                    *_archetype::_row<std::remove_cvref_t<Components>>(
                        *slots, index)...);
            },
            _get_buffers<Components...>());
    }

    ATOM_ATTRS(ATOM_NODISCARD) constexpr size_type kinds() const noexcept {
        return kinds_;
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto size() const noexcept -> const size_type& { return size_; }

    ATOM_ATTRS(ATOM_NODISCARD) constexpr bool empty() const noexcept {
        return size_ == 0UL;
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    bool changed(hash_t component, entity_t entity) const noexcept {
        const auto where = entity2index_.find(entity);
        return where != entity2index_.end() &&
               changes_.pending(component, where->second);
    }

    template <component Component>
    ATOM_ATTRS(ATOM_NODISCARD)
    bool changed(entity_t entity) const noexcept {
        return changed(hash_of<std::remove_cvref_t<Component>>(), entity);
    }

    bool mark_all_changed(hash_t component) noexcept {
        return changes_.mark(component, 0, size_);
    }

    template <component Component>
    bool mark_all_changed() noexcept {
        return mark_all_changed(hash_of<std::remove_cvref_t<Component>>());
    }

    void mark_changed_at(hash_t component, size_type row) noexcept {
        if (row < size_) {
            changes_.mark(component, row, row + 1);
        }
    }

    template <component Component>
    void mark_changed_at(size_type row) noexcept {
        mark_changed_at(hash_of<std::remove_cvref_t<Component>>(), row);
    }

    void mark_changed(hash_t component, entity_t entity) noexcept {
        const auto where = entity2index_.find(entity);
        if (where != entity2index_.end()) {
            mark_changed_at(component, where->second);
        }
    }

    template <component Component>
    void mark_changed(entity_t entity) noexcept {
        mark_changed(hash_of<std::remove_cvref_t<Component>>(), entity);
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto capacity() const noexcept -> size_type { return capacity_; }

    ATOM_ATTRS(ATOM_NODISCARD) constexpr long_hash_t hash() const noexcept {
        return hash_;
    }

    /// @brief Hashes of the stored component kinds, sorted ascending.
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto hash_list() const noexcept -> std::span<const hash_t> {
        return { hash_list_, kinds_ };
    }

    /// @brief Slots hold T* for flat columns, T** for blocks and null for tags.
    ATOM_ATTRS(ATOM_NODISCARD) constexpr void* const* data() const noexcept {
        return storage_;
    }

    /// @brief Stable addresses of the slots in data(), in requested order.
    template <component... Components>
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto view_buffers() noexcept {
        return _get_buffers<Components...>();
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto entities() noexcept -> std::span<entity_t> {
        return index2entity_;
    }

    ATOM_CONSTEXPR_SINCE_CXX26 void reserve(size_type n);

    ATOM_CONSTEXPR_SINCE_CXX26 void clear();

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto get_allocator() const noexcept -> allocator_type {
        return alloc_;
    }

    ATOM_CONSTEXPR_SINCE_CXX26 void
        transfer(entity_t entity, archetype& target);

    template <component... Components>
    ATOM_CONSTEXPR_SINCE_CXX26 void transfer(
        entity_t entity, archetype& target,
        [[maybe_unused]] add_components_t<Components...>);

    template <component... Added, component... Components>
    ATOM_CONSTEXPR_SINCE_CXX26 void transfer(
        entity_t entity, archetype& target,
        [[maybe_unused]] add_components_t<Added...>,
        Components&&... components);

private:
    // kinds & metadata lifecycle (archetype/construct.hpp)

    /// @brief Allocates the metadata of `count` kinds; columns are null.
    ATOM_CONSTEXPR_SINCE_CXX26 void _allocate_kinds(size_type count);

    template <typename Table>
    constexpr void _set_kind(size_type kind, size_type index) noexcept;

    constexpr void _copy_kind(
        size_type kind, const archetype& that, size_type index) noexcept;

    /// @brief Allocates a column of `capacity` rows for every kind.
    ATOM_CONSTEXPR_SINCE_CXX26 void _allocate_columns(size_type capacity);

    template <typename T>
    ATOM_CONSTEXPR_SINCE_CXX20 void _deallocate_meta(T* ptr) noexcept;

    /// @brief Releases every column of `capacity` rows and the metadata.
    ATOM_CONSTEXPR_SINCE_CXX26 void _release(size_type capacity) noexcept;

    // relocation & rollback (archetype/relocate.hpp)

    /// @brief Prepare all allocations and throwing copies before committing.
    template <typename Buffers, typename Operations>
    ATOM_CONSTEXPR_SINCE_CXX26 void
        _grow(Buffers& next, size_type capacity, const Operations& ops);

    template <component... Components>
    ATOM_CONSTEXPR_SINCE_CXX26 void _relocate_as(size_type capacity);

    ATOM_CONSTEXPR_SINCE_CXX26 void _relocate(size_type capacity);

    ATOM_CONSTEXPR_SINCE_CXX26 void _ensure_capacity_for_one();

    ATOM_CONSTEXPR_SINCE_CXX26 void _destroy_prefix(
        size_type kind_count, size_type index, size_type rows = 1) noexcept;

    ATOM_CONSTEXPR_SINCE_CXX26 void
        _rollback_appended(size_type original_size) noexcept;

    template <typename OnRollback>
    ATOM_CONSTEXPR_SINCE_CXX26 void _rollback_appended(
        size_type original_size, OnRollback& on_rollback) noexcept;

    template <typename OnRollback>
    constexpr void _rollback_staged_entities(
        size_type original_size, OnRollback& on_rollback) noexcept;

    // emplace & row construction (archetype/emplace.hpp)

    constexpr void _commit_rows(size_type count) noexcept;

    /**
     * @brief Records `entity` as row `size_` before its components exist.
     *
     * Recording may allocate, so it goes first: a failure leaves no
     * component to destroy.
     */
    ATOM_CONSTEXPR_SINCE_CXX26 void _stage_entity(entity_t entity);

    /// @brief Undoes `_stage_entity` when the components fail to construct.
    constexpr void _unstage_entity(entity_t entity) noexcept;

    template <typename Ty, typename Tup>
    ATOM_CONSTEXPR_SINCE_CXX26 void
        _construct_from_tuple(void* column, size_type index, Tup&& tuple);

    template <component... Components, typename Tup>
    ATOM_CONSTEXPR_SINCE_CXX26 void
        _construct_row(type_list<Components...>, Tup&& tuple);

    template <component... Components>
    ATOM_CONSTEXPR_SINCE_CXX26 void
        _construct_rows(type_list<Components...>, size_type rows);

    ATOM_CONSTEXPR_SINCE_CXX26 auto _emplace(entity_t entity);

    ATOM_CONSTEXPR_SINCE_CXX26 auto _emplace_normally();

    template <component... Components>
    ATOM_CONSTEXPR_SINCE_CXX26 auto
        _emplace(entity_t entity, [[maybe_unused]] type_list<Components...>);

    template <
        compatible_range<entity_t> Rng, component... Components,
        typename BindEntity, typename UnbindEntity>
    ATOM_CONSTEXPR_SINCE_CXX26 void _emplace_with_entity_binding(
        Rng&& range, size_type append, type_list<Components...>,
        const BindEntity& bind_entity, const UnbindEntity& unbind_entity);

    template <
        compatible_range<entity_t> Rng, component... Components,
        typename BindEntity, typename UnbindEntity>
    ATOM_CONSTEXPR_SINCE_CXX26 auto _emplace_with_entity_binding(
        Rng&& range, [[maybe_unused]] type_list<Components...>,
        const BindEntity& bind_entity, const UnbindEntity& unbind_entity);

    template <
        component... Components, compatible_range<entity_t> Rng,
        typename BindEntity, typename UnbindEntity>
    ATOM_CONSTEXPR_SINCE_CXX26 auto _emplace_with_entity_binding(
        Rng&& range, const BindEntity& bind_entity,
        const UnbindEntity& unbind_entity);

    template <compatible_range<entity_t> Rng, component... Components>
    ATOM_CONSTEXPR_SINCE_CXX26 auto
        _emplace(Rng&& range, [[maybe_unused]] type_list<Components...>);

    template <component... Components>
    ATOM_CONSTEXPR_SINCE_CXX26 void
        _emplace(entity_t entity, Components&&... comps);

    template <component... Components, typename Tup>
    ATOM_CONSTEXPR_SINCE_CXX26 void
        _emplace(entity_t entity, type_list<Components...>, Tup&& vals);

    template <
        compatible_range<entity_t> Rng, typename BindEntity,
        typename UnbindEntity, component... Components>
    ATOM_CONSTEXPR_SINCE_CXX26 void _emplace_with_entity_binding(
        Rng&& range, const BindEntity& bind_entity,
        const UnbindEntity& unbind_entity, Components&&... components);

    template <compatible_range<entity_t> Rng, component... Components>
    ATOM_CONSTEXPR_SINCE_CXX26 void
        _emplace(Rng&& range, Components&&... components);

    // erase & transfer (archetype/transfer.hpp)

    ATOM_CONSTEXPR_SINCE_CXX26 void
        _erase_known_index(entity_t entity, size_type index);

    template <component... Components, typename Tup>
    ATOM_CONSTEXPR_SINCE_CXX26 void _construct_added_from_tuple(
        size_type kind, size_type index, _hash_type hash, Tup&& tuple);

    template <typename MissingCtor>
    ATOM_CONSTEXPR_SINCE_CXX26 void _transfer(
        entity_t entity, archetype& target, const MissingCtor& missing_ctor);

    // lookup & views

    template <typename T>
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto _has_impl() const noexcept {
        const _hash_type* it  = hash_list_;
        const _hash_type* end = hash_list_ + kinds_;
        return [it,
                end]<std::size_t... Is>(std::index_sequence<Is...>) mutable {
            return (
                (it = branchless_lower_bound(
                     it, end, hash_of<type_list_element_t<Is, T>>()),
                 it != end && *it == hash_of<type_list_element_t<Is, T>>()) &&
                ...);
        }(std::make_index_sequence<type_list_size_v<T>>());
    }

    /// @brief A missing kind would index past the last column.
    static constexpr void _assert_stored(
        [[maybe_unused]] const _hash_type* found,
        [[maybe_unused]] const _hash_type* end,
        [[maybe_unused]] _hash_type hash) noexcept {
        ATOM_ASSERT(
            found != end && *found == hash &&
            "the archetype does not store the component");
    }

    /// @brief Index of each of the hash-sorted `Components` among the kinds.
    template <component... Components>
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto _kind_indices(type_list<Components...>) const noexcept
        -> std::array<size_type, sizeof...(Components)> {
        std::array<size_type, sizeof...(Components)> result{};
        const _hash_type* hint      = hash_list_;
        const _hash_type* const end = hash_list_ + kinds_;
        [&]<std::size_t... Is>(std::index_sequence<Is...>) noexcept {
            ((hint = branchless_lower_bound(hint, end, hash_of<Components>()),
              _assert_stored(hint, end, hash_of<Components>()),
              std::get<Is>(result) = static_cast<size_type>(hint - hash_list_)),
             ...);
        }(std::index_sequence_for<Components...>());
        return result;
    }

    template <component... Components>
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto _get_buffers() noexcept {
        using tlist     = type_list<std::remove_cvref_t<Components>...>;
        using hash_list = hash_list_t<tlist>;
        const auto kind = _kind_indices(hash_list{});
        using isequence = hash_sequence_t<tlist>;
        using vlist     = value_list_from_t<isequence>;
        return [this, &kind]<std::size_t... Is>(std::index_sequence<Is...>) {
            return std::make_tuple(
                static_cast<void* const*>(
                    storage_ +
                    std::get<value_list_element_v<Is, vlist>>(kind))...);
        }(std::index_sequence_for<Components...>());
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    auto _entities() const noexcept -> const entity_t* const& {
        return index2entity_.data();
    }

    /// @brief Typed relocation routine, set when the kinds are known at
    /// compile time.
    void (*relocate_fn_)(archetype*, size_type) = nullptr;
    ATOM_NO_UNIQUE_ADDR allocator_type alloc_;
    // Per-kind metadata, `kinds_` entries each, sorted by hash.
    _hash_type* hash_list_       = nullptr;
    _relocate_fn* relocations_   = nullptr;
    _alloc_fn* allocs_           = nullptr;
    _dealloc_fn* deallocs_       = nullptr;
    _ctor_fn* ctors_             = nullptr;
    _cpy_ctor_fn* cpy_ctors_     = nullptr;
    _mov_ctor_fn* mov_ctors_     = nullptr;
    _mov_assign_fn* mov_assigns_ = nullptr;
    _dtor_fn* dtors_             = nullptr;
    /// @brief One column per kind; null for empty components.
    void** storage_     = nullptr;
    size_type kinds_    = 0;
    size_type size_     = 0;
    size_type capacity_ = 0;
    std::uint64_t hash_ = 0;
    shift_map<entity_t, index_t, 256UL, half_bits<entity_t>, Alloc>
        entity2index_;
    anchor<entity_t, _allocator_t<entity_t>> index2entity_;
    _archetype::change_table<Alloc> changes_{ alloc_ };
};

// NOLINTEND(modernize-avoid-c-arrays)
// NOLINTEND(cppcoreguidelines-avoid-c-arrays)
// NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)

namespace pmr {

ATOM_EXPORT using archetype = archetype<std::pmr::polymorphic_allocator<>>;

} // namespace pmr

} // namespace neutron

namespace std {

template <neutron::std_simple_allocator Alloc>
struct uses_allocator<neutron::archetype<Alloc>, Alloc> : std::true_type {};

} // namespace std

#include "neutron/detail/ecs/core/archetype/construct.hpp"
#include "neutron/detail/ecs/core/archetype/emplace.hpp"
#include "neutron/detail/ecs/core/archetype/relocate.hpp"
#include "neutron/detail/ecs/core/archetype/transfer.hpp"
