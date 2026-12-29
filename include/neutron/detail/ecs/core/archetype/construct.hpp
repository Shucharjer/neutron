// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <memory>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/memory/allocate_guard.hpp"

// NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic)
// NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays)
// NOLINTBEGIN(modernize-avoid-c-arrays)

namespace neutron {

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_allocate_kinds(size_type count) {
    auto guard = make_allocate_guard<
        _hash_type, _relocate_fn, _alloc_fn, _dealloc_fn, _ctor_fn,
        _cpy_ctor_fn, _mov_ctor_fn, _mov_assign_fn, _dtor_fn, void*>(
        count, alloc_);
    apply_allocation(
        guard, hash_list_, relocations_, allocs_, deallocs_, ctors_, cpy_ctors_,
        mov_ctors_, mov_assigns_, dtors_, storage_);
    kinds_ = count;
    for (size_type i = 0; i < count; ++i) {
        std::construct_at(storage_ + i, nullptr);
    }
}

template <unfancy_byte_allocator Alloc>
template <typename Table>
constexpr void
    archetype<Alloc>::_set_kind(size_type kind, size_type index) noexcept {
    std::construct_at(hash_list_ + kind, Table::hashes.data()[index]);
    std::construct_at(relocations_ + kind, Table::relocations.data()[index]);
    std::construct_at(allocs_ + kind, Table::allocs.data()[index]);
    std::construct_at(deallocs_ + kind, Table::deallocs.data()[index]);
    std::construct_at(ctors_ + kind, Table::ctors.data()[index]);
    std::construct_at(cpy_ctors_ + kind, Table::cpy_ctors.data()[index]);
    std::construct_at(mov_ctors_ + kind, Table::mov_ctors.data()[index]);
    std::construct_at(mov_assigns_ + kind, Table::mov_assigns.data()[index]);
    std::construct_at(dtors_ + kind, Table::dtors.data()[index]);
}

template <unfancy_byte_allocator Alloc>
constexpr void archetype<Alloc>::_copy_kind(
    size_type kind, const archetype& that, size_type index) noexcept {
    std::construct_at(hash_list_ + kind, that.hash_list_[index]);
    std::construct_at(relocations_ + kind, that.relocations_[index]);
    std::construct_at(allocs_ + kind, that.allocs_[index]);
    std::construct_at(deallocs_ + kind, that.deallocs_[index]);
    std::construct_at(ctors_ + kind, that.ctors_[index]);
    std::construct_at(cpy_ctors_ + kind, that.cpy_ctors_[index]);
    std::construct_at(mov_ctors_ + kind, that.mov_ctors_[index]);
    std::construct_at(mov_assigns_ + kind, that.mov_assigns_[index]);
    std::construct_at(dtors_ + kind, that.dtors_[index]);
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_allocate_columns(size_type capacity) {
    for (size_type i = 0; i < kinds_; ++i) {
        storage_[i] = allocs_[i](alloc_, nullptr, 0, capacity);
    }
}

template <unfancy_byte_allocator Alloc>
template <typename T>
inline ATOM_CONSTEXPR_SINCE_CXX20 void // NOLINT, GCC13 may not inline
    archetype<Alloc>::_deallocate_meta(T* ptr) noexcept {
    _allocator_t<T> alloc{ alloc_ };
    std::allocator_traits<_allocator_t<T>>::deallocate(alloc, ptr, kinds_);
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 void
    archetype<Alloc>::_release(size_type capacity) noexcept {
    if (storage_ == nullptr) {
        return;
    }

    for (size_type i = 0; i < kinds_; ++i) {
        if (storage_[i] != nullptr) {
            deallocs_[i](alloc_, storage_[i], capacity, 0);
        }
    }
    _deallocate_meta(hash_list_);
    _deallocate_meta(relocations_);
    _deallocate_meta(allocs_);
    _deallocate_meta(deallocs_);
    _deallocate_meta(ctors_);
    _deallocate_meta(cpy_ctors_);
    _deallocate_meta(mov_ctors_);
    _deallocate_meta(mov_assigns_);
    _deallocate_meta(dtors_);
    _deallocate_meta(storage_);
    storage_ = nullptr;
    kinds_   = 0;
}

template <unfancy_byte_allocator Alloc>
template <component... Components, typename Al>
requires(sizeof...(Components) != 0)
ATOM_CONSTEXPR_SINCE_CXX26 archetype<Alloc>::archetype(
    immediately_t, type_list<Components...>, const Al& alloc)
    : relocate_fn_([](archetype* self, size_type capacity) {
          self->template _relocate_as<Components...>(capacity);
      }),
      alloc_(alloc), hash_(make_array_hash<type_list<Components...>>()),
      entity2index_(alloc), index2entity_(alloc) {
    using table = _kind_table<Components...>;

    _allocate_kinds(table::count);
    auto guard = make_exception_guard([this]() noexcept {
        _release(initial_capacity);
    });
    for (size_type i = 0; i < table::count; ++i) {
        _set_kind<table>(i, i);
    }
    _allocate_columns(initial_capacity);
    capacity_ = initial_capacity;
    guard.dismiss();
}

template <unfancy_byte_allocator Alloc>
template <component... Components, typename Al>
requires(sizeof...(Components) != 0)
ATOM_CONSTEXPR_SINCE_CXX26
    archetype<Alloc>::archetype(type_spreader<Components...>, const Al& alloc)
    : archetype(immediately, hash_list_t<type_list<Components...>>{}, alloc) {}

template <unfancy_byte_allocator Alloc>
template <component... Components>
ATOM_CONSTEXPR_SINCE_CXX26 archetype<Alloc>::archetype(
    const archetype& that, add_components_t<Components...>)
    : alloc_(that.alloc_), entity2index_(that.alloc_),
      index2entity_(that.alloc_) {
    using table = type_list_rebind_t<
        _kind_table,
        hash_list_t<type_list<std::remove_cvref_t<Components>...>>>;
    constexpr auto& added = table::hashes;
    const auto* const own = that.hash_list_;
    const size_type kinds = that.kinds_;

    // Merge the two sorted lists: first count, then fill.
    auto merge = [&](auto&& keep_own, auto&& keep_added) {
        size_type i = 0;
        size_type j = 0;
        size_type k = 0;
        while (i < kinds || j < added.size()) {
            if (j == added.size() || (i < kinds && own[i] < added.data()[j])) {
                keep_own(k++, i++);
            } else if (i == kinds || added.data()[j] < own[i]) {
                keep_added(k++, j++);
            } else {
                keep_own(k++, i++);
                ++j;
            }
        }
        return k;
    };
    auto ignore = [](size_type, size_type) noexcept {
    };

    _allocate_kinds(merge(ignore, ignore));
    auto guard = make_exception_guard([this]() noexcept {
        _release(initial_capacity);
    });
    merge(
        [this, &that](size_type k, size_type i) noexcept {
            _copy_kind(k, that, i);
        },
        [this](size_type k, size_type j) noexcept {
            _set_kind<table>(k, j);
        });
    _allocate_columns(initial_capacity);
    capacity_ = initial_capacity;          // NOLINT
    hash_     = hash_combine(hash_list()); // NOLINT
    guard.dismiss();
}

template <unfancy_byte_allocator Alloc>
template <component... Components>
ATOM_CONSTEXPR_SINCE_CXX26 archetype<Alloc>::archetype(
    const archetype& that, remove_components_t<Components...>)
    : alloc_(that.alloc_), entity2index_(that.alloc_),
      index2entity_(that.alloc_) {
    constexpr auto removed =
        make_hash_array<type_list<std::remove_cvref_t<Components>...>>();
    const auto* const own = that.hash_list_;
    const size_type kinds = that.kinds_;

    auto filter = [&](auto&& keep) {
        size_type j = 0;
        size_type k = 0;
        for (size_type i = 0; i < kinds; ++i) {
            while (j < removed.size() && removed.data()[j] < own[i]) {
                ++j;
            }
            if (j == removed.size() || removed.data()[j] != own[i]) {
                keep(k++, i);
            }
        }
        return k;
    };

    _allocate_kinds(filter([](size_type, size_type) noexcept {
    }));
    auto guard = make_exception_guard([this]() noexcept {
        _release(initial_capacity);
    });
    filter([this, &that](size_type k, size_type i) noexcept {
        _copy_kind(k, that, i);
    });
    _allocate_columns(initial_capacity);
    capacity_ = initial_capacity;          // NOLINT
    hash_     = hash_combine(hash_list()); // NOLINT
    guard.dismiss();
}

template <unfancy_byte_allocator Alloc>
ATOM_CONSTEXPR_SINCE_CXX26 archetype<Alloc>::archetype(const archetype& that)
    : archetype(
          that, allocator_traits::select_on_container_copy_construction(
                    that.alloc_)) {}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 archetype<Alloc>::archetype(
    const archetype& that, const allocator_type& alloc)
    : relocate_fn_(that.relocate_fn_), alloc_(alloc), size_(that.size_),
      capacity_(that.capacity_), hash_(that.hash_),
      entity2index_(
          that.entity2index_.begin(), that.entity2index_.end(), alloc),
      index2entity_(that.index2entity_, alloc), changes_(that.changes_, alloc) {
    _allocate_kinds(that.kinds_);
    size_type copied = 0;
    auto guard       = make_exception_guard([&]() noexcept {
        _destroy_prefix(copied, 0, size_);
        _release(capacity_);
    });
    for (size_type kind = 0; kind < kinds_; ++kind) {
        _copy_kind(kind, that, kind);
    }
    _allocate_columns(capacity_);
    if (size_ != 0) {
        for (; copied < kinds_; ++copied) {
            cpy_ctors_[copied](
                alloc_, storage_[copied], that.storage_[copied], size_);
        }
    }
    guard.dismiss();
}

template <unfancy_byte_allocator Alloc>
inline ATOM_CONSTEXPR_SINCE_CXX26 archetype<Alloc>&
    archetype<Alloc>::operator=(const archetype& that) {
    if (this == &that) {
        return *this;
    }
    constexpr bool propagate =
        allocator_traits::propagate_on_container_copy_assignment::value;
    archetype copy(that, propagate ? that.alloc_ : alloc_);
    std::destroy_at(this);
    return *std::construct_at(this, std::move(copy)); // NOLINT, complixity
}

template <unfancy_byte_allocator Alloc>
ATOM_CONSTEXPR_SINCE_CXX20
    archetype<Alloc>::archetype(archetype&& that) noexcept
    : relocate_fn_(that.relocate_fn_), alloc_(that.alloc_),
      hash_list_(std::exchange(that.hash_list_, nullptr)),
      relocations_(std::exchange(that.relocations_, nullptr)),
      allocs_(std::exchange(that.allocs_, nullptr)),
      deallocs_(std::exchange(that.deallocs_, nullptr)),
      ctors_(std::exchange(that.ctors_, nullptr)),
      cpy_ctors_(std::exchange(that.cpy_ctors_, nullptr)),
      mov_ctors_(std::exchange(that.mov_ctors_, nullptr)),
      mov_assigns_(std::exchange(that.mov_assigns_, nullptr)),
      dtors_(std::exchange(that.dtors_, nullptr)),
      storage_(std::exchange(that.storage_, nullptr)),
      kinds_(std::exchange(that.kinds_, 0)),
      size_(std::exchange(that.size_, 0)),
      capacity_(std::exchange(that.capacity_, 0)),
      hash_(std::exchange(that.hash_, 0)),
      entity2index_(std::move(that.entity2index_)),
      index2entity_(std::move(that.index2entity_)),
      changes_(std::move(that.changes_)) {}

template <unfancy_byte_allocator Alloc>
ATOM_CONSTEXPR_SINCE_CXX26 archetype<Alloc>::~archetype() noexcept {
    _destroy_prefix(kinds_, 0, size_);
    _release(capacity_);
}

} // namespace neutron

// NOLINTEND(modernize-avoid-c-arrays)
// NOLINTEND(cppcoreguidelines-avoid-c-arrays)
// NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)
