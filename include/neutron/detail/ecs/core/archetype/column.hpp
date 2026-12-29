// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
    #include <cstddef>
    #include <cstring>
    #include <memory>
    #include <memory_resource> // IWYU pragma: keep, for std::pmr::polymorphic_allocator
    #include <stdexcept>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/concepts/allocator.hpp"
#include "neutron/detail/concepts/trivially_relocatible.hpp"
#include "neutron/detail/ecs/concepts/component.hpp"
#include "neutron/detail/memory/using_allocator.hpp"
#include "neutron/detail/metafn/rebind.hpp"
#include "neutron/detail/reflection/hash.hpp"
#include "neutron/detail/utility/macros.hpp"

/*! @cond TURN_OFF_DOXYGEN */

// NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic)
// NOLINTBEGIN(cppcoreguidelines-avoid-c-arrays)
// NOLINTBEGIN(modernize-avoid-c-arrays)

namespace neutron::_archetype {

inline constexpr std::size_t _initial_capacity = 64U;

// Component columns come from the archetype's allocator rebound to the
// element type, so the allocator sees the natural alignment of the component.

template <unfancy_allocator Alloc>
ATOM_ATTRS(ATOM_NODISCARD)
ATOM_CONSTEXPR_SINCE_CXX26 auto _allocate(Alloc alloc, std::size_t count)
    -> std::allocator_traits<Alloc>::pointer {
    return std::allocator_traits<Alloc>::allocate(alloc, count);
}

template <unfancy_allocator Alloc>
ATOM_CONSTEXPR_SINCE_CXX26 void _deallocate(
    Alloc alloc, typename std::allocator_traits<Alloc>::pointer ptr,
    std::size_t count) noexcept {
    std::allocator_traits<Alloc>::deallocate(alloc, ptr, count);
}

/// @brief Resolves a row in a flat column or a table of fixed-size blocks.
template <component T>
ATOM_ATTRS(ATOM_NODISCARD, ATOM_ALWAYS_INLINE, ATOM_NODEBUG)
inline ATOM_CONSTEXPR_SINCE_CXX26
    auto _row(void* column, std::size_t index) noexcept -> T* {
    constexpr auto limit = contiguous_limit_of<T>();
    if constexpr (limit == 0) {
        return static_cast<T*>(column) + index;
    } else {
        return static_cast<T**>(column)[index / limit] + (index % limit);
    }
}

struct change_access {
    static auto& table(auto& source) noexcept { return source.changes_; }
};

/// @brief Function pointer signatures for type-erased column operations.
///
/// Rows are addressed by index, so no untyped pointer arithmetic is needed.
template <unfancy_byte_allocator Alloc>
struct _kind_fn {
    using size_type = std::size_t;
    using alloc_fn  = void* (*)(const Alloc&, void*, size_type, size_type);
    using relocate_fn =
        void (*)(const Alloc&, void*, void*, size_type) noexcept;
    using dealloc_fn =
        void (*)(const Alloc&, void*, size_type, size_type) noexcept;
    using ctor_fn     = void (*)(const Alloc&, void*, size_type, size_type);
    using cpy_ctor_fn = void (*)(const Alloc&, void*, const void*, size_type);
    using mov_ctor_fn =
        void (*)(const Alloc&, void*, size_type, void*, size_type, size_type);
    using mov_assign_fn = void (*)(const Alloc&, void*, size_type, size_type);
    using dtor_fn =
        void (*)(const Alloc&, void*, size_type, size_type) noexcept;
};

/// @brief Type-erased column operations for a single component type `T`.
template <unfancy_byte_allocator Alloc, typename T>
struct _kind_ops {
    using size_type = std::size_t;

    template <typename Ty>
    using _allocator_t = rebind_alloc_t<Alloc, Ty>;

    using element_alloc = _allocator_t<T>;
    using traits        = std::allocator_traits<element_alloc>;

private:
    static constexpr size_type _blocks(size_type capacity) noexcept
    requires(contiguous_limit_of<T>() != 0)
    {
        constexpr auto limit = contiguous_limit_of<T>();
        return (capacity / limit) + (capacity % limit != 0);
    }

public:
    static ATOM_CONSTEXPR_SINCE_CXX26 void* allocate(
        const Alloc& alloc, void* old, size_type previous, size_type capacity) {
        constexpr auto limit = contiguous_limit_of<T>();
        if constexpr (std::is_empty_v<T>) {
            return nullptr;
        } else if constexpr (limit == 0) {
            return _allocate(_allocator_t<T>{ alloc }, capacity);
        } else {
            const auto kept  = _blocks(previous);
            const auto count = _blocks(capacity);
            if (kept == count) {
                return old;
            }
            auto** blocks = _allocate(_allocator_t<T*>{ alloc }, count);
            if (kept != 0) {
                std::uninitialized_copy_n(static_cast<T**>(old), kept, blocks);
            }
            auto i     = kept;
            auto guard = make_exception_guard([&]() noexcept {
                while (i > kept) {
                    _deallocate(_allocator_t<T>{ alloc }, blocks[--i], limit);
                }
                _deallocate(_allocator_t<T*>{ alloc }, blocks, count);
            });
            for (; i < count; ++i) {
                std::construct_at(
                    blocks + i, _allocate(_allocator_t<T>{ alloc }, limit));
            }
            guard.dismiss();
            return static_cast<void*>(blocks);
        }
    }

    /// @brief Retains the prefix shared with the other block table.
    static ATOM_CONSTEXPR_SINCE_CXX26 void deallocate(
        const Alloc& alloc, void* column, size_type capacity,
        size_type retained) noexcept {
        constexpr auto limit = contiguous_limit_of<T>();
        if constexpr (!std::is_empty_v<T>) {
            if constexpr (limit == 0) {
                _deallocate(
                    _allocator_t<T>{ alloc }, static_cast<T*>(column),
                    capacity);
            } else {
                auto** blocks    = static_cast<T**>(column);
                const auto count = _blocks(capacity);
                for (auto i = _blocks(retained); i < count; ++i) {
                    _deallocate(_allocator_t<T>{ alloc }, blocks[i], limit);
                }
                _deallocate(_allocator_t<T*>{ alloc }, blocks, count);
            }
        }
    }

    static ATOM_CONSTEXPR_SINCE_CXX26 void destroy(
        const Alloc& alloc, void* column, size_type first,
        size_type count) noexcept {
        if constexpr (
            !std::is_empty_v<T> && (!std::is_trivially_destructible_v<T> ||
                                    requires(element_alloc& allocator, T* ptr) {
                                        allocator.destroy(ptr);
                                    })) {
            element_alloc allocator{ alloc };
            while (count != 0) {
                traits::destroy(allocator, _row<T>(column, first + --count));
            }
        }
    }

    template <typename Init>
    static ATOM_CONSTEXPR_SINCE_CXX26 void initialize(
        const Alloc& alloc, void* column, size_type first, size_type count,
        Init init) {
        constexpr auto limit = contiguous_limit_of<T>();
        element_alloc allocator{ alloc };
        if constexpr (limit == 0) {
            init(allocator, _row<T>(column, first), first, count);
        } else {
            size_type done = 0;
            auto guard     = make_exception_guard([&]() noexcept {
                destroy(alloc, column, first, done);
            });
            while (done < count) {
                const auto index = first + done;
                const auto rows =
                    (std::min)(count - done, limit - (index % limit));
                init(allocator, _row<T>(column, index), index, rows);
                done += rows;
            }
            guard.dismiss();
        }
    }

    static ATOM_CONSTEXPR_SINCE_CXX26 void construct(
        const Alloc& alloc, void* column, size_type first, size_type count) {
        if constexpr (!std::is_empty_v<T>) {
            initialize(
                alloc, column, first, count,
                [](element_alloc& allocator, T* dst, size_type,
                   size_type rows) {
                    uninitialized_value_construct_n_using_allocator(
                        allocator, dst, rows);
                });
        }
    }

    static ATOM_CONSTEXPR_SINCE_CXX26 void copy_construct(
        const Alloc& alloc, void* dst, const void* src, size_type count) {
        if constexpr (std::is_empty_v<T>) {
            return;
        } else if constexpr (!std::is_copy_constructible_v<T>) {
            throw std::logic_error("archetype component is not copyable");
        } else {
            initialize(
                alloc, dst, 0, count,
                [src](
                    element_alloc& allocator, T* to, size_type index,
                    size_type rows) {
                    constexpr auto limit = contiguous_limit_of<T>();
                    const T* from; // NOLINT, assigned in constexpr-if
                    if constexpr (limit == 0) {
                        from = static_cast<const T*>(src);
                    } else {
                        from = static_cast<T* const*>(src)[index / limit];
                    }
                    uninitialized_copy_n_using_allocator(
                        allocator, from, rows, to);
                });
        }
    }

    static constexpr bool byte_relocatable =
        trivially_relocatible<T> &&
        (std::is_same_v<element_alloc, std::allocator<T>> ||
         (std::is_same_v<element_alloc, std::pmr::polymorphic_allocator<T>> &&
          !std::uses_allocator_v<T, element_alloc>));

    static constexpr bool nothrow_move =
        (std::is_same_v<element_alloc, std::allocator<T>> &&
         std::is_nothrow_move_constructible_v<T>) ||
        noexcept(traits::construct(
            std::declval<element_alloc&>(), std::declval<T*>(),
            std::declval<T&&>()));
    static constexpr bool copies = !std::is_empty_v<T> &&
                                   contiguous_limit_of<T>() == 0 &&
                                   !byte_relocatable && !nothrow_move;

    static ATOM_CONSTEXPR_SINCE_CXX26 void move_construct(
        const Alloc& alloc, void* src, size_type src_first, void* dst,
        size_type dst_first, size_type count) {
        if constexpr (!std::is_empty_v<T>) {
            element_alloc allocator{ alloc };
            auto* from = _row<T>(src, src_first);
            auto* to   = _row<T>(dst, dst_first);
            if constexpr (!nothrow_move && std::is_copy_constructible_v<T>) {
                uninitialized_copy_n_using_allocator(
                    allocator, static_cast<const T*>(from), count, to);
            } else {
                uninitialized_move_n_using_allocator(
                    allocator, from, count, to);
            }
        }
    }

    static ATOM_CONSTEXPR_SINCE_CXX26 void relocate(
        const Alloc& alloc, void* src, void* dst, size_type count) noexcept {
        if constexpr (
            !std::is_empty_v<T> && contiguous_limit_of<T>() == 0 && !copies) {
            if constexpr (byte_relocatable) {
                if (!std::is_constant_evaluated()) {
                    std::memcpy(dst, src, count * sizeof(T));
                    return;
                }
            }
            element_alloc allocator{ alloc };
            uninitialized_move_n_using_allocator(
                allocator, static_cast<T*>(src), count, static_cast<T*>(dst));
            destroy(alloc, src, 0, count);
        }
    }

    static ATOM_CONSTEXPR_SINCE_CXX26 void move_assign(
        const Alloc&, void* column, size_type dst,
        size_type src) noexcept(std::is_nothrow_move_assignable_v<T>) {
        if constexpr (!std::is_empty_v<T>) {
            *_row<T>(column, dst) = std::move(*_row<T>(column, src));
        }
    }
};

/// @brief Compile-time metadata of hash-sorted component kinds.
template <unfancy_byte_allocator Alloc, component... Components>
struct _kind_table {
    using fn                           = _kind_fn<Alloc>;
    static constexpr std::size_t count = sizeof...(Components);

    static constexpr std::array<hash_t, count> hashes{
        hash_of<Components>()...
    };
    static constexpr std::array<typename fn::relocate_fn, count> relocations{ (
        _kind_ops<Alloc, Components>::copies
            ? nullptr
            : &_kind_ops<Alloc, Components>::relocate)... };
    static constexpr std::array<typename fn::alloc_fn, count> allocs{
        &_kind_ops<Alloc, Components>::allocate...
    };
    static constexpr std::array<typename fn::dealloc_fn, count> deallocs{
        &_kind_ops<Alloc, Components>::deallocate...
    };
    static constexpr std::array<typename fn::ctor_fn, count> ctors{
        &_kind_ops<Alloc, Components>::construct...
    };
    static constexpr std::array<typename fn::cpy_ctor_fn, count> cpy_ctors{
        &_kind_ops<Alloc, Components>::copy_construct...
    };
    static constexpr std::array<typename fn::mov_ctor_fn, count> mov_ctors{
        &_kind_ops<Alloc, Components>::move_construct...
    };
    static constexpr std::array<typename fn::mov_assign_fn, count> mov_assigns{
        &_kind_ops<Alloc, Components>::move_assign...
    };
    static constexpr std::array<typename fn::dtor_fn, count> dtors{
        &_kind_ops<Alloc, Components>::destroy...
    };
};

} // namespace neutron::_archetype

// NOLINTEND(modernize-avoid-c-arrays)
// NOLINTEND(cppcoreguidelines-avoid-c-arrays)
// NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic)

/*! @endcond */
