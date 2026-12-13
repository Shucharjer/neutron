#pragma once
#ifndef ATOM_USES_MODULES
    #include <cstddef>
    #include <memory>
    #include <type_traits>
#endif
#include "neutron/detail/lockfree/hardware_destructive_interference_size.hpp"

namespace neutron {

template <typename T>
class alignas(hdi_size) _lockfree_block {
public:
    template <typename... Args>
    void construct(Args&&... args) noexcept(
        std::is_nothrow_constructible_v<T, Args...>) {
        std::construct_at(
            reinterpret_cast<T*>(bytes_), std::forward<Args>(args)...);
    }

    auto as_element() noexcept -> T* {
        return std::launder(reinterpret_cast<T*>(bytes_));
    }

    auto as_element() const noexcept -> const T* {
        return std::launder(reinterpret_cast<const T*>(bytes_));
    }

    void destroy() noexcept { std::destroy_at(as_element()); }

private:
    std::byte bytes_[sizeof(T)]; // NOLINT
};

} // namespace neutron
