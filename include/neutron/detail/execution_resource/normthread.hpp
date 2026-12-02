#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <thread>
#endif
#include "neutron/detail/execution/core.hpp" // IWYU pragma: keep
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT class normthread {
public:
    normthread() : thread_([this] { loop_.run(); }) {}

    normthread(const normthread&)            = delete;
    normthread& operator=(const normthread&) = delete;
    normthread(normthread&&)                 = delete;
    normthread& operator=(normthread&&)      = delete;

    ~normthread() {
        loop_.finish();
        thread_.join();
    }

    auto get_scheduler() noexcept { return loop_.get_scheduler(); }

    ATOM_ATTRS(ATOM_NODISCARD)
    auto get_id() const noexcept -> std::thread::id { return thread_.get_id(); }

private:
    execution::run_loop loop_;
    std::thread thread_;
};

} // namespace neutron
