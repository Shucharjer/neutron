// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
    #include <type_traits>
#endif
#include "neutron/detail/containers/small_vector_impl.hpp"

// NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic)
// NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays)
// NOLINTBEGIN(modernize-avoid-c-arrays)

namespace neutron {

// NOLINTBEGIN(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)
// NOLINTBEGIN(cppcoreguidelines-pro-bounds-constant-array-index)
template <unfancy_byte_allocator Alloc>
template <typename Buffers, typename Operations>
inline ATOM_CONSTEXPR_SINCE_CXX26 void archetype<Alloc>::_grow(
    Buffers& next, size_type capacity, const Operations& ops) {
    changes_.grow(capacity);
    const auto count = next.size();
    size_type copied = 0;
    auto guard       = make_exception_guard([&]() noexcept {
        for (size_type i = 0; i < count; ++i) {
            if (next[i] == nullptr || next[i] == storage_[i]) {
                continue;
            }
            if (i < copied && ops.relocations[i] == nullptr) {
                ops.dtors[i](alloc_, next[i], 0, size_);
            }
            ops.deallocs[i](alloc_, next[i], capacity, capacity_);
        }
    });
    for (size_type i = 0; i < count; ++i) {
        next[i] = ops.allocs[i](alloc_, storage_[i], capacity_, capacity);
    }
    for (; copied < count; ++copied) {
        if (ops.relocations[copied] == nullptr) {
            ops.mov_ctors[copied](
                alloc_, storage_[copied], 0, next[copied], 0, size_);
        }
    }
    guard.dismiss();
    for (size_type i = 0; i < count; ++i) {
        if (next[i] == storage_[i]) {
            continue;
        }
        if (ops.relocations[i] == nullptr) {
            ops.dtors[i](alloc_, storage_[i], 0, size_);
        } else {
            ops.relocations[i](alloc_, storage_[i], next[i], size_);
        }
        ops.deallocs[i](alloc_, storage_[i], capacity_, capacity_);
        storage_[i] = next[i];
    }
    capacity_ = capacity;
}
// NOLINTEND(cppcoreguidelines-pro-bounds-constant-array-index)
// NOLINTEND(cppcoreguidelines-pro-bounds-avoid-unchecked-container-access)

template <unfancy_byte_allocator Alloc>
template <component... Components>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_relocate_as(size_type capacity) {
    using table = type_list_rebind_t<
        _kind_table,
        hash_list_t<type_list<std::remove_cvref_t<Components>...>>>;
    std::array<void*, sizeof...(Components)> next{};
    _grow(next, capacity, table{});
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_relocate(size_type capacity) {
    if (relocate_fn_ != nullptr) {
        relocate_fn_(this, capacity);
        return;
    }

    struct operations {
        _alloc_fn* allocs;
        _dealloc_fn* deallocs;
        _relocate_fn* relocations;
        _mov_ctor_fn* mov_ctors;
        _dtor_fn* dtors;
    };
    small_vector<void*, 64, _allocator_t<void*>> next(
        kinds_, nullptr, _allocator_t<void*>{ alloc_ });
    _grow(
        next, capacity,
        operations{ allocs_, deallocs_, relocations_, mov_ctors_, dtors_ });
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_ensure_capacity_for_one() {
    const auto next_size = size_ + 1;
    size_type reserve_to = capacity_;
    if (next_size > capacity_) [[unlikely]] {
        const auto grow_to =
            (std::max)(next_size,
                       capacity_ == 0 ? initial_capacity : capacity_ << 1U);
        _relocate(grow_to);
        reserve_to = grow_to;
    } else if (reserve_to < next_size) {
        reserve_to = next_size;
    }

    if (entity2index_.capacity() < reserve_to) {
        entity2index_.reserve(reserve_to);
    }
    if (index2entity_.capacity() < reserve_to) {
        index2entity_.reserve(reserve_to);
    }
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void archetype<Alloc>::_destroy_prefix(
    size_type kind_count, size_type index, size_type rows) noexcept {
    for (size_type kind = 0; kind < kind_count; ++kind) {
        dtors_[kind](alloc_, storage_[kind], index, rows);
    }
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_rollback_appended(size_type original_size) noexcept {
    const auto appended = size_ - original_size;
    if (appended == 0) {
        return;
    }

    _destroy_prefix(kinds_, original_size, appended);
    while (size_ > original_size) {
        entity2index_.erase(index2entity_.back());
        index2entity_.pop_back();
        --size_;
    }
}

template <unfancy_byte_allocator Alloc>
template <typename OnRollback>
inline ATOM_CONSTEXPR_SINCE_CXX26 void archetype<Alloc>::_rollback_appended(
    size_type original_size, OnRollback& on_rollback) noexcept {
    static_assert(
        std::is_nothrow_invocable_v<OnRollback&, entity_t>,
        "rollback hooks must be noexcept");

    for (size_type index = size_; index != original_size; --index) {
        on_rollback(index2entity_.data()[index - 1]);
    }
    _rollback_appended(original_size);
}

template <unfancy_byte_allocator Alloc>
template <typename OnRollback>
constexpr void archetype<Alloc>::_rollback_staged_entities(
    size_type original_size, OnRollback& on_rollback) noexcept {
    static_assert(
        std::is_nothrow_invocable_v<OnRollback&, entity_t>,
        "rollback hooks must be noexcept");

    while (index2entity_.size() > original_size) {
        on_rollback(index2entity_.back());
        entity2index_.erase(index2entity_.back());
        index2entity_.pop_back();
    }
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void archetype<Alloc>::reserve(size_type n) {
    entity2index_.reserve(n);
    index2entity_.reserve(n);
    if (capacity_ >= n) {
        return;
    }

    _relocate(n);
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void archetype<Alloc>::clear() {
    _destroy_prefix(kinds_, 0, size_);
    index2entity_.clear();
    entity2index_.clear();
    changes_.clear();
    size_ = 0;
}

} // namespace neutron

// NOLINTEND(modernize-avoid-c-arrays)
// NOLINTEND(cppcoreguidelines-avoid-c-arrays)
// NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)
