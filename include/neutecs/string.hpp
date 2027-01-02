#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/string/inplace_string.hpp"
    #include "neutecs/detail/string/short_string.hpp"
    #include "neutecs/detail/string/string_view_like.hpp"
    #include "neutecs/detail/string/tstring.hpp"
#endif

// IWYU pragma: end_exports
