#pragma once
// IWYU pragma: begin_exports

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else
    #include "neutecs/detail/metafn/append.hpp"
    #include "neutecs/detail/metafn/at.hpp"
    #include "neutecs/detail/metafn/cat.hpp"
    #include "neutecs/detail/metafn/combine.hpp"
    #include "neutecs/detail/metafn/convert.hpp"
    #include "neutecs/detail/metafn/dedup.hpp"
    #include "neutecs/detail/metafn/definition.hpp"
    #include "neutecs/detail/metafn/differ.hpp"
    #include "neutecs/detail/metafn/element.hpp"
    #include "neutecs/detail/metafn/empty.hpp"
    #include "neutecs/detail/metafn/erase.hpp"
    #include "neutecs/detail/metafn/export.hpp"
    #include "neutecs/detail/metafn/expose.hpp"
    #include "neutecs/detail/metafn/filter.hpp"
    #include "neutecs/detail/metafn/first_last.hpp"
    #include "neutecs/detail/metafn/from.hpp"
    #include "neutecs/detail/metafn/has.hpp"
    #include "neutecs/detail/metafn/insert_inplace.hpp"
    #include "neutecs/detail/metafn/make.hpp"
    #include "neutecs/detail/metafn/pop.hpp"
    #include "neutecs/detail/metafn/rebind.hpp"
    #include "neutecs/detail/metafn/requires.hpp"
    #include "neutecs/detail/metafn/same.hpp"
    #include "neutecs/detail/metafn/select.hpp"
    #include "neutecs/detail/metafn/size.hpp"
    #include "neutecs/detail/metafn/sort.hpp"
    #include "neutecs/detail/metafn/specific.hpp"
    #include "neutecs/detail/metafn/split.hpp"
    #include "neutecs/detail/metafn/substitute.hpp"
#endif

// IWYU pragma: end_exports
