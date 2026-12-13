// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#include "neutron/detail/ecs/fwd.hpp"

#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <atomic>
    #include <concepts>
    #include <cstddef>
    #include <cstdint>
    #include <memory>
    #include <new>
    #include <type_traits>
    #include <vector>
#endif
#include "neutron/detail/concepts/allocator.hpp"
#include "neutron/detail/ecs/core/world_base.hpp"
#include "neutron/detail/lockfree/hardware_destructive_interference_size.hpp"
#include "neutron/detail/utility/completion_guard.hpp"
#include "neutron/detail/utility/macros.hpp"

#ifdef __clang__
#elif defined(__GNUC__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Winterference-size"
#endif

namespace neutron {

// The code is not fully tested yet, it's useful currently.
// This version may be a little faster than std::function version.
// From one hand, we hold the pointers of memory blocks, which means it will
// spend less when vector relocating its elements.
// From another hand, we do not use virtual function.

namespace _command {

template <typename Alloc>
class _command_base {
    template <typename Ty>
    using _vector_t = std::vector<Ty, rebind_alloc_t<Alloc, Ty>>;

public:
    using future_map_t = _vector_t<entity_t>;

    constexpr _command_base(
        void (*cmd)(void* payload, world_base<Alloc>&, future_map_t&),
        void (*destroy)(void*)) noexcept
        : command_(cmd), destroy_(destroy) {}

    _command_base(const _command_base&)            = delete;
    _command_base& operator=(const _command_base&) = delete;
    _command_base(_command_base&&)                 = delete;
    _command_base& operator=(_command_base&&)      = delete;

    ~_command_base() noexcept = default;

    void operator()(
        world_base<Alloc>& world,
        [[maybe_unused]] _vector_t<entity_t>& future_map) {
        command_(this, world, future_map);
    }

    static void destroy(_command_base* self) { self->destroy_(self); }

private:
    void (*command_)(
        void* payload, world_base<Alloc>& world, future_map_t& future_map);
    void (*destroy_)(void* ptr);
};

template <typename Derived, typename Alloc>
class _command_impl_base : _command_base<Alloc> {
public:
    using future_map_t = _command_base<Alloc>::future_map_t;
    _command_impl_base() noexcept : _command_base<Alloc>(&_invoke, &_destroy) {}

private:
    static void _invoke(
        void* payload, world_base<Alloc>& world, future_map_t& future_map) {
        static_cast<Derived*>(payload)->invoke(world, future_map);
    }

    static void _destroy(void* payload) noexcept(
        std::is_nothrow_destructible_v<Derived>) {
        static_cast<Derived*>(payload)->~Derived();
    }
};

template <typename Alloc>
class _spawn : _command_impl_base<_spawn<Alloc>, Alloc> {
public:
    using future_map_t = _command_base<Alloc>::future_map_t;

    constexpr _spawn(future_entity_t fut) noexcept : fut_(fut) {}

    void invoke(
        world_base<Alloc>& world, [[maybe_unused]] future_map_t& future_map) {
        future_map[fut_.get()] = world.spawn();
    }

private:
    future_entity_t fut_;
};

template <typename Alloc, component... Components>
class _spawn_with_comps :
    _command_impl_base<_spawn_with_comps<Alloc, Components...>, Alloc> {
public:
    using future_map_t = _command_base<Alloc>::future_map_t;

    constexpr _spawn_with_comps(future_entity_t fut) noexcept : fut_(fut) {}

    void invoke(world_base<Alloc>& world, future_map_t& future_map) {
        future_map[fut_.get()] = world.template spawn<Components...>();
    }

private:
    future_entity_t fut_;
};

template <typename Alloc, component... Components>
class _spawn_with_value :
    _command_impl_base<_spawn_with_value<Alloc, Components...>, Alloc> {
public:
    using future_map_t = _command_base<Alloc>::future_map_t;

    template <typename... Comps>
    _spawn_with_value(future_entity_t fut, Comps&&... comps) noexcept
        : fut_(fut), comps_(std::forward<Comps>(comps)...) {}

    void invoke(
        world_base<Alloc>& world, [[maybe_unused]] future_map_t& future_map) {
        future_map[fut_.get()] = std::apply(
            [&world](auto&&... comps) {
                return world.spawn(std::forward<decltype(comps)>(comps)...);
            },
            std::move(comps_));
    }

private:
    future_entity_t fut_;
    std::tuple<Components...> comps_;
};

// A command whose entity is no longer alive when the buffer is applied, e.g.
// killed by a command applied before it, is skipped. That is expected to be
// rare, hence the branch hints.

template <typename Alloc, component... Components>
class _add_comps_for_fut :
    _command_impl_base<_add_comps_for_fut<Alloc, Components...>, Alloc> {
public:
    using future_map_t = _command_base<Alloc>::future_map_t;

    constexpr _add_comps_for_fut(future_entity_t fut) : fut_(fut) {}

    void invoke(world_base<Alloc>& world, future_map_t& future_map) {
        const auto entity = future_map[fut_.get()];
        if (world.is_alive(entity)) [[likely]] {
            world.template add_components<Components...>(entity);
        }
    }

private:
    future_entity_t fut_;
};

template <typename Alloc, component... Components>
class _add_comps : _command_impl_base<_add_comps<Alloc, Components...>, Alloc> {
public:
    using future_map_t = _command_base<Alloc>::future_map_t;

    constexpr _add_comps(entity_t entity) : entity_(entity) {}

    void invoke(world_base<Alloc>& world, future_map_t& future_map) {
        if (world.is_alive(entity_)) [[likely]] {
            world.template add_components<Components...>(entity_);
        }
    }

private:
    entity_t entity_;
};

template <typename Alloc, component... Components>
class _add_comps_for_fut_with_value :
    _command_impl_base<
        _add_comps_for_fut_with_value<Alloc, Components...>, Alloc> {
public:
    using future_map_t = _command_base<Alloc>::future_map_t;

    template <component... Comps>
    constexpr _add_comps_for_fut_with_value(
        future_entity_t fut, Comps&&... components)
        : fut_(fut), comps_(std::forward<Comps>(components)...) {}

    void invoke(world_base<Alloc>& world, future_map_t& future_map) {
        const auto entity = future_map[fut_.get()];
        if (world.is_alive(entity)) [[likely]] {
            std::apply(
                [entity, &world](auto&&... comps) {
                    world.add_components(
                        entity, std::forward<decltype(comps)>(comps)...);
                },
                std::move(comps_));
        }
    }

private:
    future_entity_t fut_;
    std::tuple<Components...> comps_;
};

template <typename Alloc, component... Components>
class _add_comps_with_value :
    _command_impl_base<_add_comps_with_value<Alloc, Components...>, Alloc> {
public:
    using future_map_t = _command_base<Alloc>::future_map_t;

    template <component... Comps>
    constexpr _add_comps_with_value(entity_t entity, Comps&&... components)
        : entity_(entity), comps_(std::forward<Comps>(components)...) {}

    void invoke(world_base<Alloc>& world, future_map_t& future_map) {
        const auto entity = entity_;
        if (world.is_alive(entity)) [[likely]] {
            std::apply(
                [entity, &world](auto&&... comps) {
                    world.add_components(
                        entity, std::forward<decltype(comps)>(comps)...);
                },
                std::move(comps_));
        }
    }

private:
    entity_t entity_;
    std::tuple<Components...> comps_;
};

template <typename Alloc, component... Components>
class _remove_comps_for_fut :
    _command_impl_base<_remove_comps_for_fut<Alloc, Components...>, Alloc> {
public:
    using future_map_t = _command_base<Alloc>::future_map_t;

    _remove_comps_for_fut(future_entity_t fut) noexcept : fut_(fut) {}

    void invoke(world_base<Alloc>& world, future_map_t& future_map) {
        const auto entity = future_map[fut_.get()];
        if (world.is_alive(entity)) [[likely]] {
            world.template remove_components<Components...>(entity);
        }
    }

private:
    future_entity_t fut_;
};

template <typename Alloc, component... Components>
class _remove_comps :
    _command_impl_base<_remove_comps<Alloc, Components...>, Alloc> {
public:
    using future_map_t = _command_base<Alloc>::future_map_t;

    _remove_comps(entity_t entity) noexcept : entity_(entity) {}

    void invoke(world_base<Alloc>& world, future_map_t& future_map) {
        if (world.is_alive(entity_)) [[likely]] {
            world.template remove_components<Components...>(entity_);
        }
    }

private:
    entity_t entity_;
};

template <typename Alloc>
class _kill_fut : _command_impl_base<_kill_fut<Alloc>, Alloc> {
public:
    using future_map_t = _command_base<Alloc>::future_map_t;

    _kill_fut(future_entity_t fut) noexcept : fut_(fut) {}

    void invoke(world_base<Alloc>& world, future_map_t& future_map) noexcept {
        const auto entity = future_map[fut_.get()];
        if (world.is_alive(entity)) [[likely]] {
            world.kill(entity);
        }
    }

private:
    future_entity_t fut_;
};

template <typename Alloc>
class _kill : _command_impl_base<_kill<Alloc>, Alloc> {
public:
    using future_map_t = _command_base<Alloc>::future_map_t;

    _kill(entity_t entity) noexcept : entity_(entity) {}

    void invoke(world_base<Alloc>& world, future_map_t& future_map) {
        if (world.is_alive(entity_)) [[likely]] {
            world.kill(entity_);
        }
    }

private:
    entity_t entity_;
};

} // namespace _command

ATOM_EXPORT inline constexpr std::size_t command_block_size =
    4UL * 1024UL * 1024UL;

/**
 * @brief A bounded LIFO cache of command blocks, shared by command buffers.
 *
 * Allocation falls back to the allocator when the cache is empty. Blocks
 * returned to a full cache are freed. The allocator must support concurrent
 * allocation and deallocation; destruction requires exclusive access.
 * Metadata operations are lock-free when uint64_t and pointer atomics are
 * lock-free. Allocator calls do not have that guarantee.
 */
ATOM_EXPORT template <unfancy_allocator Alloc>
class command_block_pool {
    using _byte_allocator = rebind_alloc_t<Alloc, std::byte>;

    /// @brief Stable metadata, separate from memory written by borrowers.
    struct alignas(hdi_size) node {
        std::byte* data{};
        std::atomic<node*> next{ nullptr };
    };

    struct alignas(hdi_size) _head {
        std::atomic<std::uint64_t> value{ 0 };
    };

    static constexpr std::uint64_t index_mask   = 1023;
    static constexpr std::uint64_t version_step = index_mask + 1;

public:
    static constexpr std::size_t capacity = 512;

    command_block_pool() : command_block_pool(Alloc{}) {}

    explicit command_block_pool(const Alloc& alloc) : alloc_(alloc) {
        for (std::size_t i = 0; i + 1 < capacity; ++i) {
            nodes_.data()[i].next.store(
                &nodes_.data()[i + 1], std::memory_order_relaxed);
        }
        empty_.value.store(1, std::memory_order_relaxed);
    }

    command_block_pool(const command_block_pool&)            = delete;
    command_block_pool& operator=(const command_block_pool&) = delete;
    command_block_pool(command_block_pool&&)                 = delete;
    command_block_pool& operator=(command_block_pool&&)      = delete;

    ~command_block_pool() {
        while (auto* n = _pop(free_)) {
            alloc_.deallocate(n->data, command_block_size);
        }
    }

    ATOM_ATTRS(ATOM_NODISCARD) std::byte* acquire() {
        if (auto* n = _pop(free_)) {
            auto* block = n->data;
            _push(empty_, n);
            return block;
        }
        return alloc_.allocate(command_block_size);
    }

    void release(std::byte* block) noexcept {
        if (auto* n = _pop(empty_)) {
            n->data = block;
            _push(free_, n);
        } else {
            alloc_.deallocate(block, command_block_size);
        }
    }

private:
    node* _decode(std::uint64_t value) noexcept {
        const auto index = value & index_mask;
        return index == 0 ? nullptr : &nodes_.data()[index - 1];
    }

    std::uint64_t _encode(node* n) noexcept {
        return n == nullptr ? 0
                            : static_cast<std::uint64_t>(n - nodes_.data()) + 1;
    }

    /**
     * @brief Claims a node before reading its data.
     *
     * Nodes live until pool destruction. Atomic next permits stale readers
     * during recycling; the 54-bit version prevents ABA until wraparound.
     * An operation must not span 2^54 changes to the same head.
     */
    node* _pop(_head& head) noexcept {
        auto old = head.value.load(std::memory_order_acquire);
        while (auto* n = _decode(old)) {
            auto* next = n->next.load(std::memory_order_relaxed);
            const auto desired =
                ((old + version_step) & ~index_mask) | _encode(next);
            if (head.value.compare_exchange_weak(
                    old, desired, std::memory_order_acquire,
                    std::memory_order_acquire)) {
                return n;
            }
        }
        return nullptr;
    }

    void _push(_head& head, node* n) noexcept {
        auto old = head.value.load(std::memory_order_relaxed);
        do {
            n->next.store(_decode(old), std::memory_order_relaxed);
        } while (!head.value.compare_exchange_weak(
            old, ((old + version_step) & ~index_mask) | _encode(n),
            std::memory_order_release, std::memory_order_relaxed));
    }

    ATOM_NO_UNIQUE_ADDR _byte_allocator alloc_;
    _head free_;
    _head empty_;
    std::array<node, capacity> nodes_{};
};

ATOM_EXPORT template <unfancy_allocator Alloc = std::allocator<std::byte>>
class alignas(std::hardware_destructive_interference_size) command_buffer {
    template <typename Ty>
    using _allocator_t = neutron::rebind_alloc_t<Alloc, Ty>;

    template <typename Ty>
    using _vector_t = std::vector<Ty, _allocator_t<Ty>>;

    using _world_base = world_base<Alloc>;

    using _command_base = _command::_command_base<Alloc>;

    static constexpr std::size_t inline_size = 1024;

public:
    using allocator_type = Alloc;

    /// @brief Borrows from a non-null pool that must outlive this buffer.
    template <typename Al = Alloc>
    command_buffer(command_block_pool<Alloc>* pool, const Al& alloc = {})
        : pool_(pool), commands_(_allocator_t<_command_base*>{ alloc }),
          blocks_(_allocator_t<std::byte*>{ alloc }), byte_alloc_(alloc),
          inline_(byte_alloc_.allocate(inline_size)) {}

    // The recorded commands point into the storage of the buffer.
    command_buffer(const command_buffer&)            = delete;
    command_buffer& operator=(const command_buffer&) = delete;
    command_buffer(command_buffer&&)                 = delete;
    command_buffer& operator=(command_buffer&&)      = delete;

    ~command_buffer() {
        for (auto* command : commands_) {
            _command_base::destroy(command);
        }
        _release_blocks();
        byte_alloc_.deallocate(inline_, inline_size);
    }

    ATOM_ATTRS(ATOM_NODISCARD) constexpr Alloc get_allocator() const noexcept {
        return Alloc{ commands_.get_allocator() };
    }

    /// @brief Forgets the recorded commands and gives the borrowed blocks
    /// back to the pool; the commands must have been destroyed.
    void reset() noexcept {
        inframe_index_ = 0;
        commands_.clear();
        _release_blocks();
        current_ = 0;
        offset_  = 0;
    }

    future_entity_t spawn() {
        using command = _command::_spawn<Alloc>;

        auto* const ptr = _assure<command>();
        const auto fut  = future_entity_t{ inframe_index_++ };
        ::new (ptr) command{ fut };
        _append(ptr);
        return fut;
    }

    template <component... Components>
    requires(std::same_as<Components, std::remove_cvref_t<Components>> && ...)
    future_entity_t spawn() {
        using command = _command::_spawn_with_comps<Alloc, Components...>;

        auto* const ptr = _assure<command>();
        const auto fut  = future_entity_t{ inframe_index_++ };
        ::new (ptr) command{ fut };
        _append(ptr);
        return fut;
    }

    template <component... Components>
    future_entity_t spawn(Components&&... components) {
        using command = _command::_spawn_with_value<
            Alloc, std::remove_cvref_t<Components>...>;

        auto* const ptr = _assure<command>();
        const auto fut  = future_entity_t{ inframe_index_++ };
        ::new (ptr) command{ fut, std::forward<Components>(components)... };
        _append(ptr);
        return fut;
    }

    template <component... Components>
    requires(std::same_as<Components, std::remove_cvref_t<Components>> && ...)
    void add_components(future_entity_t entity) {
        using command = _command::_add_comps_for_fut<Alloc, Components...>;

        auto* const ptr = _assure<command>();
        ::new (ptr) command{ entity };
        _append(ptr);
    }

    template <component... Components>
    void add_components(future_entity_t entity, Components&&... components) {
        using command = _command::_add_comps_for_fut_with_value<
            Alloc, std::remove_cvref_t<Components>...>;

        auto* const ptr = _assure<command>();
        ::new (ptr) command{ entity, std::forward<Components>(components)... };
        _append(ptr);
    }

    template <component... Components>
    requires(std::same_as<Components, std::remove_cvref_t<Components>> && ...)
    void add_components(entity_t entity) {
        using command = _command::_add_comps<Alloc, Components...>;

        auto* const ptr = _assure<command>();
        ::new (ptr) command{ entity };
        _append(ptr);
    }

    template <component... Components>
    void add_components(entity_t entity, Components&&... components) {
        using command = _command::_add_comps_with_value<
            Alloc, std::remove_cvref_t<Components>...>;

        auto* const ptr = _assure<command>();
        ::new (ptr) command{ entity, std::forward<Components>(components)... };
        _append(ptr);
    }

    template <component... Components>
    requires(std::same_as<Components, std::remove_cvref_t<Components>> && ...)
    void remove_components(future_entity_t entity) {
        using command = _command::_remove_comps_for_fut<Alloc, Components...>;

        auto* const ptr = _assure<command>();
        ::new (ptr) command{ entity };
        _append(ptr);
    }

    template <component... Components>
    requires(std::same_as<Components, std::remove_cvref_t<Components>> && ...)
    void remove_components(entity_t entity) {
        using command = _command::_remove_comps<Alloc, Components...>;

        auto* const ptr = _assure<command>();
        ::new (ptr) command{ entity };
        _append(ptr);
    }

    void kill(future_entity_t entity) {
        using command = _command::_kill_fut<Alloc>;

        auto* const ptr = _assure<command>();
        ::new (ptr) command{ entity };
        _append(ptr);
    }

    void kill(entity_t entity) {
        using command = _command::_kill<Alloc>;

        auto* const ptr = _assure<command>();
        ::new (ptr) command{ entity };
        _append(ptr);
    }

    /// @brief Applies and destroys the recorded commands, then resets the
    /// buffer. If a command throws, it and the ones after it are destroyed
    /// without being applied and the buffer is reset, so that the buffer is
    /// clean when it is reused.
    void apply(world_base<Alloc>& world) {
        std::size_t next = 0;
        auto guard       = make_exception_guard([this, &next]() noexcept {
            for (; next < commands_.size(); ++next) {
                _command_base::destroy(commands_[next]);
            }
            reset();
        });

        _vector_t<entity_t> future_map(
            inframe_index_, commands_.get_allocator());

        while (next < commands_.size()) {
            _command_base* const cmd = commands_[next];
            (*cmd)(world, future_map);
            ++next;
            _command_base::destroy(cmd);
        }

        guard.dismiss();
        // Every command is destroyed; the blocks go back to the pool.
        reset();
    }

private:
    void _append(_command_base* command) {
        auto guard = make_exception_guard([command]() noexcept {
            _command_base::destroy(command);
        });
        commands_.push_back(command);
        guard.dismiss();
    }

    /// @brief Reserves suitably aligned storage for a command.
    template <typename Command>
    std::byte* _assure_impl() {
        constexpr auto size  = sizeof(Command);
        constexpr auto align = alignof(Command);

        static_assert(
            size <= command_block_size / 2,
            "too many components or some components have huge inner storage");

        // Region 0 is the inline storage, region N the N-th borrowed block.
        std::byte* base = current_ == 0 ? inline_ : blocks_[current_ - 1];
        const std::size_t capacity =
            current_ == 0 ? inline_size : command_block_size;
        void* aligned = base + offset_;
        auto space    = capacity - offset_;
        if (std::align(align, size, aligned, space) != nullptr) {
            offset_ = capacity - space + size;
            return static_cast<std::byte*>(aligned);
        }

        // The region is full: borrow a block, which goes back to the pool
        // once the commands are applied.
        std::byte* block = pool_->acquire();
        auto guard       = make_exception_guard([this, block]() noexcept {
            pool_->release(block);
        });
        blocks_.push_back(block);
        guard.dismiss();
        ++current_;
        aligned = block;
        space   = command_block_size;
        std::align(align, size, aligned, space);
        offset_ = command_block_size - space + size;
        return static_cast<std::byte*>(aligned);
    }

    /// @brief Reserves suitably aligned storage for a command.
    template <typename Command>
    _command_base* _assure() {
        return reinterpret_cast<_command_base*>(_assure_impl<Command>());
    }

    void _release_blocks() noexcept {
        for (std::byte* block : blocks_) {
            pool_->release(block);
        }
        blocks_.clear();
    }

    /// index in one frame.
    index_t inframe_index_{};
    /// current writing command buffer.
    std::size_t current_{};
    /// offset in current writing command buffer.
    std::size_t offset_{};

    /// pool from which command blocks are borrowed
    command_block_pool<Alloc>* pool_;
    /// commands pointer
    _vector_t<_command_base*> commands_;
    /// blocks borrowed from the pool once the inline storage is full
    _vector_t<std::byte*> blocks_;
    ATOM_NO_UNIQUE_ADDR _allocator_t<std::byte> byte_alloc_;
    std::byte* inline_;
};

} // namespace neutron

namespace std {

template <typename Alloc>
struct uses_allocator<neutron::command_buffer<Alloc>, Alloc> :
    std::true_type {};

} // namespace std

#ifdef __clang__
#elif defined(__GNUC__)
    #pragma GCC diagnostic pop
#endif
