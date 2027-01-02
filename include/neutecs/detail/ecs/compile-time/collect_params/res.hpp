#pragma once
#include "neutecs/detail/ecs/compile-time/collect_params.hpp"
#include "neutecs/detail/ecs/params/res.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <descriptor Desc>
using res_of = collect_params_of<Desc, res, true>;
}
