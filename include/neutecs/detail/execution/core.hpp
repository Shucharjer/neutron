#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <thread> // IWYU pragma: export
    #include <version>
#endif
#include "neutecs/detail/utility/macros.hpp"

// Exported as a whole: a using-directive only reaches the importers through
// an exported namespace definition.
ATOM_EXPORT namespace neutecs::this_thread {

    using namespace ::std::this_thread;
}

#if __has_include(<stdexec/execution.hpp>)

    #ifndef ATOM_BUILDING_MODULE
        #include <stdexec/execution.hpp>
    #endif
    // Whether `execution::task` and `execution::inline_scheduler` exist.
    #define ATOM_EXECUTION_HAS_TASK 1

namespace neutecs {

ATOM_EXPORT using ::stdexec::get_stop_token;

ATOM_EXPORT namespace execution {

    using namespace stdexec;

    #if defined(ATOM_BUILDING_MODULE) && !defined(_LIBCPP_VERSION)
    using ::std::execution::par;
    using ::std::execution::par_unseq;
    using ::std::execution::parallel_policy;
    using ::std::execution::parallel_unsequenced_policy;
    using ::std::execution::seq;
    using ::std::execution::sequenced_policy;
    using ::std::execution::unseq;
    using ::std::execution::unsequenced_policy;
    #endif

    struct scheduler_t {};

} // namespace execution

namespace this_thread {

ATOM_EXPORT using ::stdexec::sync_wait;
}

} // namespace neutecs

#elif defined(__cpp_lib_senders) && __cpp_lib_senders >= 202406L &&            \
    !defined(ATOM_EXECUTION)

    #ifndef ATOM_BUILDING_MODULE
        #include <execution>  // IWYU pragma: export
        #include <stop_token> // IWYU pragma: export
    #endif
    // `std::execution::task` and `inline_scheduler` come with P3552.
    #if defined(__cpp_lib_task)
        #define ATOM_EXECUTION_HAS_TASK 1
    #else
        #define ATOM_EXECUTION_HAS_TASK 0
    #endif

namespace neutecs {

ATOM_EXPORT using ::std::get_stop_token;

ATOM_EXPORT namespace execution {

    using namespace ::std::execution;

    // Declared in namespace std rather than std::execution.
    using ::std::forwarding_query;
    using ::std::get_allocator;
    using ::std::get_stop_token;
    using ::std::get_stop_token_t;
    using ::std::inplace_stop_callback;
    using ::std::inplace_stop_source;
    using ::std::inplace_stop_token;
    using ::std::never_stop_token;
    using ::std::stop_source;
    using ::std::stop_token;
    using ::std::stoppable_token;
    using ::std::unstoppable_token;

} // namespace execution

} // namespace neutecs

#elif __has_include(<beman/execution/execution.hpp>)

    #ifndef ATOM_BUILDING_MODULE
        #include <beman/execution/execution.hpp>
    #endif
    #define ATOM_EXECUTION_HAS_TASK 1

namespace neutecs {

ATOM_EXPORT using ::beman::execution::get_stop_token;

namespace this_thread {

ATOM_EXPORT using ::beman::execution::sync_wait;
}

ATOM_EXPORT namespace execution { using namespace ::beman::execution; }

} // namespace neutecs

#else

    #error "no execution control library support"

#endif
