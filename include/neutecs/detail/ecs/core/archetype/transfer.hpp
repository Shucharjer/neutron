// IWYU pragma: private, include <neutecs/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <tuple>
    #include <type_traits>
    #include <utility>
#endif

// NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic)
// NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays)
// NOLINTBEGIN(modernize-avoid-c-arrays)

namespace neutecs {

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_erase_known_index(entity_t entity, size_type index) {
    const auto last_index = size_ - 1;

    if (index != last_index) {
        for (size_type i = 0; i < kinds_; ++i) {
            mov_assigns_[i](alloc_, storage_[i], index, last_index);
        }

        const auto last_entity      = index2entity_.data()[last_index];
        index2entity_.data()[index] = last_entity;
        // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
        entity2index_[last_entity] = index;
        changes_.erase(index, last_index);
    }

    _destroy_prefix(kinds_, last_index);
    entity2index_.erase(entity);
    index2entity_.pop_back();
    --size_;
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::erase(entity_t entity) {
    _erase_known_index(entity, entity2index_.at(entity));
}

template <unfancy_byte_allocator Alloc>
template <component... Components, typename Tup>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_construct_added_from_tuple(
        size_type kind, size_type index, _hash_type hash, Tup&& tuple) {
    void* const column = storage_[kind];
    const bool matched =
        ((hash == hash_of<Components>()
              ? (_construct_from_tuple<Components>(
                     column, index,
                     std::forward<Tup>(
                         tuple)), // NOLINT(bugprone-use-after-move)
                 true)
              : false) ||
         ...);
    ATOM_ASSERT(matched && "missing constructor for added component");
    (void)matched;
}

template <unfancy_byte_allocator Alloc>
template <typename MissingCtor>
inline ATOM_CONSTEXPR_SINCE_CXX26 void archetype<Alloc>::_transfer(
    entity_t entity, archetype& target, const MissingCtor& missing_ctor) {
    const auto source_index = entity2index_.at(entity);
    const auto target_index = target.size_;
    target._ensure_capacity_for_one();

    size_type source_kind = 0;
    size_type target_kind = 0;
    size_type constructed = 0;

    auto guard =
        make_exception_guard([&target, target_index, &constructed]() noexcept {
            target._destroy_prefix(constructed, target_index);
        });

    while (target_kind < target.kinds_) {
        if (source_kind < kinds_ &&
            hash_list_[source_kind] < target.hash_list_[target_kind]) {
            ++source_kind;
            continue;
        }

        if (source_kind < kinds_ &&
            hash_list_[source_kind] == target.hash_list_[target_kind]) {
            target.mov_ctors_[target_kind](
                target.alloc_, storage_[source_kind], source_index,
                target.storage_[target_kind], target_index, 1);
            ++source_kind;
        } else {
            missing_ctor(
                target_kind, target_index, target.hash_list_[target_kind]);
        }

        ++target_kind;
        ++constructed;
    }

    target._stage_entity(entity);
    target._commit_rows(1);

    guard.dismiss();
    auto target_guard =
        make_exception_guard([&target, target_index]() noexcept {
            target._rollback_appended(target_index);
        });
    _erase_known_index(entity, source_index);
    target_guard.dismiss();
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::transfer(entity_t entity, archetype& target) {
    _transfer(entity, target, [](size_type, size_type, _hash_type) {
        ATOM_ASSERT(
            false && "target archetype unexpectedly requires new components");
    });
}

template <unfancy_byte_allocator Alloc>
template <component... Components>
inline ATOM_CONSTEXPR_SINCE_CXX26 void archetype<Alloc>::transfer(
    entity_t entity, archetype& target,
    [[maybe_unused]] add_components_t<Components...>) {
    _transfer(
        entity, target, [&target](size_type kind, size_type index, _hash_type) {
            target.ctors_[kind](target.alloc_, target.storage_[kind], index, 1);
        });
}

template <unfancy_byte_allocator Alloc>
template <component... Added, component... Components>
inline ATOM_CONSTEXPR_SINCE_CXX26 void archetype<Alloc>::transfer(
    entity_t entity, archetype& target,
    [[maybe_unused]] add_components_t<Added...>, Components&&... components) {
    auto tuple = std::forward_as_tuple(std::forward<Components>(components)...);
    _transfer(
        entity, target,
        [&target, &tuple](size_type kind, size_type index, _hash_type hash) {
            target.template _construct_added_from_tuple<
                std::remove_cvref_t<Added>...>(kind, index, hash, tuple);
        });
}

} // namespace neutecs

// NOLINTEND(modernize-avoid-c-arrays)
// NOLINTEND(cppcoreguidelines-avoid-c-arrays)
// NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)
