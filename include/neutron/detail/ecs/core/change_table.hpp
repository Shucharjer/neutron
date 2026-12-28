// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <atomic>
    #include <bit>
    #include <cstddef>
    #include <cstdint>
    #include <memory>
    #include <utility>
    #include <vector>
#endif
#include "neutron/detail/ecs/concepts/component.hpp"
#include "neutron/detail/memory/rebind_alloc.hpp"
#include "neutron/detail/memory/using_allocator.hpp"
#include "neutron/detail/reflection/hash.hpp"
#include "neutron/detail/utility/completion_guard.hpp"
#include "neutron/detail/utility/macros.hpp"

/*! @cond TURN_OFF_DOXYGEN */

namespace neutron::_archetype {

using tick = std::uint64_t;

template <component Component>
inline constexpr std::size_t change_stride =
    gpu_component<Component> ? contiguous_limit_of<Component>() : 1;

/// @brief Maps a self-published block version back to the prior external tick.
struct publication {
    tick input{};
    tick output{};

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr tick visible(tick current) const noexcept {
        return current == output ? input : current;
    }
};

/// @brief Allocator-independent state of a tracked component column.
///
/// Nodes remain at stable addresses for the lifetime of their archetype, while
/// `current` follows vector reallocations on `grow()`.
struct column_state {
    hash_t hash{};
    unsigned int shift{};
    bool gpu{};
    tick clock{ 1 };
    tick* current{};

    template <bool ConcurrentSafe = false>
    ATOM_ATTRS(ATOM_NODISCARD)
    tick next_tick() noexcept {
        if constexpr (ConcurrentSafe) {
            return std::atomic_ref<tick>{ clock }.fetch_add(
                       1, std::memory_order_relaxed) +
                   1;
        } else {
            return ++clock;
        }
    }
};

/// @brief Allocator-independent state of one change observer on a column.
struct observer_state {
    const void* key{};
    column_state* column{};
    unsigned int shift{};
    std::size_t resume{};
    tick clock_seen{};
    tick* seen{};
    publication* own{};
};

/// @brief Per-archetype table of component column versions and observer
/// cursors.
template <typename Alloc>
class change_table {
    template <typename Value>
    using _alloc_t = rebind_alloc_t<Alloc, Value>;

    template <typename Value>
    using _vector_t = std::vector<Value, _alloc_t<Value>>;

    static constexpr std::size_t
        _units(std::size_t count, unsigned int shift) noexcept {
        return count == 0 ? 0 : 1 + ((count - 1) >> shift);
    }

    struct observer_node : observer_state {
        observer_node* next{};
        _vector_t<tick> seen_storage;
        _vector_t<publication> own_storage;

        observer_node(
            const void* identity, column_state* owner, unsigned int bits,
            std::size_t capacity, std::size_t own_count, const Alloc& alloc)
            : observer_state{ .key        = identity,
                              .column     = owner,
                              .shift      = bits,
                              .resume     = 0,
                              .clock_seen = 0,
                              .seen       = nullptr,
                              .own        = nullptr },
              seen_storage(_units(capacity, bits), 0, alloc),
              own_storage(own_count, publication{}, alloc) {
            this->seen = seen_storage.data();
            this->own  = own_storage.empty() ? nullptr : own_storage.data();
        }

        observer_node(
            const observer_node& source, column_state* owner,
            const Alloc& alloc)
            : observer_state{ .key        = source.key,
                              .column     = owner,
                              .shift      = source.shift,
                              .resume     = source.resume,
                              .clock_seen = source.clock_seen,
                              .seen       = nullptr,
                              .own        = nullptr },
              seen_storage(source.seen_storage, alloc),
              own_storage(source.own_storage, alloc) {
            this->seen = seen_storage.data();
            this->own  = own_storage.empty() ? nullptr : own_storage.data();
        }

        void grow(std::size_t capacity, std::size_t col_units) {
            seen_storage.resize(_units(capacity, this->shift), 0);
            this->seen = seen_storage.data();
            if (this->shift < this->column->shift) {
                own_storage.resize(col_units, publication{});
                this->own = own_storage.empty() ? nullptr : own_storage.data();
            }
        }

        void reset() noexcept {
            this->resume     = 0;
            this->clock_seen = 0;
            std::ranges::fill(own_storage, publication{});
        }
    };

    struct column_node : column_state {
        column_node* next{};
        observer_node* observers{};
        _vector_t<tick> storage;

        column_node(
            hash_t component, unsigned int bits, bool blocked,
            const Alloc& alloc)
            : column_state{ .hash    = component,
                            .shift   = bits,
                            .gpu     = blocked,
                            .clock   = 1,
                            .current = nullptr },
              storage(alloc) {}

        column_node(const column_node& source, const Alloc& alloc)
            : column_state{ .hash    = source.hash,
                            .shift   = source.shift,
                            .gpu     = source.gpu,
                            .clock   = source.clock,
                            .current = nullptr },
              storage(source.storage, alloc) {
            if (!storage.empty()) {
                this->current = storage.data();
            }
        }

        void activate(std::size_t capacity) {
            if (this->current == nullptr) {
                storage.assign(_units(capacity, this->shift), this->clock);
                this->current = storage.data();
                if (this->current == nullptr) {
                    storage.reserve(1);
                    this->current = storage.data();
                }
            }
        }

        void mark(std::size_t first, std::size_t end) noexcept {
            if (this->current == nullptr || first >= end) {
                return;
            }
            const tick stamp = ++this->clock;
            std::fill(
                this->current + (first >> this->shift),
                this->current + _units(end, this->shift), stamp);
        }
    };

    using _col_alloc_t = _alloc_t<column_node>;
    using _obs_alloc_t = _alloc_t<observer_node>;

    template <typename NodeAlloc, typename... Args>
    static auto _new_node(NodeAlloc& alloc, Args&&... args) {
        auto* ptr  = neutron::allocate(alloc, 1);
        auto guard = make_exception_guard([&alloc, ptr]() noexcept {
            neutron::deallocate(alloc, ptr, 1);
        });
        std::allocator_traits<NodeAlloc>::construct(
            alloc, std::to_address(ptr), std::forward<Args>(args)...);
        guard.dismiss();
        return std::to_address(ptr);
    }

    template <typename NodeAlloc, typename Node>
    static void _delete_node(NodeAlloc& alloc, Node* ptr) noexcept {
        std::allocator_traits<NodeAlloc>::destroy(alloc, ptr);
        neutron::deallocate(alloc, ptr, 1);
    }

    void _release_all() noexcept {
        _col_alloc_t col_alloc{ alloc_ };
        _obs_alloc_t obs_alloc{ alloc_ };
        auto* col = head_;
        head_     = nullptr;
        while (col != nullptr) {
            auto* next_col = col->next;
            auto* obs      = col->observers;
            while (obs != nullptr) {
                auto* next_obs = obs->next;
                _delete_node(obs_alloc, obs);
                obs = next_obs;
            }
            _delete_node(col_alloc, col);
            col = next_col;
        }
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    auto _lookup(hash_t component) const noexcept -> column_node* {
        for (auto* item = head_; item != nullptr; item = item->next) {
            if (item->hash == component) {
                return item;
            }
        }
        return nullptr;
    }

    auto _ensure(hash_t component, unsigned int shift, bool gpu)
        -> column_node* {
        if (auto* existing = _lookup(component)) {
            return existing;
        }
        _col_alloc_t col_alloc{ alloc_ };
        auto* created =
            _new_node(col_alloc, component, shift, gpu, Alloc{ alloc_ });
        created->next = head_;
        head_         = created;
        return created;
    }

    ATOM_NO_UNIQUE_ADDR _col_alloc_t alloc_;
    column_node* head_{ nullptr };

public:
    explicit change_table(const Alloc& alloc) noexcept : alloc_(alloc) {}

    change_table(const change_table& other, const Alloc& alloc)
        : alloc_(alloc) {
        auto guard = make_exception_guard([this]() noexcept {
            _release_all();
        });
        _col_alloc_t col_alloc{ alloc_ };
        _obs_alloc_t obs_alloc{ alloc_ };
        column_node** col_tail = &head_;
        for (const auto* src_col = other.head_; src_col != nullptr;
             src_col             = src_col->next) {
            auto* dst_col           = _new_node(col_alloc, *src_col, alloc);
            *col_tail               = dst_col;
            col_tail                = &dst_col->next;
            observer_node** ob_tail = &dst_col->observers;
            for (const auto* src_obs = src_col->observers; src_obs != nullptr;
                 src_obs             = src_obs->next) {
                auto* dst_obs = _new_node(obs_alloc, *src_obs, dst_col, alloc);
                *ob_tail      = dst_obs;
                ob_tail       = &dst_obs->next;
            }
        }
        guard.dismiss();
    }

    change_table(const change_table&)            = delete;
    change_table& operator=(const change_table&) = delete;

    change_table(change_table&& other) noexcept
        : alloc_(std::move(other.alloc_)),
          head_(std::exchange(other.head_, nullptr)) {}

    change_table& operator=(change_table&&) = delete;

    ~change_table() noexcept { _release_all(); }

    template <component Component>
    ATOM_ATTRS(ATOM_NODISCARD)
    auto ensure_column() -> column_state* {
        using value = std::remove_cvref_t<Component>;
        return _ensure(
            hash_of<value>(),
            static_cast<unsigned int>(std::countr_zero(change_stride<value>)),
            gpu_component<value>);
    }

    template <component Component>
    ATOM_ATTRS(ATOM_NODISCARD)
    auto track(const void* key, std::size_t stride, std::size_t capacity)
        -> observer_state* {
        using value = std::remove_cvref_t<Component>;
        auto* item  = _ensure(
            hash_of<value>(),
            static_cast<unsigned int>(std::countr_zero(change_stride<value>)),
            gpu_component<value>);
        item->activate(capacity);
        for (auto* reader = item->observers; reader != nullptr;
             reader       = reader->next) {
            if (reader->key == key) {
                return reader;
            }
        }
        const auto rshift = static_cast<unsigned int>(std::countr_zero(stride));
        const std::size_t own_count =
            rshift < item->shift ? item->storage.size() : 0;
        _obs_alloc_t obs_alloc{ alloc_ };
        auto* reader = _new_node(
            obs_alloc, key, item, rshift, capacity, own_count, Alloc{ alloc_ });
        reader->next    = item->observers;
        item->observers = reader;
        return reader;
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    bool pending(hash_t hash, std::size_t row) const noexcept {
        const auto* item = _lookup(hash);
        if (item == nullptr || item->current == nullptr) {
            return false;
        }
        const auto index   = row >> item->shift;
        const auto current = item->current[index];
        for (const auto* reader = item->observers; reader != nullptr;
             reader             = reader->next) {
            const auto visible = reader->own == nullptr
                                     ? current
                                     : reader->own[index].visible(current);
            if (reader->seen[row >> reader->shift] != visible ||
                (reader->resume != 0 &&
                 (reader->resume >> reader->shift) == (row >> reader->shift))) {
                return true;
            }
        }
        return false;
    }

    bool mark(hash_t hash, std::size_t first, std::size_t end) noexcept {
        auto* item = _lookup(hash);
        if (item == nullptr || item->current == nullptr) {
            return false;
        }
        item->mark(first, end);
        return true;
    }

    void grow(std::size_t capacity) {
        for (auto* item = head_; item != nullptr; item = item->next) {
            if (item->current == nullptr) {
                continue;
            }
            item->storage.resize(_units(capacity, item->shift), 1);
            item->current = item->storage.data();
            if (item->current == nullptr) {
                item->storage.reserve(1);
                item->current = item->storage.data();
            }
            const auto col_units = item->storage.size();
            for (auto* reader = item->observers; reader != nullptr;
                 reader       = reader->next) {
                reader->grow(capacity, col_units);
            }
        }
    }

    void append(std::size_t first, std::size_t count) noexcept {
        for (auto* item = head_; item != nullptr; item = item->next) {
            item->mark(first, first + count);
        }
    }

    void erase(std::size_t index, std::size_t last) noexcept {
        for (auto* item = head_; item != nullptr; item = item->next) {
            if (item->current == nullptr) {
                continue;
            }
            if (item->gpu) {
                item->current[index >> item->shift] = ++item->clock;
                for (auto* reader = item->observers; reader != nullptr;
                     reader       = reader->next) {
                    if (reader->shift == 0) {
                        reader->seen[index] = 0;
                    }
                }
            } else {
                item->current[index] = item->current[last];
                for (auto* reader = item->observers; reader != nullptr;
                     reader       = reader->next) {
                    if (reader->shift == 0) {
                        reader->seen[index] = reader->seen[last];
                    }
                }
            }
        }
    }

    void clear() noexcept {
        for (auto* item = head_; item != nullptr; item = item->next) {
            for (auto* reader = item->observers; reader != nullptr;
                 reader       = reader->next) {
                reader->reset();
            }
        }
    }
};

} // namespace neutron::_archetype

/*! @endcond */
