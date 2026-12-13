#pragma once
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <typename... Features>
struct enabled_features_t : description_tag, Features... {
    template <descriptor Desc>
    consteval auto operator()(Desc) const noexcept {
        return cat_or_insert_t<Desc, enabled_features_t<Features...>>();
    }
};

} // namespace neutron
