// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <atomic>
    #include <bit>
    #include <cstddef>
    #include <cstdint>
    #include <forward_list>
    #include <memory>
    #include <utility>
    #include <vector>
#endif
#include "neutron/detail/ecs/concepts/component.hpp"
#include "neutron/detail/memory/rebind_alloc.hpp"
#include "neutron/detail/reflection/hash.hpp"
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

    template <typename Value>
    using _list_t = std::forward_list<Value, _alloc_t<Value>>;

    static constexpr std::size_t
        _units(std::size_t count, unsigned int shift) noexcept {
        return count == 0 ? 0 : 1 + ((count - 1) >> shift);
    }

    struct observer_node : observer_state {
        _vector_t<tick> seen_storage;
        _vector_t<publication> own_storage;

        observer_node(
            const void* identity, column_state* owner, unsigned int bits,
            std::size_t capacity, std::size_t own_count, const Alloc& alloc)
            : observer_state{ .key = identity, .column = owner, .shift = bits },
              seen_storage(_units(capacity, bits), 0, alloc),
              own_storage(own_count, publication{}, alloc) {
            _bind();
        }

        observer_node(
            const observer_node& source, column_state* owner,
            const Alloc& alloc)
            : observer_state{ .key        = source.key,
                              .column     = owner,
                              .shift      = source.shift,
                              .resume     = source.resume,
                              .clock_seen = source.clock_seen },
              seen_storage(source.seen_storage, alloc),
              own_storage(source.own_storage, alloc) {
            _bind();
        }

        observer_node(const observer_node&)            = delete;
        observer_node& operator=(const observer_node&) = delete;
        observer_node(observer_node&&)                 = delete;
        observer_node& operator=(observer_node&&)      = delete;
        ~observer_node() noexcept                      = default;

        void grow(std::size_t capacity, std::size_t col_units) {
            seen_storage.resize(_units(capacity, this->shift), 0);
            if (this->shift < this->column->shift) {
                own_storage.resize(col_units, publication{});
            }
            _bind();
        }

        void reset() noexcept {
            this->resume     = 0;
            this->clock_seen = 0;
            std::ranges::fill(own_storage, publication{});
        }

    private:
        void _bind() noexcept {
            this->seen = seen_storage.data();
            this->own  = own_storage.empty() ? nullptr : own_storage.data();
        }
    };

    struct column_node : column_state {
        _list_t<observer_node> observers;
        _vector_t<tick> storage;

        column_node(
            hash_t component, unsigned int bits, bool blocked,
            const Alloc& alloc)
            : column_state{ .hash = component, .shift = bits, .gpu = blocked },
              observers(alloc), storage(alloc) {}

        column_node(const column_node& source, const Alloc& alloc)
            : column_state{ .hash  = source.hash,
                            .shift = source.shift,
                            .gpu   = source.gpu,
                            .clock = source.clock },
              observers(alloc), storage(source.storage, alloc) {
            if (source.current != nullptr) {
                bind_current();
            }
            auto tail = observers.before_begin();
            for (const auto& reader : source.observers) {
                tail = observers.emplace_after(tail, reader, this, alloc);
            }
        }

        column_node(const column_node&)            = delete;
        column_node& operator=(const column_node&) = delete;
        column_node(column_node&&)                 = delete;
        column_node& operator=(column_node&&)      = delete;
        ~column_node() noexcept                    = default;

        void bind_current() {
            this->current = storage.data();
            if (this->current == nullptr) {
                storage.reserve(1);
                this->current = storage.data();
            }
        }

        void activate(std::size_t capacity) {
            if (this->current == nullptr) {
                storage.assign(_units(capacity, this->shift), this->clock);
                bind_current();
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

    template <typename Self>
    ATOM_ATTRS(ATOM_NODISCARD)
    static auto _find(Self& self, hash_t component) noexcept {
        for (auto& item : self.columns_) {
            if (item.hash == component) {
                return &item;
            }
        }
        return static_cast<decltype(&*self.columns_.begin())>(nullptr);
    }

    auto _ensure(hash_t component, unsigned int shift, bool gpu)
        -> column_node* {
        if (auto* existing = _find(*this, component)) {
            return existing;
        }
        return &columns_.emplace_front(
            component, shift, gpu, Alloc{ columns_.get_allocator() });
    }

    template <component Component>
    auto _ensure_column() -> column_node* {
        using value = std::remove_cvref_t<Component>;
        return _ensure(
            hash_of<value>(),
            static_cast<unsigned int>(std::countr_zero(change_stride<value>)),
            gpu_component<value>);
    }

    _list_t<column_node> columns_;

public:
    explicit change_table(const Alloc& alloc) noexcept : columns_(alloc) {}

    change_table(const change_table& other, const Alloc& alloc)
        : columns_(alloc) {
        auto tail = columns_.before_begin();
        for (const auto& src_col : other.columns_) {
            tail = columns_.emplace_after(tail, src_col, alloc);
        }
    }

    change_table(const change_table&)            = delete;
    change_table& operator=(const change_table&) = delete;
    change_table(change_table&&) noexcept        = default;
    change_table& operator=(change_table&&)      = delete;
    ~change_table() noexcept                     = default;

    template <component Component>
    ATOM_ATTRS(ATOM_NODISCARD)
    auto ensure_column() -> column_state* {
        return _ensure_column<Component>();
    }

    template <component Component>
    ATOM_ATTRS(ATOM_NODISCARD)
    auto track(const void* key, std::size_t stride, std::size_t capacity)
        -> observer_state* {
        auto* item = _ensure_column<Component>();
        item->activate(capacity);
        for (auto& reader : item->observers) {
            if (reader.key == key) {
                return &reader;
            }
        }
        const auto rshift = static_cast<unsigned int>(std::countr_zero(stride));
        const std::size_t own_count =
            rshift < item->shift ? item->storage.size() : 0;
        return &item->observers.emplace_front(
            key, item, rshift, capacity, own_count,
            Alloc{ columns_.get_allocator() });
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    bool pending(hash_t hash, std::size_t row) const noexcept {
        const auto* item = _find(*this, hash);
        if (item == nullptr || item->current == nullptr) {
            return false;
        }
        const auto index   = row >> item->shift;
        const auto current = item->current[index];
        for (const auto& reader : item->observers) {
            const auto visible = reader.own == nullptr
                                     ? current
                                     : reader.own[index].visible(current);
            if (reader.seen[row >> reader.shift] != visible ||
                (reader.resume != 0 &&
                 (reader.resume >> reader.shift) == (row >> reader.shift))) {
                return true;
            }
        }
        return false;
    }

    bool mark(hash_t hash, std::size_t first, std::size_t end) noexcept {
        auto* item = _find(*this, hash);
        if (item == nullptr || item->current == nullptr) {
            return false;
        }
        item->mark(first, end);
        return true;
    }

    void grow(std::size_t capacity) {
        for (auto& item : columns_) {
            if (item.current == nullptr) {
                continue;
            }
            item.storage.resize(_units(capacity, item.shift), 1);
            item.bind_current();
            const auto col_units = item.storage.size();
            for (auto& reader : item.observers) {
                reader.grow(capacity, col_units);
            }
        }
    }

    void append(std::size_t first, std::size_t count) noexcept {
        for (auto& item : columns_) {
            item.mark(first, first + count);
        }
    }

    void erase(std::size_t index, std::size_t last) noexcept {
        for (auto& item : columns_) {
            if (item.current == nullptr) {
                continue;
            }
            if (item.gpu) {
                item.current[index >> item.shift] = ++item.clock;
            } else {
                item.current[index] = item.current[last];
            }
            for (auto& reader : item.observers) {
                if (reader.shift == 0) {
                    reader.seen[index] = item.gpu ? 0 : reader.seen[last];
                }
            }
        }
    }

    void clear() noexcept {
        for (auto& item : columns_) {
            for (auto& reader : item.observers) {
                reader.reset();
            }
        }
    }
};

} // namespace neutron::_archetype

/*! @endcond */
