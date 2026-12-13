#pragma once
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/string/tstring.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

template <tstring Identifier>
struct set_identifier_t : description_tag {
    static constexpr std::string_view identifier = Identifier.view();

    template <descriptor Desc>
    consteval auto operator()(Desc) const noexcept {
        constexpr bool set = requires() { Desc::identifier; };
        static_assert(!set, "the world has already have a identifier");
        return cat_or_insert_t<Desc, set_identifier_t>{};
    }
};

ATOM_EXPORT template <tstring Identifier>
inline constexpr set_identifier_t<Identifier> set_identifier;

} // namespace neutron
