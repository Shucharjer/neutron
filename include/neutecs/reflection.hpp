#pragma once

#if defined(ATOM_USES_MODULES) && !defined(ATOM_BUILDING_MODULE)
    #include "neutecs/macros.hpp"
#else

// IWYU pragma: begin_exports

    #include "neutecs/detail/reflection/refl.hpp"

    #include "neutecs/detail/reflection/hash.hpp"
    #include "neutecs/detail/reflection/type_traits.hpp"

    #include "neutecs/detail/reflection/serialize.hpp"

    #include "neutecs/detail/reflection/legacy/third_party/serialization/json/nlohmann.hpp"
    #include "neutecs/detail/reflection/legacy/third_party/serialization/json/simdjson.hpp"

    #include "neutecs/detail/reflection/legacy/third_party/bind/lua/sol2.hpp"

// IWYU pragma: end_exports

#endif
