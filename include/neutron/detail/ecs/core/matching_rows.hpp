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

template <bool ConcurrentSafe>
inline void _store_ticks(
    _archetype::tick* current, std::size_t first, std::size_t last,
    _archetype::tick stamp) noexcept {
    if constexpr (ConcurrentSafe) {
        for (auto unit = first; unit <= last; ++unit) {
            std::atomic_ref<_archetype::tick>{ current[unit] }.store(
                stamp, std::memory_order_relaxed);
        }
    } else {
        std::fill(current + first, current + last + 1, stamp);
    }
}

template <bool WithEntity>
struct entity_slot {};

template <>
struct entity_slot<true> {
    const entity_t* entities{};
};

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
        if (current != nullptr && count != 0) {
            _store_ticks<ConcurrentSafe>(
                current, row >> shift, (row + count - 1) >> shift, stamp);
        }
    }

    static void mark_column(
        _archetype::column_state* col, std::size_t row,
        std::size_t count) noexcept {
        if (count != 0 && col != nullptr && col->current != nullptr) {
            _store_ticks<ConcurrentSafe>(
                col->current, row >> shift, (row + count - 1) >> shift,
                col->template next_tick<ConcurrentSafe>());
        }
    }
};

template <typename... Slots>
struct ATOM_EMPTY_BASES row_writes : Slots... {
    constexpr row_writes() noexcept = default;

    explicit row_writes(const auto& entry) noexcept
        : Slots(entry.writes[Slots::index], entry.size() != 0)... {}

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

template <
    typename Component, std::size_t ObsIndex, std::size_t Stride,
    bool SelfWrite = false>
struct read_cursor {
    using value_type                   = std::remove_cvref_t<Component>;
    static constexpr bool self_write   = SelfWrite;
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
    static constexpr bool self_write = true;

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

template <bool HasTracked>
struct scanner_flags {};

template <>
struct scanner_flags<true> {
    mutable bool accepted{ false };
    bool started_clean{ false };
    bool all_consumed{ true };
};

/// @brief Shared scanning state machine for row and chunk iterators.
template <
    typename Rows, typename Cursors, bool Fetch, std::size_t Stride,
    bool Blocks>
class cursor_scanner;

template <
    typename Rows, bool Fetch, std::size_t Stride, bool Blocks,
    typename... Cursors>
class ATOM_EMPTY_BASES
    cursor_scanner<Rows, type_list<Cursors...>, Fetch, Stride, Blocks> :
    private Cursors...,
    private scanner_flags<sizeof...(Cursors) != 0> {
    static_assert(Stride != 0 && std::has_single_bit(Stride));
    static constexpr bool _has_tracked = sizeof...(Cursors) != 0;
    static constexpr bool _flat_single = Stride == 1 &&
                                         sizeof...(Cursors) == 1 &&
                                         ((Cursors::width == 1) && ...);
    static constexpr bool _tracks_partial =
        sizeof...(Cursors) > 1 || (Fetch && _has_tracked);

protected:
    template <std::size_t... Is>
    cursor_scanner(const Rows& rows, std::index_sequence<Is...>)
        : Cursors(rows.reads[Is])..., rows_(&rows), size_(rows.size()) {
        if constexpr (_has_tracked) {
            if (size_ == 0 ||
                ((Cursors::obs->clock_seen == Cursors::obs->column->clock &&
                  Cursors::obs->resume == 0) ||
                 ...)) {
                row_ = size_;
                return;
            }
            this->started_clean = ((Cursors::obs->resume == 0) && ...);
        }
        _skip();
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr std::size_t current_row() const noexcept { return row_; }

    template <bool Publish>
    void accept() const noexcept {
        if constexpr (_has_tracked) {
            if (!this->accepted) {
                const auto next = _next_resume();
                (_accept_one<Publish, Cursors>(next), ...);
                this->accepted = true;
            }
        }
    }

    void advance() {
        accept<false>();
        if constexpr (_has_tracked) {
            this->accepted = false;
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

    template <bool Publish, typename Cursor>
    void _accept_one(std::size_t next) const noexcept {
        if constexpr (Publish && Cursor::self_write) {
            Cursor::accept_and_publish(row_, next);
        } else {
            Cursor::accept(row_, next);
        }
    }

    void _finish_clean() noexcept {
        if constexpr (_has_tracked) {
            bool complete = this->started_clean;
            if constexpr (_tracks_partial) {
                complete = complete && this->all_consumed;
            }
            if (complete) {
                ((Cursors::obs->clock_seen = Cursors::obs->column->clock), ...);
            }
        }
    }

    static std::size_t _advance_clean_flat(
        const _archetype::tick* ATOM_RESTRICT cur,
        const _archetype::tick* ATOM_RESTRICT expected, std::size_t pos,
        std::size_t limit) noexcept {
        ++pos;
        while (pos + 4 <= limit) {
            const auto d0 = cur[pos] ^ expected[pos];
            const auto d1 = cur[pos + 1] ^ expected[pos + 1];
            const auto d2 = cur[pos + 2] ^ expected[pos + 2];
            const auto d3 = cur[pos + 3] ^ expected[pos + 3];
            if (((d0 | d1) | (d2 | d3)) != 0) {
                break;
            }
            pos += 4;
        }
        while (pos < limit && cur[pos] == expected[pos]) {
            ++pos;
        }
        return pos;
    }

    void _skip_flat_single() {
        const auto* ATOM_RESTRICT cur      = (Cursors::current, ...);
        const auto* ATOM_RESTRICT expected = (Cursors::seen, ...);
        while (row_ < size_) {
            if (cur[row_] == expected[row_]) {
                row_ = _advance_clean_flat(cur, expected, row_, size_);
                if (row_ >= size_) {
                    break;
                }
            }
            if constexpr (Fetch) {
                if (!rows_->fetch(row_)) {
                    this->all_consumed = false;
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
                    this->all_consumed = false;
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
                        this->all_consumed = false;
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
};

template <typename Iter, typename Rows>
class scanner_view :
    public std::ranges::view_interface<scanner_view<Iter, Rows>> {
public:
    using iterator = Iter;

    explicit constexpr scanner_view(const Rows& rows) noexcept : rows_(&rows) {}

    ATOM_ATTRS(ATOM_NODISCARD)
    iterator begin() const { return iterator{ *rows_ }; }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr std::default_sentinel_t end() const noexcept { return {}; }

private:
    const Rows* rows_;
};

template <
    typename Rows, typename Cursors, bool Fetch, std::size_t Stride,
    bool Blocks>
class matching_row_iterator;

template <
    typename Rows, bool Fetch, std::size_t Stride, bool Blocks,
    typename... Cursors>
class matching_row_iterator<
    Rows, type_list<Cursors...>, Fetch, Stride, Blocks> :
    private cursor_scanner<Rows, type_list<Cursors...>, Fetch, Stride, Blocks> {
    using _scanner =
        cursor_scanner<Rows, type_list<Cursors...>, Fetch, Stride, Blocks>;

public:
    using value_type       = std::size_t;
    using difference_type  = std::ptrdiff_t;
    using iterator_concept = std::input_iterator_tag;

    explicit matching_row_iterator(const Rows& rows)
        : _scanner(rows, std::index_sequence_for<Cursors...>{}) {}

    ATOM_ATTRS(ATOM_NODISCARD)
    value_type operator*() const noexcept {
        this->template accept<true>();
        return this->current_row();
    }

    matching_row_iterator& operator++() {
        this->advance();
        return *this;
    }

    void operator++(int) { ++*this; }

    ATOM_ATTRS(ATOM_NODISCARD)
    friend constexpr bool operator==(
        const matching_row_iterator& current,
        std::default_sentinel_t) noexcept {
        return current.at_end();
    }
};

template <
    typename Rows, typename Cursors, bool Fetch, std::size_t Stride,
    bool Blocks>
using matching_rows = scanner_view<
    matching_row_iterator<Rows, Cursors, Fetch, Stride, Blocks>, Rows>;

/// @brief Filtered row iterator binding columns, cursors and writes directly.
template <
    bool WithEntity, typename Rows, typename Cursors, typename DirectWrites,
    bool Fetch, std::size_t Stride, component... Components>
class filtered_row_iterator;

template <
    bool WithEntity, typename Rows, typename... Cursors, typename DirectWrites,
    bool Fetch, std::size_t Stride, component... Components>
class ATOM_EMPTY_BASES filtered_row_iterator<
    WithEntity, Rows, type_list<Cursors...>, DirectWrites, Fetch, Stride,
    Components...> :
    private cursor_scanner<Rows, type_list<Cursors...>, Fetch, Stride, false>,
    private DirectWrites,
    private entity_slot<WithEntity> {
    using _scanner =
        cursor_scanner<Rows, type_list<Cursors...>, Fetch, Stride, false>;

public:
    using value_type = std::conditional_t<
        WithEntity, std::tuple<entity_t, Components...>,
        std::tuple<Components...>>;
    using difference_type  = std::ptrdiff_t;
    using iterator_concept = std::input_iterator_tag;

    explicit filtered_row_iterator(const Rows& rows)
        : _scanner(rows, std::index_sequence_for<Cursors...>{}),
          DirectWrites(rows) {
        if constexpr (WithEntity) {
            this->entities = rows.entities();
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
        this->template accept<true>();
        DirectWrites::touch(row);
        return [this, row]<std::size_t... Is>(std::index_sequence<Is...>) {
            if constexpr (WithEntity) {
                return value_type(
                    this->entities[row],
                    *_archetype::_row<std::remove_cvref_t<Components>>(
                        columns_[Is], row)...);
            } else {
                return value_type(
                    *_archetype::_row<std::remove_cvref_t<Components>>(
                        columns_[Is], row)...);
            }
        }(std::index_sequence_for<Components...>{});
    }

    filtered_row_iterator& operator++() {
        this->advance();
        return *this;
    }

    void operator++(int) { ++*this; }

    ATOM_ATTRS(ATOM_NODISCARD)
    friend constexpr bool operator==(
        const filtered_row_iterator& current,
        std::default_sentinel_t) noexcept {
        return current.at_end();
    }

private:
    std::array<void*, sizeof...(Components)> columns_{};
};

template <
    bool WithEntity, typename Rows, typename Cursors, typename DirectWrites,
    bool Fetch, std::size_t Stride, component... Components>
using filtered_row_view = scanner_view<
    filtered_row_iterator<
        WithEntity, Rows, Cursors, DirectWrites, Fetch, Stride, Components...>,
    Rows>;

} // namespace neutron::_query

/*! @endcond */
