// IWYU pragma: private, include <neutecs/reflection.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <memory>
    #include <type_traits>
#endif

/*! @cond TURN_OFF_DOXYGEN */
namespace neutecs::_refl_legacy {

template <typename Ty>
constexpr void
    wrapped_destroy(void* ptr) noexcept(std::is_nothrow_destructible_v<Ty>) {
    std::destroy_at(static_cast<Ty*>(ptr));
}

} // namespace neutecs::_refl_legacy
/*! @endcond */
