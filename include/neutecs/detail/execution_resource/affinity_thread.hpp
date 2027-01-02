// IWYU pragma: private, include <neutecs/execution_resources.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstdint>
    #include <new>
    #include <stdexcept>
    #include <system_error>
    #include <thread>
#endif
#include "neutecs/detail/execution/core.hpp" // IWYU pragma: keep
#include "neutecs/detail/execution_resource/affinity.hpp"
#include "neutecs/detail/utility/macros.hpp"

#if defined(_WIN32)
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef ATOM_BUILDING_MODULE
        #include <windows.h>
    #endif

#elif defined(__linux) || defined(__linux__)
    #ifndef ATOM_BUILDING_MODULE
        #include <pthread.h>
        #include <unistd.h>
    #endif
    #if ATOM_USES_NUMA && __has_include(<numa.h>)
        #ifndef ATOM_BUILDING_MODULE
            #include <numa.h>
        #endif
    #endif

#elif false

#else
#endif

namespace neutecs {

ATOM_EXPORT class affinity_thread {
    class _affinity {
    public:
        ATOM_ATTRS(ATOM_NODISCARD) std::uint32_t get_core() const noexcept {
            return core_;
        }

#if defined(__linux) || defined(__linux__)
        constexpr _affinity(
            std::uint32_t core, std::uint32_t numa) noexcept // NOLINT
            : core_(core), numa_(numa) {}

        ATOM_ATTRS(ATOM_NODISCARD) std::uint32_t get_numa() const noexcept {
            return numa_;
        }
#else
        constexpr _affinity(
            std::uint32_t core, std::uint32_t numa) noexcept // NOLINT
            : core_(core) {}

        ATOM_ATTRS(ATOM_NODISCARD) std::uint32_t get_numa() const noexcept {
            return 0;
        }
#endif

    private:
        std::uint32_t core_;
#if defined(__linux) || defined(__linux__)
        std::uint32_t numa_;
#endif
    };

public:
    explicit affinity_thread(std::uint32_t core, std::uint32_t numa = 0)
        : affinity_{ core, numa }, thread_([this] {
              consistancy_ =
                  set_affinity(affinity_.get_core(), affinity_.get_numa());
              loop_.run();
          }) {}

    affinity_thread(std::uint32_t core, std::uint32_t numa, std::nothrow_t)
        : affinity_{ core, numa }, thread_([this] {
              consistancy_ = set_affinity(
                  affinity_.get_core(), affinity_.get_numa(), std::nothrow);
              loop_.run();
          }) {}

    affinity_thread(const affinity_thread&)            = delete;
    affinity_thread& operator=(const affinity_thread&) = delete;
    affinity_thread(affinity_thread&&)                 = delete;
    affinity_thread& operator=(affinity_thread&&)      = delete;

    ~affinity_thread() {
        loop_.finish();
        thread_.join();
    }

    auto get_scheduler() noexcept { return loop_.get_scheduler(); }

    ATOM_ATTRS(ATOM_NODISCARD) std::uint32_t core_id() const noexcept {
        return affinity_.get_core();
    }

    ATOM_ATTRS(ATOM_NODISCARD) std::uint32_t numa_id() const noexcept {
        return affinity_.get_numa();
    }

    ATOM_ATTRS(ATOM_NODISCARD) bool consistancy() const noexcept {
        return consistancy_;
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    auto get_id() const noexcept -> std::thread::id { return thread_.get_id(); }

private:
    bool consistancy_{};
    _affinity affinity_;
    execution::run_loop loop_;
    std::thread thread_;
};

} // namespace neutecs
