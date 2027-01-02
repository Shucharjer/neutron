// With modules, an implementation unit of neutecs that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <array>
    #include <atomic>
    #include <cstddef>
    #include <future>
    #include <neutecs/detail/lockfree/intrusive_mpsc_queue.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

namespace {

struct node {
    std::atomic<node*> next;
};

void test_pushes_from_other_threads_pop_in_order() {
    constexpr std::size_t count = 32;
    intrusive_mpsc_queue<&node::next> queue;
    std::array<node, count> nodes;

    // Pushes go through std::async, one at a time, so the order is fixed.
    for (std::size_t i = 0; i != count; ++i) {
        std::async([&queue, &nodes, i] {
            queue.push_back(&nodes[i]);
        }).get();
    }

    std::size_t popped = 0;
    while (node* const ptr = queue.pop_front()) {
        require_or_return(popped < count, );
        require(ptr == &nodes[popped]);
        ++popped;
    }
}

} // namespace

extern "C++" int test_lockfree_intrusive_mpsc_queue() {
    test_pushes_from_other_threads_pop_in_order();
    return neutecs_test::result();
}
