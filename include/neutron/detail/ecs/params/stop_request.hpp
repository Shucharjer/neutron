// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#include "neutron/detail/ecs/core/world_accessor.hpp"
#include "neutron/detail/ecs/fwd.hpp"
#include "neutron/detail/execution/core.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

/**
 * @brief System parameter that asks the runtime to stop.
 *
 * Every frame loop finishes its current frame, then runs `last` and
 * `shutdown`. Thread-safe, so it accesses nothing in the sense of the
 * conflict check.
 */
ATOM_EXPORT class stop_request {
public:
    template <internal::world World>
    explicit stop_request(World& world) noexcept
        : source_(world_accessor::stop_source(world)) {}

    void request_stop() const noexcept { source_->request_stop(); }

    ATOM_ATTRS(ATOM_NODISCARD) bool stop_requested() const noexcept {
        return source_->stop_requested();
    }

private:
    execution::inplace_stop_source* source_;
};

} // namespace neutron
