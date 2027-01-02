#pragma once

// IWYU pragma: begin_exports

#include "neutecs/detail/utility/macros.hpp"

#if ATOM_HAS_REFLECTION
    #include "neutecs/detail/reflection/meta/hash_of.hpp"
    #include "neutecs/detail/reflection/meta/member_count.hpp"
    #include "neutecs/detail/reflection/meta/member_names.hpp"
    #include "neutecs/detail/reflection/meta/member_offset.hpp"
    #include "neutecs/detail/reflection/meta/member_type.hpp"
    #include "neutecs/detail/reflection/meta/name_of.hpp"
    #include "neutecs/detail/reflection/meta/reserve.hpp"

#else
    #include "neutecs/detail/reflection/legacy/concepts.hpp"
    #include "neutecs/detail/reflection/legacy/destroy.hpp"
    #include "neutecs/detail/reflection/legacy/member_count.hpp"
    #include "neutecs/detail/reflection/legacy/member_names.hpp"
    #include "neutecs/detail/reflection/legacy/member_offset.hpp"
    #include "neutecs/detail/reflection/legacy/member_traits.hpp"
    #include "neutecs/detail/reflection/legacy/member_type.hpp"
    #include "neutecs/detail/reflection/legacy/reflected.hpp"
    #include "neutecs/detail/reflection/legacy/tuple_view.hpp"
    #include "neutecs/detail/reflection/legacy/user_macros.hpp"

namespace neutecs {

ATOM_EXPORT using _refl_legacy::name_of;
ATOM_EXPORT using _refl_legacy::hash_of;
ATOM_EXPORT using _refl_legacy::member_count_of;
ATOM_EXPORT using _refl_legacy::member_names_of;
ATOM_EXPORT using _refl_legacy::offsets_of;
ATOM_EXPORT using _refl_legacy::offset_value_of;
ATOM_EXPORT using _refl_legacy::member_type_of;
ATOM_EXPORT using _refl_legacy::member_type_of_t;
ATOM_EXPORT using _refl_legacy::basic_reflected;
ATOM_EXPORT using _refl_legacy::reflected;
ATOM_EXPORT using _refl_legacy::get_by_name;

} // namespace neutecs

#endif

// IWYU pragma: end_exports
