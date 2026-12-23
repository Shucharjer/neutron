// With modules, an implementation unit of neutron that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <array>
    #include <atomic>
    #include <cstddef>
    #include <exception>
    #include <memory>
    #include <string>
    #include <thread>
    #include <type_traits>
    #include <utility>
    #include <vector>
    #include <neutron/detail/lockfree/inplace_mpmc_queue.hpp>
#endif
#include "neutron/detail/utility/macros.hpp"
#include "require.hpp"

namespace {

/// Spins until `flag` is set, so that every thread starts together.
void wait_for(const std::atomic<bool>& flag) noexcept {
    while (!flag.load(std::memory_order_acquire)) {
        std::this_thread::yield();
    }
}

void test_an_empty_queue_cannot_be_popped() {
    neutron::inplace_mpmc_queue<int, 4> queue;
    int value = -1;

    require_false(queue.try_pop(value));
    require(value == -1);
}

void test_single_element_can_be_popped() {
    constexpr auto expected = 42;
    neutron::inplace_mpmc_queue<int, 4> queue;
    int value = 0;

    require(queue.try_push(expected));
    require(queue.try_pop(value));

    require(value == expected);
    require_false(queue.try_pop(value));
}

void test_a_full_queue_rejects_a_push() {
    neutron::inplace_mpmc_queue<int, 4> queue;

    for (int index = 0; index != 4; ++index) {
        require(queue.try_push(index));
    }

    require_false(queue.try_push(4));
}

void test_values_are_popped_in_order_across_wraparound() {
    constexpr int iterations = 20;
    neutron::inplace_mpmc_queue<int, 4> queue;
    int value    = 0;
    bool ordered = true;

    for (int index = 0; index != iterations; ++index) {
        require(queue.try_push(index));
        require(queue.try_pop(value));
        ordered = ordered && value == index;
    }

    require(ordered);
}

void test_remaining_elements_are_destroyed() {
    neutron::inplace_mpmc_queue<std::string, 4> queue;

    require(queue.try_push(std::string(64, 'a')));
    require(queue.try_push(std::string(64, 'b')));
}

struct alignas(128) tracked_value {
    static inline int alive = 0;
    int value;

    explicit tracked_value(int initial) noexcept : value(initial) { ++alive; }
    tracked_value(const tracked_value&)            = delete;
    tracked_value(tracked_value&&)                 = delete;
    tracked_value& operator=(const tracked_value&) = delete;
    tracked_value& operator=(tracked_value&& other) noexcept {
        value = other.value;
        return *this;
    }
    ~tracked_value() noexcept { --alive; }
};

void test_inplace_lifetime_and_discard() {
    tracked_value result(-1);
    {
        neutron::inplace_mpmc_queue<tracked_value, 2> queue;
        require(queue.empty());
        require(queue.capacity() == 2);
        require(queue.try_push(11));
        require(queue.push(22));
        require_false(queue.try_push(33));
        require(tracked_value::alive == 3);
        require(queue.try_pop(result));
        require(result.value == 11);
        require(tracked_value::alive == 2);
        queue.pop();
        require(queue.empty());
        require_false(queue.try_pop());
        require(queue.try_push(44));
        require(queue.try_push(55));
    }
    require(tracked_value::alive == 1);
}

void test_failed_push_preserves_move_only_argument() {
    neutron::inplace_mpmc_queue<std::unique_ptr<int>, 2> queue;
    require(queue.try_push(std::make_unique<int>(1)));
    require(queue.try_push(std::make_unique<int>(2)));
    auto value = std::make_unique<int>(3);
    require_false(queue.try_push(std::move(value)));
    /// A failed push must leave the rvalue argument untouched.
    // NOLINTNEXTLINE(bugprone-use-after-move)
    require(value && *value == 3);
    require(queue.try_pop());
    require(queue.try_push(std::move(value)));
    require(!value);
    require(queue.try_pop(value));
    require(value && *value == 2);
    require(queue.try_pop(value));
    require(value && *value == 3);
}

#if ATOM_ENABLE_EXCEPTIONS
struct test_error : std::exception {};

struct throwing_value {
    static inline int alive                  = 0;
    static constexpr int rejected_assignment = 7;
    int value;

    explicit throwing_value(int initial) : value(initial) {
        if (initial < 0) {
            throw test_error{};
        }
        ++alive;
    }
    throwing_value(const throwing_value&)            = delete;
    throwing_value(throwing_value&&)                 = delete;
    throwing_value& operator=(const throwing_value&) = delete;
    // NOLINTNEXTLINE(bugprone-unsafe-to-allow-exceptions)
    throwing_value& operator=(throwing_value&& other) noexcept(false) {
        if (other.value == rejected_assignment) {
            throw test_error{};
        }
        value = other.value;
        return *this;
    }
    ~throwing_value() noexcept { --alive; }
};

struct concurrent_throwing_value {
    std::size_t value;

    explicit concurrent_throwing_value(std::size_t initial, bool fail = false)
        : value(initial) {
        if (fail) {
            throw test_error{};
        }
    }
};

void test_concurrent_cancellations_preserve_successful_values() {
    constexpr std::size_t value_count = 1024;
    neutron::inplace_mpmc_queue<concurrent_throwing_value, 2> queue;
    std::array<std::atomic<unsigned>, value_count> seen{};
    std::atomic<std::size_t> consumed = 0;
    std::atomic<bool> started         = false;
    std::vector<std::jthread> threads;
    const auto consume = [&] {
        wait_for(started);
        concurrent_throwing_value result(0);
        while (consumed.load(std::memory_order_relaxed) < value_count) {
            if (queue.try_pop(result)) {
                if (require(result.value < value_count)) {
                    seen.at(result.value)
                        .fetch_add(1, std::memory_order_relaxed);
                }
                consumed.fetch_add(1, std::memory_order_relaxed);
            } else {
                std::this_thread::yield();
            }
        }
    };
    const auto produce = [&](std::size_t producer) {
        wait_for(started);
        for (std::size_t value = producer; value < value_count; value += 2) {
            bool caught = false;
            ATOM_TRY {
                while (!queue.try_push(value, true)) {
                    std::this_thread::yield();
                }
            }
            ATOM_CATCH(const test_error&) { caught = true; }
            require(caught);
            while (!queue.try_push(value)) {
                std::this_thread::yield();
            }
        }
    };
    for (std::size_t consumer = 0; consumer != 2; ++consumer) {
        threads.emplace_back(consume);
    }
    for (std::size_t producer = 0; producer != 2; ++producer) {
        threads.emplace_back(produce, producer);
    }
    started.store(true, std::memory_order_release);
    threads.clear();
    for (const auto& counter : seen) {
        require(counter.load(std::memory_order_relaxed) == 1);
    }
    require(queue.empty());
}

void test_construction_failure_does_not_block_the_queue() {
    neutron::inplace_mpmc_queue<throwing_value, 4> queue;
    throwing_value result(0);
    for (int attempt = 0; attempt != 8; ++attempt) {
        bool caught = false;
        ATOM_TRY { (void)queue.try_push(-1); }
        ATOM_CATCH(const test_error&) { caught = true; }
        require(caught);
        require(queue.empty());
    }
    require(queue.try_push(1));
    ATOM_TRY { (void)queue.try_push(-1); }
    ATOM_CATCH(const test_error&) {}
    require(queue.try_push(2));
    require(queue.try_pop(result));
    require(result.value == 1);
    require(queue.try_pop(result));
    require(result.value == 2);
    require_false(queue.try_pop(result));
    require(queue.empty());
    require(throwing_value::alive == 1);
}

void test_assignment_failure_releases_the_slot() {
    neutron::inplace_mpmc_queue<throwing_value, 2> queue;
    throwing_value result(0);
    require(queue.try_push(throwing_value::rejected_assignment));
    require(queue.try_push(8));
    bool caught = false;
    ATOM_TRY { (void)queue.try_pop(result); }
    ATOM_CATCH(const test_error&) { caught = true; }
    require(caught);
    require(throwing_value::alive == 2);
    require(queue.try_push(9));
    require(queue.try_pop(result));
    require(result.value == 8);
    require(queue.try_pop(result));
    require(result.value == 9);
    require(queue.empty());
}
#endif

struct delayed_value {
    int value;

    explicit delayed_value(int initial) noexcept : value(initial) {}
    delayed_value(
        int initial, std::atomic<bool>& entered,
        const std::atomic<bool>& resume) noexcept
        : value(initial) {
        entered.store(true, std::memory_order_release);
        wait_for(resume);
    }
};

void test_unpublished_value_is_not_consumed() {
    neutron::inplace_mpmc_queue<delayed_value, 2> queue;
    std::atomic<bool> entered = false;
    std::atomic<bool> resume  = false;
    std::jthread producer([&] {
        require(queue.try_push(1, entered, resume));
    });
    wait_for(entered);
    require(queue.try_push(2));
    delayed_value result(0);
    require_false(queue.try_pop(result));
    resume.store(true, std::memory_order_release);
    producer.join();
    require(queue.try_pop(result));
    require(result.value == 1);
    require(queue.try_pop(result));
    require(result.value == 2);
}

void test_waiting_push_completes_after_a_pop() {
    neutron::inplace_mpmc_queue<int, 2> queue;
    require(queue.try_push(1));
    require(queue.try_push(2));
    std::atomic<bool> started = false;
    std::jthread producer([&] {
        started.store(true, std::memory_order_release);
        require(queue.push(3));
    });
    wait_for(started);
    int value = 0;
    require(queue.try_pop(value));
    require(value == 1);
    producer.join();
    require(queue.try_pop(value));
    require(value == 2);
    require(queue.try_pop(value));
    require(value == 3);
}

struct delayed_assignment {
    int value;
    std::atomic<bool>* entered      = nullptr;
    const std::atomic<bool>* resume = nullptr;

    explicit delayed_assignment(int initial) noexcept : value(initial) {}
    delayed_assignment(const delayed_assignment&)            = delete;
    delayed_assignment(delayed_assignment&&)                 = delete;
    delayed_assignment& operator=(const delayed_assignment&) = delete;
    ~delayed_assignment()                                    = default;
    delayed_assignment& operator=(delayed_assignment&& other) noexcept {
        if (entered != nullptr) {
            entered->store(true, std::memory_order_release);
            wait_for(*resume);
        }
        value = other.value;
        return *this;
    }
};

void test_claimed_value_is_not_overwritten() {
    neutron::inplace_mpmc_queue<delayed_assignment, 2> queue;
    require(queue.try_push(1));
    require(queue.try_push(2));
    std::atomic<bool> entered = false;
    std::atomic<bool> resume  = false;
    delayed_assignment first(0);
    first.entered = &entered;
    first.resume  = &resume;
    std::jthread consumer([&] {
        require(queue.try_pop(first));
    });
    wait_for(entered);
    delayed_assignment second(0);
    require(queue.try_pop(second));
    require(second.value == 2);
    require_false(queue.try_push(3));
    resume.store(true, std::memory_order_release);
    consumer.join();
    require(first.value == 1);
    require(queue.try_push(3));
    require(queue.try_push(4));
    require(queue.try_pop(second));
    require(second.value == 3);
    require(queue.try_pop(second));
    require(second.value == 4);
}

template <std::size_t Capacity>
void test_multiple_producers_and_consumers_handle_each_value_once() {
    constexpr std::size_t producer_count = 4;
    constexpr std::size_t consumer_count = 4;
    constexpr std::size_t value_count    = 4096;
    constexpr std::size_t total_count    = producer_count * value_count;

    neutron::inplace_mpmc_queue<std::size_t, Capacity> queue;
    std::array<std::atomic<unsigned>, total_count> seen{};
    std::atomic<std::size_t> consumed = 0;
    std::atomic<bool> started         = false;
    std::atomic<bool> in_range        = true;

    std::vector<std::jthread> threads;
    threads.reserve(producer_count + consumer_count);
    for (std::size_t consumer = 0; consumer != consumer_count; ++consumer) {
        threads.emplace_back([&] {
            wait_for(started);
            std::size_t value = 0;
            while (consumed.load(std::memory_order_relaxed) < total_count) {
                if (!queue.try_pop(value)) {
                    std::this_thread::yield();
                    continue;
                }
                // Stop on a corrupted value, it cannot index `seen`.
                if (value >= total_count) {
                    in_range.store(false, std::memory_order_relaxed);
                    consumed.store(total_count, std::memory_order_relaxed);
                    break;
                }
                seen.at(value).fetch_add(1, std::memory_order_relaxed);
                consumed.fetch_add(1, std::memory_order_relaxed);
            }
        });
    }
    for (std::size_t producer = 0; producer != producer_count; ++producer) {
        threads.emplace_back([&, producer] {
            wait_for(started);
            const auto base = producer * value_count;
            for (std::size_t offset = 0; offset != value_count; ++offset) {
                while (!queue.try_push(base + offset)) {
                    std::this_thread::yield();
                }
            }
        });
    }

    started.store(true, std::memory_order_release);
    threads.clear(); // Joins every thread.

    require(in_range.load(std::memory_order_relaxed));
    require(consumed.load(std::memory_order_relaxed) == total_count);
    for (const auto& counter : seen) {
        require(counter.load(std::memory_order_relaxed) == 1);
    }
}

} // namespace

extern "C++" int test_lockfree_inplace_mpmc_queue() {
    ATOM_TRY {
        test_an_empty_queue_cannot_be_popped();
        test_single_element_can_be_popped();
        test_a_full_queue_rejects_a_push();
        test_values_are_popped_in_order_across_wraparound();
        test_remaining_elements_are_destroyed();
        test_inplace_lifetime_and_discard();
        test_failed_push_preserves_move_only_argument();
#if ATOM_ENABLE_EXCEPTIONS
        test_construction_failure_does_not_block_the_queue();
        test_assignment_failure_releases_the_slot();
        test_concurrent_cancellations_preserve_successful_values();
#endif
        test_unpublished_value_is_not_consumed();
        test_waiting_push_completes_after_a_pop();
        test_claimed_value_is_not_overwritten();
        test_multiple_producers_and_consumers_handle_each_value_once<2>();
        test_multiple_producers_and_consumers_handle_each_value_once<64>();
    }
    ATOM_CATCH(...) { require(false); }
    return neutron_test::result();
}
