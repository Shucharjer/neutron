// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
    #include <atomic>
    #include <bit>
    #include <concepts>
    #include <cstddef>
    #include <iterator>
    #include <ranges>
    #include <tuple>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/ecs/concepts/component.hpp"
#include "neutron/detail/ecs/concepts/entity.hpp"
#include "neutron/detail/ecs/core/archetype.hpp"
#include "neutron/detail/ecs/core/change_table.hpp"
#include "neutron/detail/metafn/definition.hpp"
#include "neutron/detail/utility/macros.hpp"

/*! @cond TURN_OFF_DOXYGEN */

namespace neutron::_query {

/// @brief Pre-fetched column tick pointer and monotonic stamp for writes.
template <typename Component, std::size_t ColumnIndex, bool ConcurrentSafe>
struct write_slot {
    using value_type                   = std::remove_cvref_t<Component>;
    static constexpr std::size_t index = ColumnIndex;
    static constexpr std::size_t width = _archetype::change_stride<value_type>;
    static constexpr auto shift =
        static_cast<unsigned int>(std::countr_zero(width));

    _archetype::tick* ATOM_RESTRICT current{};
    _archetype::tick stamp{};

    constexpr write_slot() noexcept = default;

    write_slot(_archetype::column_state* col, bool has_rows) noexcept {
        if (has_rows && col != nullptr && col->current != nullptr) {
            current = col->current;
            stamp   = col->template next_tick<ConcurrentSafe>();
        }
    }

    constexpr void touch(std::size_t row) const noexcept {
        if (current != nullptr) {
            const auto unit = row >> shift;
            if constexpr (ConcurrentSafe) {
                std::atomic_ref<_archetype::tick>{ current[unit] }.store(
                    stamp, std::memory_order_relaxed);
            } else {
                current[unit] = stamp;
            }
        }
    }

    void mark(std::size_t row, std::size_t count) const noexcept {
        if (current == nullptr || count == 0) {
            return;
        }
        const auto first = row >> shift;
        const auto last  = (row + count - 1) >> shift;
        if constexpr (ConcurrentSafe) {
            for (auto unit = first; unit <= last; ++unit) {
                std::atomic_ref<_archetype::tick>{ current[unit] }.store(
                    stamp, std::memory_order_relaxed);
            }
        } else {
            std::fill(current + first, current + last + 1, stamp);
        }
    }

    static void mark_column(
        _archetype::column_state* col, std::size_t row,
        std::size_t count) noexcept {
        if (count == 0 || col == nullptr || col->current == nullptr) {
            return;
        }
        const auto next_stamp = col->template next_tick<ConcurrentSafe>();
        const auto first      = row >> shift;
        const auto last       = (row + count - 1) >> shift;
        if constexpr (ConcurrentSafe) {
            for (auto unit = first; unit <= last; ++unit) {
                std::atomic_ref<_archetype::tick>{ col->current[unit] }.store(
                    next_stamp, std::memory_order_relaxed);
            }
        } else {
            std::fill(
                col->current + first, col->current + last + 1, next_stamp);
        }
    }
};

template <typename... Slots>
struct row_writes : Slots... {
    constexpr row_writes() noexcept = default;

    explicit row_writes(const auto& entry) noexcept
        : Slots(entry.writes.items[Slots::index], entry.size() != 0)... {}

    constexpr void touch(std::size_t row) const noexcept {
        (Slots::touch(row), ...);
    }

    void mark(std::size_t row, std::size_t count) const noexcept {
        (Slots::mark(row, count), ...);
    }
};

template <>
struct row_writes<> {
    constexpr row_writes() noexcept = default;
    explicit constexpr row_writes(const auto&) noexcept {}
    constexpr void touch(std::size_t) const noexcept {}
    constexpr void mark(std::size_t, std::size_t) const noexcept {}
};

template <typename Component, std::size_t ObsIndex, std::size_t Stride>
struct self_write_slot {
    using value_type                   = std::remove_cvref_t<Component>;
    static constexpr std::size_t index = ObsIndex;
    static constexpr std::size_t width = _archetype::change_stride<value_type>;
    static constexpr auto width_shift =
        static_cast<unsigned int>(std::countr_zero(width));
    static constexpr auto stride_shift =
        static_cast<unsigned int>(std::countr_zero(Stride));

    _archetype::observer_state* obs{};
    mutable _archetype::tick stamp{};

    constexpr self_write_slot() noexcept = default;

    explicit constexpr self_write_slot(
        _archetype::observer_state* state) noexcept
        : obs(state) {}

    void publish(std::size_t row) const noexcept {
        if (stamp == 0) [[unlikely]] {
            stamp = obs->column->template next_tick<false>();
        }
        const auto unit = row >> width_shift;
        if constexpr (width > Stride) {
            auto& pub  = obs->own[unit];
            pub.input  = pub.visible(obs->column->current[unit]);
            pub.output = stamp;
            obs->column->current[unit] = stamp;
        } else {
            obs->column->current[unit]     = stamp;
            obs->seen[row >> stride_shift] = stamp;
        }
    }
};

template <typename DirectWrites, typename... SelfSlots>
struct combined_writes : DirectWrites, SelfSlots... {
    constexpr combined_writes() noexcept = default;

    explicit combined_writes(const auto& entry) noexcept
        : DirectWrites(entry),
          SelfSlots(entry.reads.items[SelfSlots::index])... {}

    void touch(std::size_t row) const noexcept {
        DirectWrites::touch(row);
        (SelfSlots::publish(row), ...);
    }

    void mark(std::size_t row, std::size_t count) const noexcept {
        if (count == 0) {
            return;
        }
        DirectWrites::mark(row, count);
        (SelfSlots::publish(row), ...);
    }
};

template <
    typename Component, std::size_t ObsIndex, std::size_t Stride,
    bool SelfWrite = false>
struct read_cursor {
    using value_type                   = std::remove_cvref_t<Component>;
    static constexpr std::size_t width = _archetype::change_stride<value_type>;
    static constexpr auto width_shift =
        static_cast<unsigned int>(std::countr_zero(width));
    static constexpr auto stride_shift =
        static_cast<unsigned int>(std::countr_zero(Stride));

    _archetype::observer_state* obs{};
    _archetype::tick* ATOM_RESTRICT current{};
    _archetype::tick* ATOM_RESTRICT seen{};

    constexpr read_cursor() noexcept = default;

    explicit constexpr read_cursor(_archetype::observer_state* state) noexcept
        : obs(state), current(state->column->current), seen(state->seen) {}

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr _archetype::tick version(std::size_t row) const noexcept {
        const auto unit = row >> width_shift;
        const auto cur  = current[unit];
        if constexpr (width > Stride) {
            return obs->own[unit].visible(cur);
        } else {
            return cur;
        }
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr bool pending(std::size_t row) const noexcept {
        return version(row) != seen[row >> stride_shift];
    }

    constexpr void accept(std::size_t row, std::size_t next) const noexcept {
        seen[row >> stride_shift] = version(row);
        if constexpr (Stride > 1) {
            obs->resume = next;
        }
    }
};

template <typename Component, std::size_t ObsIndex, std::size_t Stride>
struct read_cursor<Component, ObsIndex, Stride, true> :
    read_cursor<Component, ObsIndex, Stride, false> {
    using _base = read_cursor<Component, ObsIndex, Stride, false>;
    using _base::_base;

    mutable _archetype::tick stamp{};

    void accept_and_publish(std::size_t row, std::size_t next) const noexcept {
        if (stamp == 0) [[unlikely]] {
            stamp = this->obs->column->template next_tick<false>();
        }
        const auto unit = row >> _base::width_shift;
        if constexpr (_base::width > Stride) {
            auto& pub      = this->obs->own[unit];
            const auto vis = pub.visible(this->current[unit]);
            this->seen[row >> _base::stride_shift] = vis;
            this->obs->resume                      = next;
            pub.input                              = vis;
            pub.output                             = stamp;
            this->current[unit]                    = stamp;
        } else {
            this->current[unit]                    = stamp;
            this->seen[row >> _base::stride_shift] = stamp;
            if constexpr (Stride > 1) {
                this->obs->resume = next;
            }
        }
    }
};

/// @brief Shared scanning state machine for row and chunk iterators.
template <
    typename Rows, typename Cursors, bool Fetch, std::size_t Stride,
    bool Blocks>
class cursor_scanner;

template <
    typename Rows, bool Fetch, std::size_t Stride, bool Blocks,
    typename... Cursors>
class cursor_scanner<Rows, type_list<Cursors...>, Fetch, Stride, Blocks> :
    private Cursors... {
    static_assert(Stride != 0 && std::has_single_bit(Stride));
    static constexpr bool _has_tracked = sizeof...(Cursors) != 0;
    static constexpr bool _flat_single = Stride == 1 &&
                                         sizeof...(Cursors) == 1 &&
                                         ((Cursors::width == 1) && ...);
    static constexpr bool _tracks_partial =
        sizeof...(Cursors) > 1 || (Fetch && _has_tracked);

    struct _empty_flag {};

    template <typename Cursor>
    static constexpr bool _is_self_write_cursor =
        requires(const Cursor& cur, std::size_t row, std::size_t next) {
            cur.accept_and_publish(row, next);
        };

protected:
    template <std::size_t... Is>
    cursor_scanner(const Rows& rows, std::index_sequence<Is...>)
        : Cursors(rows.reads.items[Is])..., rows_(&rows), size_(rows.size()) {
        if constexpr (_has_tracked) {
            if (size_ == 0 ||
                ((Cursors::obs->clock_seen == Cursors::obs->column->clock &&
                  Cursors::obs->resume == 0) ||
                 ...)) {
                row_ = size_;
                return;
            }
            started_clean_ = ((Cursors::obs->resume == 0) && ...);
        }
        _skip();
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr std::size_t current_row() const noexcept { return row_; }

    void accept_read() const noexcept {
        if constexpr (_has_tracked) {
            if (!accepted_) {
                const auto next = _next_resume();
                (Cursors::accept(row_, next), ...);
                accepted_ = true;
            }
        }
    }

    void accept_deref() const noexcept {
        if constexpr (_has_tracked) {
            if (!accepted_) {
                const auto next = _next_resume();
                (_accept_one<Cursors>(next), ...);
                accepted_ = true;
            }
        }
    }

    void advance() {
        accept_read();
        if constexpr (_has_tracked) {
            accepted_ = false;
        }
        if constexpr (Blocks) {
            row_ += Stride - (row_ & (Stride - 1));
        } else {
            ++row_;
        }
        _skip();
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr bool at_end() const noexcept { return row_ >= size_; }

private:
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr std::size_t _next_resume() const noexcept {
        if constexpr (!Blocks && Stride > 1) {
            return row_ + 1 < size_ && ((row_ + 1) & (Stride - 1)) != 0
                       ? row_ + 1
                       : 0;
        } else {
            return 0;
        }
    }

    template <typename Cursor>
    void _accept_one(std::size_t next) const noexcept {
        if constexpr (_is_self_write_cursor<Cursor>) {
            Cursor::accept_and_publish(row_, next);
        } else {
            Cursor::accept(row_, next);
        }
    }

    void _finish_clean() noexcept {
        if constexpr (_has_tracked) {
            bool complete = started_clean_;
            if constexpr (_tracks_partial) {
                complete = complete && all_consumed_;
            }
            if (complete) {
                ((Cursors::obs->clock_seen = Cursors::obs->column->clock), ...);
            }
        }
    }

    static std::size_t _advance_clean_flat(
        const _archetype::tick* ATOM_RESTRICT cur,
        const _archetype::tick* ATOM_RESTRICT seen, std::size_t pos,
        std::size_t limit) noexcept {
        ++pos;
        while (pos + 4 <= limit) {
            const auto d0 = cur[pos] ^ seen[pos];
            const auto d1 = cur[pos + 1] ^ seen[pos + 1];
            const auto d2 = cur[pos + 2] ^ seen[pos + 2];
            const auto d3 = cur[pos + 3] ^ seen[pos + 3];
            if (((d0 | d1) | (d2 | d3)) != 0) {
                break;
            }
            pos += 4;
        }
        while (pos < limit && cur[pos] == seen[pos]) {
            ++pos;
        }
        return pos;
    }

    void _skip_flat_single() {
        const auto* ATOM_RESTRICT cur  = (Cursors::current, ...);
        const auto* ATOM_RESTRICT seen = (Cursors::seen, ...);
        while (row_ < size_) {
            if (cur[row_] == seen[row_]) {
                row_ = _advance_clean_flat(cur, seen, row_, size_);
                if (row_ >= size_) {
                    break;
                }
            }
            if constexpr (Fetch) {
                if (!rows_->fetch(row_)) {
                    all_consumed_ = false;
                    ++row_;
                    continue;
                }
            }
            return;
        }
        _finish_clean();
    }

    bool _try_skip_unmatched_block() noexcept {
        if constexpr (!_has_tracked) {
            return false;
        } else {
            if ((row_ & (Stride - 1)) != 0 || (Cursors::pending(row_) && ...)) {
                return false;
            }
            if constexpr (Stride > 1) {
                const auto resume = (std::max)({ Cursors::obs->resume... });
                if (resume > row_ && resume - row_ < Stride && resume < size_) {
                    row_ = resume;
                    return false;
                }
            }
            if constexpr (sizeof...(Cursors) > 1) {
                if ((Cursors::pending(row_) || ...)) {
                    all_consumed_ = false;
                }
            }
            row_ += Stride;
            return true;
        }
    }

    void _skip_general() {
        while (row_ < size_) {
            if (_try_skip_unmatched_block()) {
                continue;
            }
            if constexpr (Fetch) {
                if (!rows_->fetch(row_)) {
                    if constexpr (_tracks_partial) {
                        all_consumed_ = false;
                    }
                    ++row_;
                    continue;
                }
            }
            return;
        }
        _finish_clean();
    }

    void _skip() {
        if constexpr (_flat_single) {
            _skip_flat_single();
        } else {
            _skip_general();
        }
    }

    const Rows* rows_;
    std::size_t size_;
    std::size_t row_{ 0 };
    ATOM_NO_UNIQUE_ADDR
    mutable std::conditional_t<_has_tracked, bool, _empty_flag> accepted_{};
    ATOM_NO_UNIQUE_ADDR
    std::conditional_t<_has_tracked, bool, _empty_flag> started_clean_{};
    ATOM_NO_UNIQUE_ADDR
    std::conditional_t<_tracks_partial, bool, _empty_flag> all_consumed_{ [] {
        if constexpr (_tracks_partial) {
            return true;
        } else {
            return _empty_flag{};
        }
    }() };
};

template <
    typename Rows, typename Cursors, bool Fetch, std::size_t Stride,
    bool Blocks>
class matching_rows;

template <
    typename Rows, bool Fetch, std::size_t Stride, bool Blocks,
    typename... Cursors>
class matching_rows<Rows, type_list<Cursors...>, Fetch, Stride, Blocks> :
    public std::ranges::view_interface<
        matching_rows<Rows, type_list<Cursors...>, Fetch, Stride, Blocks>> {
    using _scanner =
        cursor_scanner<Rows, type_list<Cursors...>, Fetch, Stride, Blocks>;

public:
    class iterator : private _scanner {
    public:
        using value_type       = std::size_t;
        using difference_type  = std::ptrdiff_t;
        using iterator_concept = std::input_iterator_tag;

        explicit iterator(const Rows& rows)
            : _scanner(rows, std::index_sequence_for<Cursors...>{}) {}

        ATOM_ATTRS(ATOM_NODISCARD)
        value_type operator*() const noexcept {
            this->accept_read();
            return this->current_row();
        }

        iterator& operator++() {
            this->advance();
            return *this;
        }

        void operator++(int) { ++*this; }

        ATOM_ATTRS(ATOM_NODISCARD)
        friend constexpr bool operator==(
            const iterator& current, std::default_sentinel_t) noexcept {
            return current.at_end();
        }
    };

    explicit constexpr matching_rows(const Rows& rows) noexcept
        : rows_(&rows) {}

    ATOM_ATTRS(ATOM_NODISCARD)
    iterator begin() const { return iterator{ *rows_ }; }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr std::default_sentinel_t end() const noexcept { return {}; }

private:
    const Rows* rows_;
};

/// @brief Filtered row view binding columns, cursors and writes directly.
template <
    bool WithEntity, typename Rows, typename Cursors, typename DirectWrites,
    bool Fetch, std::size_t Stride, component... Components>
class filtered_row_view;

template <
    bool WithEntity, typename Rows, typename... Cursors, typename DirectWrites,
    bool Fetch, std::size_t Stride, component... Components>
class filtered_row_view<
    WithEntity, Rows, type_list<Cursors...>, DirectWrites, Fetch, Stride,
    Components...> :
    public std::ranges::view_interface<filtered_row_view<
        WithEntity, Rows, type_list<Cursors...>, DirectWrites, Fetch, Stride,
        Components...>> {
    using _scanner =
        cursor_scanner<Rows, type_list<Cursors...>, Fetch, Stride, false>;

    struct _no_entities {};
    using _entities =
        std::conditional_t<WithEntity, const entity_t*, _no_entities>;

public:
    using value_type = std::conditional_t<
        WithEntity, std::tuple<entity_t, Components...>,
        std::tuple<Components...>>;

    class iterator : private _scanner {
    public:
        using value_type       = filtered_row_view::value_type;
        using difference_type  = std::ptrdiff_t;
        using iterator_concept = std::input_iterator_tag;

        explicit iterator(const Rows& rows)
            : _scanner(rows, std::index_sequence_for<Cursors...>{}),
              writes_(rows) {
            if constexpr (WithEntity) {
                entities_ = rows.entities();
            }
            for (std::size_t idx = 0; idx < columns_.size(); ++idx) {
                columns_[idx] = *rows.buffers()[idx];
            }
        }

        ATOM_ATTRS(ATOM_NODISCARD)
        value_type operator*() const noexcept(
            (std::is_nothrow_constructible_v<
                 Components, std::remove_cvref_t<Components>&> &&
             ...)) {
            const auto row = this->current_row();
            this->accept_deref();
            writes_.touch(row);
            return [this, row]<std::size_t... Is>(std::index_sequence<Is...>) {
                if constexpr (WithEntity) {
                    return value_type(
                        entities_[row],
                        *_archetype::_row<std::remove_cvref_t<Components>>(
                            columns_[Is], row)...);
                } else {
                    return value_type(
                        *_archetype::_row<std::remove_cvref_t<Components>>(
                            columns_[Is], row)...);
                }
            }(std::index_sequence_for<Components...>{});
        }

        iterator& operator++() {
            this->advance();
            return *this;
        }

        void operator++(int) { ++*this; }

        ATOM_ATTRS(ATOM_NODISCARD)
        friend constexpr bool operator==(
            const iterator& current, std::default_sentinel_t) noexcept {
            return current.at_end();
        }

    private:
        ATOM_NO_UNIQUE_ADDR DirectWrites writes_;
        ATOM_NO_UNIQUE_ADDR _entities entities_{};
        std::array<void*, sizeof...(Components)> columns_{};
    };

    explicit constexpr filtered_row_view(const Rows& rows) noexcept
        : rows_(&rows) {}

    ATOM_ATTRS(ATOM_NODISCARD)
    iterator begin() const { return iterator{ *rows_ }; }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr std::default_sentinel_t end() const noexcept { return {}; }

private:
    const Rows* rows_;
};

} // namespace neutron::_query

/*! @endcond */
