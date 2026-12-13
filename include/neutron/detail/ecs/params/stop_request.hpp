// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

/**
 * @brief System parameter that cancels what follows the system taking it.
 *
 * The systems of the same stage run that depend on it, directly or not, are
 * skipped; that is not an error. Systems that do not depend on it, other
 * stages and the frame loop of the runtime are not affected: whether the
 * runtime keeps running is up to the payload.
 */
ATOM_EXPORT class stop_request {
public:
    explicit constexpr stop_request(bool& flag) noexcept : flag_(&flag) {}

    constexpr void request_stop() const noexcept { *flag_ = true; }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr bool stop_requested() const noexcept { return *flag_; }

private:
    bool* flag_;
};

template <>
struct param_spec<stop_request> : param_spec_base<false> {};

} // namespace neutron
