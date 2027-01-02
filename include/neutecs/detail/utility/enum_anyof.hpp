#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <type_traits>
    #include <utility> // IWYU pragma: keep, for initializer_list
#endif
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <typename Enum>
constexpr bool enum_anyof(Enum val, std::initializer_list<Enum> list) noexcept {
    using underlying_t = std::underlying_type_t<Enum>;
    underlying_t vals  = 0;
    for (auto val : list) {
        vals |= static_cast<underlying_t>(val);
    }
    return (static_cast<underlying_t>(val) & vals) != 0;
}

} // namespace neutecs
