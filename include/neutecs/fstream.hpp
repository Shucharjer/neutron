#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/fstream/file_map.hpp"
    #include "neutecs/detail/fstream/file_mapping.hpp"
    #include "neutecs/detail/fstream/file_window.hpp"
    #include "neutecs/detail/fstream/fmbuf.hpp"
    #include "neutecs/detail/fstream/fmstream.hpp"
    #include "neutecs/detail/fstream/ifmstream.hpp"
    #include "neutecs/detail/fstream/is_string.hpp"
    #include "neutecs/detail/fstream/ofmstream.hpp"
#endif

// IWYU pragma: end_exports
