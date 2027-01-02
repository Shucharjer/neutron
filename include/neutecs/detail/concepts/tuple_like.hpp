#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <tuple>
#endif
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <typename T>
concept tuple_like = requires {
    typename std::tuple_element_t<0, T>;
    typename std::tuple_size<T>;
};

} // namespace neutecs
