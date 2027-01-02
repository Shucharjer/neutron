// IWYU pragma: private, include <neutecs/execution_resource.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <cstdint>
    #include <new>
    #include <stdexcept>
    #include <system_error>
    #include <thread>

    #if defined(_WIN32)
        #ifndef NOMINMAX
            #define NOMINMAX
        #endif
        #ifndef WIN32_LEAN_AND_MEAN
            #define WIN32_LEAN_AND_MEAN
        #endif
        #include <windows.h>
    #elif defined(__linux) || defined(__linux__)
        #include <pthread.h>
    #endif
#endif
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

/*! @cond TURN_OFF_DOXYGEN */
namespace _affinity_thread {

inline bool _set_affinity(std::uint32_t core, std::uint32_t numa) // NOLINT
{
#if defined(__APPLE__) || defined(__MACH__)
    return true;
#endif

    std::uint32_t concurrency = std::thread::hardware_concurrency();
    concurrency               = concurrency != 0 ? concurrency : 1;
    if (core >= concurrency) [[unlikely]] {
        throw std::runtime_error("try bind unexisted core");
    }

#if defined(_WIN32) // ignore numa policy
    HANDLE handle  = GetCurrentThread();
    DWORD_PTR mask = 1ULL << core;
    SetThreadAffinityMask(handle, mask);
#elif defined(__linux) || defined(__linux__) // complete numa support
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core, &cpuset);

    pthread_t this_pthread = pthread_self();
    int err                = 0;
    err = pthread_setaffinity_np(this_pthread, sizeof(cpu_set_t), &cpuset);
    if (err != 0) [[unlikely]] {
        throw std::system_error(
            err, std::generic_category(), "failed to set thread affinity");
    }

    #if ATOM_USES_NUMA && __has_include(<numa.h>)
    if (numa_available() == -1) [[unlikely]] {
        throw std::runtime_error("numa not available");
    }
    if (numa >= static_cast<std::uint32_t>(numa_max_node())) [[unlikely]] {
        throw std::runtime_error("try bind numa greater than max node");
    }
    err = numa_run_on_node(static_cast<int>(numa));
    if (err != 0) [[unlikely]] {
        throw std::system_error(
            err, std::generic_category(), "failed to set numa affinity");
    }
    #endif

#else
    return false;
#endif
    return true;
}

inline bool _set_affinity(
    std::uint32_t core, std::uint32_t numa, std::nothrow_t) // NOLINT
{
#if defined(__APPLE__) || defined(__MACH__)
    return true;
#endif

    std::uint32_t concurrency = std::thread::hardware_concurrency();
    concurrency               = concurrency != 0 ? concurrency : 1;
    if (core >= concurrency) [[unlikely]] {
        return false;
    }

#if defined(_WIN32) // ignore numa policy
    HANDLE handle  = GetCurrentThread();
    DWORD_PTR mask = 1ULL << core;
    SetThreadAffinityMask(handle, mask);
#elif defined(__linux) || defined(__linux__) // complete numa support
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core, &cpuset);

    pthread_t this_pthread = pthread_self();
    int err                = 0;
    err = pthread_setaffinity_np(this_pthread, sizeof(cpu_set_t), &cpuset);
    if (err != 0) [[unlikely]] {
        return false;
    }

    #if ATOM_USES_NUMA && __has_include(<numa.h>)
    if (numa_available() == -1) [[unlikely]] {
        return false;
    }
    if (numa >= static_cast<std::uint32_t>(numa_max_node())) [[unlikely]] {
        return false;
    }
    err = numa_run_on_node(static_cast<int>(numa));
    if (err != 0) [[unlikely]] {
        return false;
    }
    #endif
#else
    return false;
#endif
    return true;
}

} // namespace _affinity_thread
/*! @endcond */

/**
 * @brief Sets CPU core affinity (and optionally NUMA node affinity) for the
 * current thread.
 *
 * This function attempts to bind the calling thread to a specific logical CPU
 * core. On Linux systems with NUMA support enabled (via ATOM_USES_NUMA and
 * libnuma), it also binds the thread to the specified NUMA node.
 *
 * - On macOS (__APPLE__ or __MACH__), this function is a no-op and always
 * returns true.
 * - On Windows (_WIN32), only CPU affinity is set; the \p numa parameter is
 * ignored.
 * - On Linux, both CPU and NUMA affinities are applied if NUMA support is
 * available and enabled.
 *
 * @param core The logical CPU core index (zero-based) to bind the thread to.
 *             Must be less than std::thread::hardware_concurrency().
 * @param numa The NUMA node ID to bind the thread to (only used on Linux with
 * NUMA support).
 * @return \c true if affinity was successfully set.
 * @throws std::runtime_error if \p core is out of range or NUMA is requested
 * but unavailable.
 * @throws std::system_error if a system call (e.g., pthread_setaffinity_np or
 * numa_run_on_node) fails. The error code and message reflect the underlying OS
 * error.
 * @note This version uses exception-throwing semantics for error reporting.
 */
ATOM_EXPORT inline bool
    set_affinity(std::uint32_t core, std::uint32_t numa = 0) {
    return _affinity_thread::_set_affinity(core, numa);
}

/**
 * @brief Sets CPU core affinity (and optionally NUMA node affinity) for the
 * current thread, using non-throwing semantics.
 *
 * Behaves identically to the throwing version of _set_affinity(), but instead
 * of throwing exceptions on error, it returns \c false.
 *
 * - On macOS, always returns \c true (no-op).
 * - On Windows, sets CPU affinity only; ignores \p numa.
 * - On Linux, applies both CPU and NUMA affinity if NUMA is enabled and
 * available.
 *
 * @param core The logical CPU core index (zero-based). Must be < hardware
 * concurrency.
 * @param numa The NUMA node ID (Linux-only, when NUMA support is enabled).
 * @param std::nothrow_t A tag type to select the non-throwing overload.
 * @return \c true on success, \c false if:
 *         - \p core is invalid,
 *         - system calls fail,
 *         - NUMA is requested but not available (on Linux),
 *         - or the platform does not support affinity control.
 * @note This overload never throws exceptions.
 */
ATOM_EXPORT inline bool set_affinity(
    std::uint32_t core, std::uint32_t numa, std::nothrow_t) noexcept {
    return _affinity_thread::_set_affinity(core, numa, std::nothrow);
}

} // namespace neutecs
