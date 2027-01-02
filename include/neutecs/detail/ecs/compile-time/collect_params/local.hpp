#pragma once
#include "neutecs/detail/ecs/compile-time/collect_params.hpp"
#include "neutecs/detail/ecs/params/local.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <descriptor Desc>
using local_of = collect_params_with_sys_of<Desc, local, true>;
}
