#ifndef ATOM_USES_MODULES
    #include <array>
    #include <barrier>
    #include <thread>
    #include <vector>
    #include <neutron/detail/ecs/core/command_buffer.hpp>
#endif
#include "command_allocator.hpp"
#include "require.hpp"

namespace {
using allocator = neutron_test::command_allocator<std::byte>;
using pool_type = neutron::command_block_pool<allocator>;

void lifo_and_overflow() {
    neutron_test::command_allocation_state state;
    {
        pool_type pool{ allocator{ &state } };
        std::array<std::byte*, pool_type::capacity + 3> blocks{};
        for (auto& p : blocks) {
            p = pool.acquire();
        }
        require(state.blocks == blocks.size());
        for (auto* p : blocks) {
            pool.release(p);
        }
        require(state.outstanding == pool_type::capacity);
        for (std::size_t i = pool_type::capacity; i != 0; --i) {
            auto* p = pool.acquire();
            require(p == blocks[i - 1]);
            blocks[i - 1] = p;
        }
        for (std::size_t i = 0; i < pool_type::capacity; ++i) {
            pool.release(blocks[i]);
        }
    }
    require(state.outstanding == 0);
}

void concurrent_reuse() {
    neutron_test::command_allocation_state state;
    {
        pool_type pool{ allocator{ &state } };
        constexpr std::size_t threads = 8;
        constexpr std::size_t burst   = 4;
        std::array<std::byte*, threads * burst> blocks{};
        std::array<std::atomic<int>, threads * burst> owners{};
        for (auto& p : blocks) {
            p = pool.acquire();
        }
        for (auto* p : blocks) {
            pool.release(p);
        }
        std::barrier start{ static_cast<std::ptrdiff_t>(threads) };
        std::vector<std::jthread> workers;
        for (std::size_t t = 0; t < threads; ++t) {
            workers.emplace_back([&, t] {
                start.arrive_and_wait();
                for (int round = 0; round < 10000; ++round) {
                    std::array<std::byte*, burst> held{};
                    for (auto& p : held) {
                        p = pool.acquire();
                        for (std::size_t i = 0; i < blocks.size(); ++i) {
                            if (p == blocks[i]) {
                                require(owners[i].fetch_add(1) == 0);
                            }
                        }
                        p[0]                               = std::byte(t);
                        p[neutron::command_block_size - 1] = std::byte(t);
                    }
                    for (auto* p : held) {
                        require(p[0] == std::byte(t));
                        require(
                            p[neutron::command_block_size - 1] == std::byte(t));
                        for (std::size_t i = 0; i < blocks.size(); ++i) {
                            if (p == blocks[i]) {
                                require(owners[i].fetch_sub(1) == 1);
                            }
                        }
                        pool.release(p);
                    }
                }
            });
        }
    }
    require(state.outstanding == 0);
}

void shared_buffers_and_nonbyte_allocator() {
    neutron_test::command_allocation_state state;
    {
        pool_type pool{ allocator{ &state } };
        neutron::command_buffer<allocator> first{ &pool, allocator{ &state } };
        neutron::command_buffer<allocator> second{ &pool, allocator{ &state } };
        for (int i = 0; i < 100; ++i) {
            first.kill(neutron::entity_t{});
        }
        first.reset();
        const auto before = state.blocks.load();
        for (int i = 0; i < 100; ++i) {
            second.kill(neutron::entity_t{});
        }
        second.reset();
        require(state.blocks == before);
        require(before == 1);
        neutron::command_block_pool<neutron_test::command_allocator<int>>
            typed_pool{ neutron_test::command_allocator<int>{ &state } };
        neutron::command_buffer<neutron_test::command_allocator<int>> typed{
            &typed_pool, neutron_test::command_allocator<int>{ &state }
        };
        require(typed.get_allocator().state == &state);
        typed_pool.release(typed_pool.acquire());
    }
    require(state.outstanding == 0);
}

void failed_allocation() {
    neutron_test::command_allocation_state state;
    pool_type pool{ allocator{ &state } };
    state.fail_after = 0;
    bool caught      = false;
    ATOM_TRY { static_cast<void>(pool.acquire()); }
    ATOM_CATCH(const std::bad_alloc&) { caught = true; }
    require(caught);
    auto* block = pool.acquire();
    pool.release(block);
    require(pool.acquire() == block);
    pool.release(block);
}
} // namespace

#ifdef ATOM_USES_MODULES
extern "C++"
#endif
    int main() {
    lifo_and_overflow();
    concurrent_reuse();
    failed_allocation();
    shared_buffers_and_nonbyte_allocator();
    return neutron_test::result();
}
