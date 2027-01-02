#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/type_traits/is_convertible_to_function_pointer.hpp"
    #include "neutecs/detail/type_traits/is_function_pointer.hpp"
    #include "neutecs/detail/type_traits/member_function_traits.hpp"
    #include "neutecs/detail/type_traits/same_constness.hpp"
    #include "neutecs/detail/type_traits/same_cv.hpp"
    #include "neutecs/detail/type_traits/same_cvref.hpp"
#endif

// IWYU pragma: end_exports
