// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <memory>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/concepts/allocator.hpp"
#include "neutron/detail/iterator/iter_wrapper.hpp"
#include "neutron/detail/memory/using_allocator.hpp"
#include "neutron/detail/utility/completion_guard.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

/**
 * @class anchor
 * @brief A specialized contiguous container designed for efficient data access
 * in type-erasure scenarios.
 *
 * The `anchor` class template manages a dynamically allocated array of objects
 * of type `Ty`. While functionally similar to `std::vector`, it is specifically
 * optimized for use as a query cache or view over an "archetype" of entities.
 *
 * @tparam Ty The type of the elements stored in the container.
 * @tparam Alloc The allocator type used for memory management. Defaults to
 * `std::allocator<Ty>`.
 *
 * @note **Key Difference from `std::vector`:**
 * Unlike `std::vector`, the `data()` method in `anchor` returns a reference to
 * the underlying pointer (`pointer const&`). This design ensures that even in
 * type-erased contexts, the user can obtain a stable reference to the data
 * buffer without dealing with raw pointer null checks or worrying about
 * reference validity in the same manner as standard pointers.
 * @note It is the internal implementation of `archetype` entity storage, so
 * some interface for a standard container would not be provided.
 */
ATOM_EXPORT template <
    typename Ty, std_simple_allocator Alloc = std::allocator<Ty>>
class anchor {
public:
    using value_type       = Ty;
    using allocator_type   = Alloc;
    using allocator_traits = std::allocator_traits<allocator_type>;
    using size_type        = allocator_traits::size_type;
    using difference_type  = allocator_traits::difference_type;
    using reference        = value_type&;
    using const_reference  = const value_type&;
    using pointer          = value_type*;
    using const_pointer    = const value_type*;
    using iterator         = _iter_wrapper<pointer>;
    using const_iterator   = _iter_wrapper<const_pointer>;

    static_assert(
        std::is_same_v<typename allocator_traits::pointer, pointer>,
        "anchor requires allocators with raw-pointer storage");

    constexpr anchor() noexcept(
        std::is_nothrow_default_constructible_v<Alloc>) = default;

    template <typename Al = Alloc>
    constexpr explicit anchor(const Al& alloc) noexcept(
        std::is_nothrow_constructible_v<allocator_type, const Al&>)
        : alloc_(alloc) {}

    constexpr anchor(const anchor& that)
    requires std::is_copy_constructible_v<value_type>
        : anchor(
              that, allocator_traits::select_on_container_copy_construction(
                        that.alloc_)) {}

    constexpr anchor(const anchor& that, const allocator_type& alloc)
    requires std::is_copy_constructible_v<value_type>
        : anchor(alloc) {
        if (!that.empty()) {
            data_     = allocator_traits::allocate(alloc_, that.size_);
            capacity_ = that.size_;
            _copy_elements(that, alloc_);
        }
    }

    constexpr auto operator=(const anchor& that) -> anchor&
    requires std::is_copy_constructible_v<value_type>
    {
        if (this == &that) {
            return *this;
        }
        constexpr bool propagate =
            allocator_traits::propagate_on_container_copy_assignment::value;
        if (that.size_ <= capacity_ && (!propagate || alloc_ == that.alloc_)) {
            if constexpr (propagate) {
                allocator_type next_alloc{ that.alloc_ };
                if (_assign_in_place(that, next_alloc)) {
                    alloc_ = that.alloc_;
                    return *this;
                }
            } else if (_assign_in_place(that, alloc_)) {
                return *this;
            }
        }
        anchor copy(that, propagate ? that.alloc_ : alloc_);
        _release_storage();
        if constexpr (propagate) {
            alloc_ = that.alloc_;
        }
        data_     = std::exchange(copy.data_, nullptr);
        size_     = std::exchange(copy.size_, 0);
        capacity_ = std::exchange(copy.capacity_, 0);
        return *this;
    }

    constexpr anchor(anchor&& that) noexcept(
        std::is_nothrow_move_constructible_v<allocator_type>)
        : alloc_(std::move(that.alloc_)), data_(that.data_), size_(that.size_),
          capacity_(that.capacity_) {
        that._reset_storage();
    }

    constexpr auto operator=(anchor&&) -> anchor& = delete;

    constexpr ~anchor() noexcept(std::is_nothrow_destructible_v<value_type>) {
        _release_storage();
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto get_allocator() const noexcept -> allocator_type {
        return alloc_;
    }

    /**
     * @brief Returns a reference to the internal data pointer.
     *
     * This function provides direct access to the underlying buffer.
     * It returns a reference to the pointer itself (`pointer const&`), allowing
     * for efficient pointer arithmetic and access in performance-critical paths
     * (e.g., type-erased queries) without the overhead of null checks.
     *
     * @return A const reference to the pointer pointing to the beginning of the
     * buffer.
     */
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto data() noexcept -> pointer const& { return data_; }

    /**
     * @brief Returns a reference to the internal data pointer (const version).
     *
     * @return A const reference to the pointer pointing to the beginning of the
     * buffer.
     */
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto data() const noexcept -> const_pointer const& {
        return data_;
    }

    ATOM_ATTRS(ATOM_NODISCARD) constexpr auto begin() noexcept -> iterator {
        return iterator{ data_ };
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto begin() const noexcept -> const_iterator {
        return const_iterator{ data_ };
    }

    ATOM_ATTRS(ATOM_NODISCARD) constexpr auto end() noexcept -> iterator {
        return iterator{ data_ + size_ };
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto end() const noexcept -> const_iterator {
        return const_iterator{ data_ + size_ };
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto size() const noexcept -> size_type { return size_; }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto capacity() const noexcept -> size_type { return capacity_; }

    ATOM_ATTRS(ATOM_NODISCARD) constexpr auto empty() const noexcept -> bool {
        return size_ == 0;
    }

    constexpr auto reserve(size_type count) -> void {
        if (count <= capacity_) {
            return;
        }

        pointer next = allocator_traits::allocate(alloc_, count);
        auto guard   = make_exception_guard([this, next, count]() noexcept {
            allocator_traits::deallocate(alloc_, next, count);
        });

        uninitialized_move_if_noexcept_n_using_allocator(
            alloc_, data_, size_, next);
        guard.dismiss();

        _destroy_n(data_, size_);
        _deallocate_storage();
        _set_data(next);
        capacity_ = count;
    }

    constexpr auto clear() noexcept -> void {
        _destroy_n(data_, size_);
        size_ = 0;
    }

    constexpr auto push_back(const value_type& value) -> void {
        emplace_back(value);
    }

    constexpr auto push_back(value_type&& value) -> void {
        emplace_back(std::move(value));
    }

    template <typename... Args>
    constexpr auto emplace_back(Args&&... args) -> reference {
        if (size_ == capacity_) {
            reserve(_growth_capacity(size_ + 1));
        }

        allocator_traits::construct(
            alloc_, data_ + size_, std::forward<Args>(args)...);
        ++size_;
        return back();
    }

    constexpr auto pop_back() -> void {
        --size_;
        allocator_traits::destroy(alloc_, data_ + size_);
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto operator[](size_type index) noexcept -> reference {
        return data_[index];
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto operator[](size_type index) const noexcept
        -> const_reference {
        return data_[index];
    }

    ATOM_ATTRS(ATOM_NODISCARD) constexpr auto back() noexcept -> reference {
        return data_[size_ - 1];
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto back() const noexcept -> const_reference {
        return data_[size_ - 1];
    }

private:
    constexpr bool _assign_in_place(const anchor& that, allocator_type& alloc) {
        const auto common = (std::min)(size_, that.size_);
        if constexpr (std::is_nothrow_copy_assignable_v<value_type>) {
            if (that.size_ < size_) {
                _destroy_n(data_ + common, size_ - common);
            } else if (that.size_ > size_) {
                uninitialized_copy_n_using_allocator(
                    alloc, that.data() + size_, that.size_ - size_,
                    data_ + size_);
            }
            std::copy_n(that.data(), common, data_);
            size_ = that.size_;
        } else {
            constexpr bool nothrow =
                (std::is_same_v<Alloc, std::allocator<Ty>> &&
                 std::is_nothrow_copy_constructible_v<Ty>) ||
                noexcept(uninitialized_copy_n_using_allocator(
                    alloc, that.data(), that.size_, data_));
            if (!nothrow && common != 0) {
                return false;
            }
            clear();
            _copy_elements(that, alloc);
        }
        return true;
    }

    constexpr void _copy_elements(const anchor& that, allocator_type& alloc) {
        if (!that.empty()) {
            uninitialized_copy_n_using_allocator(
                alloc, that.data(), that.size_, data_);
            size_ = that.size_;
        }
    }

    constexpr auto _set_data(pointer ptr) noexcept -> void { data_ = ptr; }

    constexpr auto _reset_storage() noexcept -> void {
        _set_data(nullptr);
        size_     = 0;
        capacity_ = 0;
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    static constexpr auto _growth_capacity(size_type min_capacity) noexcept
        -> size_type {
        if (min_capacity <= 1) [[unlikely]] {
            return 1;
        }

        const size_type doubled = min_capacity << 1;
        return (std::max)(doubled, min_capacity);
    }

    constexpr auto _destroy_n(pointer ptr, size_type count) noexcept -> void {
        if constexpr (
            !std::is_trivially_destructible_v<value_type> ||
            requires { alloc_.destroy(ptr); }) {
            for (size_type index = count; index > 0; --index) {
                allocator_traits::destroy(alloc_, ptr + (index - 1));
            }
        }
    }

    constexpr auto _deallocate_storage() noexcept -> void {
        if (data_ == nullptr) {
            return;
        }

        allocator_traits::deallocate(alloc_, data_, capacity_);
    }

    constexpr auto _release_storage() noexcept -> void {
        _destroy_n(data_, size_);
        _deallocate_storage();
        _reset_storage();
    }

    ATOM_NO_UNIQUE_ADDR allocator_type alloc_{};
    pointer data_{ nullptr };
    size_type size_{ 0 };
    size_type capacity_{ 0 };
};

} // namespace neutron
