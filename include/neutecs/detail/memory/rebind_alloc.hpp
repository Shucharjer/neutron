// IWYU pragma: private, include <neutecs/memory.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <memory>
#endif
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <typename Alloc, typename Ty>
struct rebind_alloc {
    using type = std::allocator_traits<Alloc>::template rebind_alloc<Ty>;
};

ATOM_EXPORT template <typename Alloc, typename Ty>
using rebind_alloc_t = rebind_alloc<Alloc, Ty>::type;

} // namespace neutecs
