// IWYU pragma: private, include <neutron/memory.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstddef>
    #include <memory>
    #include <new>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/concepts/allocator.hpp"
#include "neutron/detail/utility/completion_guard.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <
    std_simple_allocator Alloc,
    typename SizeT = std::allocator_traits<Alloc>::size_type>
ATOM_CONSTEXPR_SINCE_CXX20 auto allocate(Alloc& alloc, SizeT n = 1) noexcept(
    noexcept(std::allocator_traits<Alloc>::allocate(alloc, n))) {
    return std::allocator_traits<Alloc>::allocate(alloc, n);
}

ATOM_EXPORT template <
    std_simple_allocator Alloc, typename... Args,
    typename Ty      = std::allocator_traits<Alloc>::value_type,
    typename Pointer = std::allocator_traits<Alloc>::pointer>
ATOM_CONSTEXPR_SINCE_CXX20 void uninitialized_construct_using_allocator(
    Alloc& alloc, Pointer ptr,
    Args&&... args) noexcept(noexcept(std::
                                          uninitialized_construct_using_allocator(
                                              std::to_address(ptr), alloc,
                                              std::forward<Args>(args)...))) {
    std::uninitialized_construct_using_allocator(
        std::to_address(ptr), alloc, std::forward<Args>(args)...);
}

ATOM_EXPORT template <
    std_simple_allocator Alloc,
    typename Ty      = std::allocator_traits<Alloc>::value_type,
    typename Pointer = std::allocator_traits<Alloc>::pointer>
ATOM_CONSTEXPR_SINCE_CXX20 void
    destroy(Alloc& alloc, Pointer ptr) noexcept(noexcept(
        std::allocator_traits<Alloc>::destroy(alloc, std::to_address(ptr)))) {
    std::allocator_traits<Alloc>::destroy(alloc, std::to_address(ptr));
}

ATOM_EXPORT template <
    std_simple_allocator Alloc,
    typename Pointer = std::allocator_traits<Alloc>::pointer>
ATOM_CONSTEXPR_SINCE_CXX20 void
    deallocate(Alloc& alloc, Pointer ptr, std::size_t n = 1) noexcept {
    return std::allocator_traits<Alloc>::deallocate(alloc, ptr, n);
}

namespace _using_allocator {

template <bool Nothrow, typename Alloc, typename Pointer, typename SizeT>
constexpr auto _rollback(Alloc& alloc, Pointer ptr, SizeT& count) noexcept {
    return make_exception_guard<Nothrow>([&alloc, ptr, &count]() noexcept {
        while (count != 0) {
            std::allocator_traits<Alloc>::destroy(
                alloc, std::to_address(ptr + --count));
        }
    });
}

} // namespace _using_allocator

ATOM_EXPORT template <
    std_simple_allocator Alloc,
    typename Ty      = std::allocator_traits<Alloc>::value_type,
    typename Pointer = std::allocator_traits<Alloc>::pointer,
    typename SizeT   = std::allocator_traits<Alloc>::size_type>
ATOM_CONSTEXPR_SINCE_CXX20 Pointer
    uninitialized_value_construct_n_using_allocator(Alloc& alloc, Pointer ptr, SizeT count) noexcept(
        std::is_pointer_v<Pointer> &&
        noexcept(std::allocator_traits<Alloc>::construct(
            alloc, std::to_address(ptr)))) {
    constexpr bool nothrow =
        noexcept(neutron::uninitialized_value_construct_n_using_allocator(
            alloc, ptr, count));
    SizeT done = 0;
    auto guard = _using_allocator::_rollback<nothrow>(alloc, ptr, done);
    for (; done != count; ++done) {
        std::allocator_traits<Alloc>::construct(
            alloc, std::to_address(ptr + done));
    }
    guard.dismiss();
    return ptr + count;
}

ATOM_EXPORT template <
    std_simple_allocator Alloc,
    typename Ty      = std::allocator_traits<Alloc>::value_type,
    typename Pointer = std::allocator_traits<Alloc>::pointer,
    typename SizeT   = std::allocator_traits<Alloc>::size_type>
ATOM_CONSTEXPR_SINCE_CXX20 Pointer
    uninitialized_default_construct_n_using_allocator(Alloc& alloc, Pointer ptr, SizeT count) noexcept(
        std::is_pointer_v<Pointer> &&
        (std::uses_allocator_v<Ty, Alloc>
             ? noexcept(
                   neutron::uninitialized_value_construct_n_using_allocator(
                       alloc, ptr, count))
             : std::is_nothrow_default_constructible_v<Ty>)) {
    if constexpr (std::uses_allocator_v<Ty, Alloc>) {
        return neutron::uninitialized_value_construct_n_using_allocator(
            alloc, ptr, count);
    } else {
        constexpr bool nothrow =
            noexcept(neutron::uninitialized_default_construct_n_using_allocator(
                alloc, ptr, count));
        SizeT done = 0;
        auto guard = make_exception_guard<nothrow>([&]() noexcept {
            while (done != 0) {
                std::destroy_at(std::to_address(ptr + --done));
            }
        });
        for (; done != count; ++done) {
            ::new (std::to_address(ptr + done)) Ty;
        }
        guard.dismiss();
        return ptr + count;
    }
}

ATOM_EXPORT template <
    std_simple_allocator Alloc,
    typename Ty      = std::allocator_traits<Alloc>::value_type,
    typename Pointer = std::allocator_traits<Alloc>::pointer,
    typename SizeT   = std::allocator_traits<Alloc>::size_type>
ATOM_CONSTEXPR_SINCE_CXX20 Pointer
    uninitialized_fill_n_using_allocator(Alloc& alloc, Pointer ptr, SizeT count, const Ty& value) noexcept(
        std::is_pointer_v<Pointer> &&
        noexcept(std::allocator_traits<Alloc>::construct(
            alloc, std::to_address(ptr), value))) {
    constexpr bool nothrow =
        noexcept(neutron::uninitialized_fill_n_using_allocator(
            alloc, ptr, count, value));
    SizeT done = 0;
    auto guard = _using_allocator::_rollback<nothrow>(alloc, ptr, done);
    for (; done != count; ++done) {
        std::allocator_traits<Alloc>::construct(
            alloc, std::to_address(ptr + done), value);
    }
    guard.dismiss();
    return ptr + count;
}

ATOM_EXPORT template <
    std_simple_allocator Alloc, typename InputIter,
    typename Ty      = std::allocator_traits<Alloc>::value_type,
    typename Pointer = std::allocator_traits<Alloc>::pointer,
    typename SizeT   = std::allocator_traits<Alloc>::size_type>
ATOM_CONSTEXPR_SINCE_CXX20 Pointer
    uninitialized_copy_using_allocator(Alloc& alloc, InputIter first, InputIter last, Pointer dst) noexcept(
        std::is_pointer_v<InputIter> && std::is_pointer_v<Pointer> &&
        noexcept(std::allocator_traits<Alloc>::construct(
            alloc, std::to_address(dst), *first))) {
    constexpr bool nothrow = noexcept(
        neutron::uninitialized_copy_using_allocator(alloc, first, last, dst));
    SizeT done = 0;
    auto guard = _using_allocator::_rollback<nothrow>(alloc, dst, done);
    for (; first != last; ++done, ++first) {
        std::allocator_traits<Alloc>::construct(
            alloc, std::to_address(dst + done), *first);
    }
    guard.dismiss();
    return dst + done;
}
ATOM_EXPORT template <
    std_simple_allocator Alloc,
    typename Ty        = std::allocator_traits<Alloc>::value_type,
    typename Pointer   = std::allocator_traits<Alloc>::pointer,
    typename InputIter = Pointer,
    typename SizeT     = std::allocator_traits<Alloc>::size_type>
ATOM_CONSTEXPR_SINCE_CXX20 Pointer
    uninitialized_copy_n_using_allocator(Alloc& alloc, InputIter src, SizeT n, Pointer dst) noexcept(
        std::is_pointer_v<InputIter> && std::is_pointer_v<Pointer> &&
        noexcept(std::allocator_traits<Alloc>::construct(
            alloc, std::to_address(dst), *src))) {
    using traits_t = std::allocator_traits<Alloc>;
    constexpr bool nothrow =
        noexcept(neutron::uninitialized_copy_n_using_allocator(
            alloc, std::move(src), n, dst));
    SizeT curr = 0;
    auto guard = _using_allocator::_rollback<nothrow>(alloc, dst, curr);
    for (; curr != n; ++curr, ++src) {
        traits_t::construct(alloc, std::to_address(dst + curr), *src);
    }
    guard.dismiss();
    return dst + n;
}

ATOM_EXPORT template <
    std_simple_allocator Alloc,
    typename Ty        = std::allocator_traits<Alloc>::value_type,
    typename Pointer   = std::allocator_traits<Alloc>::pointer,
    typename InputIter = Pointer,
    typename SizeT     = std::allocator_traits<Alloc>::size_type>
ATOM_CONSTEXPR_SINCE_CXX20 Pointer
    uninitialized_move_n_using_allocator(Alloc& alloc, InputIter src, SizeT n, Pointer dst) noexcept(
        std::is_pointer_v<InputIter> && std::is_pointer_v<Pointer> &&
        noexcept(std::allocator_traits<Alloc>::construct(
            alloc, std::to_address(dst), std::move(*src)))) {
    using traits_t = std::allocator_traits<Alloc>;
    constexpr bool nothrow =
        noexcept(neutron::uninitialized_move_n_using_allocator(
            alloc, std::move(src), n, dst));
    SizeT curr = 0;
    auto guard = _using_allocator::_rollback<nothrow>(alloc, dst, curr);
    for (; curr != n; ++curr, ++src) {
        traits_t::construct(
            alloc, std::to_address(dst + curr), std::move(*src));
    }
    guard.dismiss();
    return dst + n;
}

ATOM_EXPORT template <
    std_simple_allocator Alloc,
    typename Ty      = std::allocator_traits<Alloc>::value_type,
    typename Pointer = std::allocator_traits<Alloc>::pointer,
    typename SizeT   = std::allocator_traits<Alloc>::size_type>
ATOM_CONSTEXPR_SINCE_CXX20 Pointer
    uninitialized_move_if_noexcept_n_using_allocator(Alloc& alloc, Pointer src, SizeT n, Pointer dst) noexcept(
        std::is_pointer_v<Pointer> &&
        noexcept(std::allocator_traits<Alloc>::construct(
            alloc, std::to_address(dst), std::move_if_noexcept(*src)))) {
    if constexpr (
        std::is_nothrow_move_constructible_v<Ty> ||
        !std::is_copy_constructible_v<Ty>) {
        return uninitialized_move_n_using_allocator(alloc, src, n, dst);
    } else {
        return uninitialized_copy_n_using_allocator(
            alloc, static_cast<const Ty*>(std::to_address(src)), n, dst);
    }
}

} // namespace neutron
