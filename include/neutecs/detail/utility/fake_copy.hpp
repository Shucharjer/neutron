#pragma once
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT constexpr auto fake_copy(auto&& value) {
    auto val{ value };
    return static_cast<decltype(val)*>(nullptr);
};

} // namespace neutecs
