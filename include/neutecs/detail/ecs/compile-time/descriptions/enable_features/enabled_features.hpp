#pragma once
#include "neutecs/detail/ecs/compile-time/descriptor.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <typename... Features>
struct enabled_features_t : description_tag, Features... {
    template <descriptor Desc>
    consteval auto operator()(Desc) const noexcept {
        return cat_or_insert_t<Desc, enabled_features_t<Features...>>();
    }
};

} // namespace neutecs
