// IWYU pragma: private, include <neutecs/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <cstdint>
    #include <memory>
    #include <ranges>
    #include <tuple>
    #include <type_traits>
    #include <utility>
#endif

// NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic)
// NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays)
// NOLINTBEGIN(modernize-avoid-c-arrays)

namespace neutecs {

template <unfancy_byte_allocator Alloc>
constexpr void archetype<Alloc>::_commit_rows(size_type count) noexcept {
    if (count != 0) {
        changes_.append(size_, count);
        size_ += count;
    }
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_stage_entity(entity_t entity) {
    entity2index_.try_emplace(entity, size_);
    auto guard = make_exception_guard([this, entity]() noexcept {
        entity2index_.erase(entity);
    });
    index2entity_.push_back(entity);
    guard.dismiss();
}

template <unfancy_byte_allocator Alloc>
constexpr void archetype<Alloc>::_unstage_entity(entity_t entity) noexcept {
    entity2index_.erase(entity);
    index2entity_.pop_back();
}

template <unfancy_byte_allocator Alloc>
template <typename Ty, typename Tup>
inline ATOM_CONSTEXPR_SINCE_CXX26 void archetype<Alloc>::_construct_from_tuple(
    void* column, size_type index, Tup&& tuple) {
    if constexpr (!std::is_empty_v<Ty>) {
        _allocator_t<Ty> allocator{ alloc_ };
        std::allocator_traits<_allocator_t<Ty>>::construct(
            allocator, _archetype::_row<Ty>(column, index),
            rmcvref_first<Ty>(std::forward<Tup>(tuple)));
    }
}

template <unfancy_byte_allocator Alloc>
template <component... Components, typename Tup>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_construct_row(type_list<Components...>, Tup&& tuple) {
    size_type finished = 0;
    auto guard         = make_exception_guard([&]() noexcept {
        _destroy_prefix(finished, size_);
    });
    ((_construct_from_tuple<Components>(
          storage_[finished], size_,
          std::forward<Tup>(tuple)), // NOLINT(bugprone-use-after-move)
      ++finished),
     ...);
    guard.dismiss();
}

template <unfancy_byte_allocator Alloc>
template <component... Components>
inline ATOM_CONSTEXPR_SINCE_CXX26 void archetype<Alloc>::_construct_rows(
    type_list<Components...>, size_type rows) {
    size_type finished = 0;
    auto guard         = make_exception_guard([&]() noexcept {
        _destroy_prefix(finished, size_, rows);
    });
    ((_kind<Components>::construct(alloc_, storage_[finished], size_, rows),
      ++finished),
     ...);
    guard.dismiss();
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 auto
    archetype<Alloc>::_emplace(entity_t entity) {
    if (size_ == capacity_) [[unlikely]] {
        _relocate(capacity_ << 1U);
    }
    _stage_entity(entity);
    auto guard = make_exception_guard([this, entity]() noexcept {
        _unstage_entity(entity);
    });
    _emplace_normally();
    guard.dismiss();
    _commit_rows(1);
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 auto archetype<Alloc>::_emplace_normally() {
    size_type idx = 0;
    // On throw, kinds [0, idx) were constructed at row `size_`.
    auto guard = make_exception_guard([this, &idx]() noexcept {
        for (size_type i = idx; i-- > 0;) {
            dtors_[i](alloc_, storage_[i], size_, 1);
        }
    });

    for (; idx < kinds_; ++idx) {
        ctors_[idx](alloc_, storage_[idx], size_, 1);
    }

    guard.dismiss();
}

template <unfancy_byte_allocator Alloc>
template <component... Components>
inline ATOM_CONSTEXPR_SINCE_CXX26 auto archetype<Alloc>::_emplace(
    entity_t entity, [[maybe_unused]] type_list<Components...>) {
    if (size_ == capacity_) [[unlikely]] {
        _relocate_as<Components...>(capacity_ << 1U);
    }
    _stage_entity(entity);
    auto guard = make_exception_guard([this, entity]() noexcept {
        _unstage_entity(entity);
    });
    _construct_rows(type_list<Components...>{}, 1);
    guard.dismiss();
    _commit_rows(1);
}

template <unfancy_byte_allocator Alloc>
template <
    compatible_range<entity_t> Rng, component... Components,
    typename BindEntity, typename UnbindEntity>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_emplace_with_entity_binding(
        Rng&& range, size_type append, type_list<Components...>,
        const BindEntity& bind_entity, const UnbindEntity& unbind_entity) {
    const auto currsize = size_;
    auto index          = currsize;
    auto guard =
        make_exception_guard([this, currsize, &unbind_entity]() noexcept {
            _rollback_staged_entities(currsize, unbind_entity);
        });
    for (entity_t entity : std::forward<Rng>(range)) {
        entity2index_.try_emplace(entity, index++);
        index2entity_.push_back(entity);
        bind_entity(entity);
    }

    _construct_rows(type_list<Components...>{}, append);
    guard.dismiss();
}

template <unfancy_byte_allocator Alloc>
template <
    compatible_range<entity_t> Rng, component... Components,
    typename BindEntity, typename UnbindEntity>
inline ATOM_CONSTEXPR_SINCE_CXX26 auto
    archetype<Alloc>::_emplace_with_entity_binding(
        Rng&& range, [[maybe_unused]] const type_list<Components...> tl,
        const BindEntity& bind_entity, const UnbindEntity& unbind_entity) {
    if constexpr (std::ranges::sized_range<Rng>) {
        const size_type append = std::ranges::size(range);
        const auto final_size  = size_ + append;
        entity2index_.reserve(final_size);
        index2entity_.reserve(final_size);
        if (final_size > capacity_) {
            _relocate_as<Components...>(
                (std::max)(final_size, capacity_ << 1U));
        }
        _emplace_with_entity_binding(
            std::forward<Rng>(range), append, tl, bind_entity, unbind_entity);
        _commit_rows(append);
    } else {
        const auto original_size = size_;
        auto guard               = make_exception_guard(
            [this, original_size, &unbind_entity]() noexcept {
                _rollback_appended(original_size, unbind_entity);
            });
        std::ranges::for_each(range, [this, &bind_entity](entity_t entity) {
            _ensure_capacity_for_one();
            _emplace(entity, type_list<Components...>{});
            bind_entity(entity);
        });
        guard.dismiss();
    }
}

template <unfancy_byte_allocator Alloc>
template <
    component... Components, compatible_range<entity_t> Rng,
    typename BindEntity, typename UnbindEntity>
inline ATOM_CONSTEXPR_SINCE_CXX26 auto
    archetype<Alloc>::_emplace_with_entity_binding(
        Rng&& range, const BindEntity& bind_entity,
        const UnbindEntity& unbind_entity) {
    using type_list = type_list<Components...>;
    using hash_list = hash_list_t<type_list>;
    _emplace_with_entity_binding(
        std::forward<Rng>(range), hash_list{}, bind_entity, unbind_entity);
}

template <unfancy_byte_allocator Alloc>
template <compatible_range<entity_t> Rng, component... Components>
inline ATOM_CONSTEXPR_SINCE_CXX26 auto archetype<Alloc>::_emplace(
    Rng&& range, [[maybe_unused]] const type_list<Components...> tl) {
    auto ignore_entity = [](entity_t) noexcept {
    };
    _emplace_with_entity_binding(
        std::forward<Rng>(range), tl, ignore_entity, ignore_entity);
}

template <unfancy_byte_allocator Alloc>
template <component... Components>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_emplace(entity_t entity, Components&&... comps) {
    if (size_ == capacity_) [[unlikely]] {
        _relocate_as<Components...>(capacity_ << 1U);
    }
    _stage_entity(entity);
    auto guard   = make_exception_guard([this, entity]() noexcept {
        _unstage_entity(entity);
    });
    using sorted = hash_list_t<type_list<std::remove_cvref_t<Components>...>>;
    _construct_row(
        sorted{}, std::forward_as_tuple(std::forward<Components>(comps)...));
    guard.dismiss();
    _commit_rows(1);
}

template <unfancy_byte_allocator Alloc>
template <component... Components, typename Tup>
inline ATOM_CONSTEXPR_SINCE_CXX26 void archetype<Alloc>::_emplace(
    entity_t entity, type_list<Components...>, Tup&& vals) {
    if (size_ == capacity_) [[unlikely]] {
        _relocate_as<Components...>(capacity_ << 1U);
    }
    _stage_entity(entity);
    auto guard = make_exception_guard([this, entity]() noexcept {
        _unstage_entity(entity);
    });
    _construct_row(type_list<Components...>{}, std::forward<Tup>(vals));
    guard.dismiss();
    _commit_rows(1);
}

template <unfancy_byte_allocator Alloc>
template <
    compatible_range<entity_t> Rng, typename BindEntity, typename UnbindEntity,
    component... Components>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_emplace_with_entity_binding(
        Rng&& range, const BindEntity& bind_entity,
        const UnbindEntity& unbind_entity, Components&&... components) {
    using sorted = hash_list_t<type_list<std::remove_cvref_t<Components>...>>;

    if constexpr (std::ranges::sized_range<Rng>) {
        const size_type append = std::ranges::size(range);
        const auto final_size  = size_ + append;
        entity2index_.reserve(final_size);
        index2entity_.reserve(final_size);
        if (final_size > capacity_) {
            _relocate_as<std::remove_cvref_t<Components>...>(
                (std::max)(final_size, capacity_ << 1U));
        }
    }

    auto tuple = std::forward_as_tuple(std::forward<Components>(components)...);
    const auto original_size = size_;
    auto guard =
        make_exception_guard([this, original_size, &unbind_entity]() noexcept {
            _rollback_appended(original_size, unbind_entity);
        });

    for (entity_t entity : std::forward<Rng>(range)) {
        if constexpr (!std::ranges::sized_range<Rng>) {
            _ensure_capacity_for_one();
        }
        _emplace(entity, sorted{}, tuple);
        bind_entity(entity);
    }

    guard.dismiss();
}

template <unfancy_byte_allocator Alloc>
template <compatible_range<entity_t> Rng, component... Components>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_emplace(Rng&& range, Components&&... components) {
    auto ignore_entity = [](entity_t) noexcept {
    };
    _emplace_with_entity_binding(
        std::forward<Rng>(range), ignore_entity, ignore_entity,
        std::forward<Components>(components)...);
}

template <unfancy_byte_allocator Alloc>
ATOM_ATTRS(ATOM_NODISCARD)
inline ATOM_CONSTEXPR_SINCE_CXX26
    auto archetype<Alloc>::emplace(entity_t entity) {
    _emplace(entity);
}

template <unfancy_byte_allocator Alloc>
template <component... Components>
ATOM_ATTRS(ATOM_NODISCARD)
inline ATOM_CONSTEXPR_SINCE_CXX26
    auto archetype<Alloc>::emplace(entity_t entity) {
    using type_list                       = type_list<Components...>;
    using hash_list                       = hash_list_t<type_list>;
    constexpr std::uint64_t combined_hash = make_array_hash<type_list>();
    ATOM_ASSUME(combined_hash == hash_);

    _emplace(entity, hash_list{});
}

template <unfancy_byte_allocator Alloc>
template <component... Components>
ATOM_ATTRS(ATOM_NODISCARD)
inline ATOM_CONSTEXPR_SINCE_CXX26 auto archetype<Alloc>::emplace(auto&& range)
requires compatible_range<decltype(range), entity_t>
{
    using type_list                       = type_list<Components...>;
    using hash_list                       = hash_list_t<type_list>;
    constexpr std::uint64_t combined_hash = make_array_hash<type_list>();
    ATOM_ASSERT(combined_hash == hash_);
    ATOM_ASSUME(combined_hash == hash_);

    _emplace(std::forward<decltype(range)>(range), hash_list{});
}

template <unfancy_byte_allocator Alloc>
template <component... Components>
ATOM_ATTRS(ATOM_NODISCARD)
inline ATOM_CONSTEXPR_SINCE_CXX26 auto archetype<Alloc>::emplace(
    entity_t entity, Components&&... components) {
    constexpr std::uint64_t combined_hash =
        make_array_hash<type_list<std::remove_cvref_t<Components>...>>();
    ATOM_ASSERT(combined_hash == hash_);
    ATOM_ASSUME(combined_hash == hash_);

    _emplace(entity, std::forward<Components>(components)...);
}

template <unfancy_byte_allocator Alloc>
template <component... Components>
ATOM_ATTRS(ATOM_NODISCARD)
inline ATOM_CONSTEXPR_SINCE_CXX26
    auto archetype<Alloc>::emplace(auto&& range, Components&&... components)
requires compatible_range<decltype(range), entity_t>
{
    constexpr std::uint64_t combined_hash =
        make_array_hash<type_list<std::remove_cvref_t<Components>...>>();
    ATOM_ASSERT(combined_hash == hash_);
    ATOM_ASSUME(combined_hash == hash_);

    _emplace(
        std::forward<decltype(range)>(range),
        std::forward<Components>(components)...);
}

} // namespace neutecs

// NOLINTEND(modernize-avoid-c-arrays)
// NOLINTEND(cppcoreguidelines-avoid-c-arrays)
// NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)
