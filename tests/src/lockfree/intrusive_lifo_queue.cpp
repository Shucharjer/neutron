#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <array>
    #include <atomic>
    #include <cstddef>
    #include <cstdint>
    #include <thread>
    #include <vector>
    #include <neutecs/lockfree.hpp>
#endif
#include "require.hpp"

using namespace neutecs;

namespace {

struct alignas(8) lifo_node {
    std::atomic<lifo_node*> next{ nullptr };
    std::size_t value = 0;
};

void test_lifo_push_and_pop_back_order() {
    constexpr std::size_t count = 32;
    intrusive_lifo_queue<&lifo_node::next> queue;
    std::array<lifo_node, count> nodes;

    require(queue.empty());
    require(queue.pop_back() == nullptr);
    require(queue.pop_front() == nullptr);

    for (std::size_t i = 0; i < count; ++i) {
        nodes[i].value   = i;
        const bool empty = queue.push_back(&nodes[i]);
        require(empty == (i == 0));
    }

    require_false(queue.empty());

    for (std::size_t i = count; i > 0; --i) {
        lifo_node* node = queue.pop_back();
        require_or_return(node != nullptr, );
        require(node->value == i - 1);
    }

    require(queue.empty());
    require(queue.pop_back() == nullptr);
}

void test_fifo_pop_front_order() {
    constexpr std::size_t count = 32;
    intrusive_lifo_queue<&lifo_node::next> queue;
    std::array<lifo_node, count> nodes;

    for (std::size_t i = 0; i < count; ++i) {
        nodes[i].value = i;
        queue.push_back(&nodes[i]);
    }

    for (std::size_t i = 0; i < count; ++i) {
        lifo_node* node = queue.pop_front();
        require_or_return(node != nullptr, );
        require(node->value == i);
    }

    require(queue.empty());
    require(queue.pop_front() == nullptr);
}

void test_interleaved_pop_front_and_pop_back() {
    intrusive_lifo_queue<&lifo_node::next> queue;
    std::array<lifo_node, 6> nodes;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        nodes[i].value = i;
    }

    // Push 0, 1, 2, 3
    for (std::size_t i = 0; i < 4; ++i) {
        queue.push_back(&nodes[i]);
    }

    // pop_back -> 3 (remaining: 0, 1, 2)
    auto* n = queue.pop_back();
    require_or_return(n != nullptr, );
    require(n->value == 3);

    // pop_front -> 0 (remaining: 1, 2)
    n = queue.pop_front();
    require_or_return(n != nullptr, );
    require(n->value == 0);

    // Push 4, 5 (deque: 1, 2, 4, 5)
    queue.push_back(&nodes[4]);
    queue.push_back(&nodes[5]);

    // pop_back -> 5, then 4, then 2, then 1
    const std::array<std::size_t, 4> expected = { 5, 4, 2, 1 };
    for (std::size_t exp : expected) {
        n = queue.pop_back();
        require_or_return(n != nullptr, );
        require(n->value == exp);
    }

    require(queue.empty());
}

void test_concurrent_mpmc_push_and_pop() {
    constexpr std::size_t producers = 4;
    constexpr std::size_t consumers = 4;
    constexpr std::size_t per_prod  = 1024;
    constexpr std::size_t total     = producers * per_prod;

    intrusive_lifo_queue<&lifo_node::next> queue;
    std::vector<lifo_node> nodes(total);
    for (std::size_t i = 0; i < total; ++i) {
        nodes[i].value = i;
    }

    std::vector<std::atomic<std::uint32_t>> seen(total);
    for (auto& s : seen) {
        s.store(0, std::memory_order_relaxed);
    }

    std::atomic<std::size_t> consumed{ 0 };
    std::vector<std::thread> threads;
    threads.reserve(producers + consumers);

    for (std::size_t p = 0; p < producers; ++p) {
        threads.emplace_back([&, p] {
            const std::size_t base = p * per_prod;
            for (std::size_t i = 0; i < per_prod; ++i) {
                queue.push_back(&nodes[base + i]);
            }
        });
    }

    for (std::size_t c = 0; c < consumers; ++c) {
        threads.emplace_back([&, c] {
            while (consumed.load(std::memory_order_acquire) < total) {
                lifo_node* node =
                    (c & 1U) == 0 ? queue.pop_back() : queue.pop_front();
                if (node != nullptr) {
                    seen[node->value].fetch_add(1, std::memory_order_relaxed);
                    consumed.fetch_add(1, std::memory_order_release);
                } else {
                    std::this_thread::yield();
                }
            }
        });
    }

    for (auto& t : threads) {
        t.join();
    }

    require(consumed.load() == total);
    require(queue.empty());
    for (std::size_t i = 0; i < total; ++i) {
        require(seen[i].load(std::memory_order_relaxed) == 1);
    }
}

} // namespace

extern "C++" int test_lockfree_intrusive_lifo_queue() {
    test_lifo_push_and_pop_back_order();
    test_fifo_pop_front_order();
    test_interleaved_pop_front_and_pop_back();
    test_concurrent_mpmc_push_and_pop();
    return neutecs_test::result();
}
