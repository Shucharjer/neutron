// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#include "neutron/detail/ecs/fwd.hpp"

#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
    #include <compare>
    #include <cstddef>
    #include <iterator>
    #include <memory>
    #include <ranges>
    #include <span>
    #include <tuple>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/concepts/nonempty.hpp"
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/ecs/core/matching_rows.hpp"
#include "neutron/detail/ecs/core/querior.hpp"
#include "neutron/detail/metafn/cat.hpp"
#include "neutron/detail/metafn/convert.hpp"
#include "neutron/detail/metafn/element.hpp"
#include "neutron/detail/metafn/export.hpp"
#include "neutron/detail/metafn/expose.hpp"
#include "neutron/detail/metafn/filter.hpp"
#include "neutron/detail/metafn/has.hpp"
#include "neutron/detail/metafn/rebind.hpp"
#include "neutron/detail/metafn/size.hpp"
#include "neutron/detail/tuple/shared_tuple.hpp"
#include "neutron/detail/type_traits/same_cvref.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

/*! @cond TURN_OFF_DOXYGEN */

namespace _query {

template <typename Component>
struct writable :
    std::bool_constant<
        request_accessibility<Component>::ability == accessibility::write> {};

template <
    typename Components, typename Excluded = type_list<>,
    typename Indices = std::make_index_sequence<type_list_size_v<Components>>>
struct make_row_writes;

template <typename... Components, typename Excluded, std::size_t... Is>
struct make_row_writes<
    type_list<Components...>, Excluded, std::index_sequence<Is...>> {
    template <typename Comp, std::size_t Index>
    using _slot_list = std::conditional_t<
        writable<Comp>::value &&
            !type_list_has_v<Excluded, std::remove_cvref_t<Comp>>,
        type_list<write_slot<Comp, Index, concurrent_safe<Comp>>>, type_list<>>;

    using type = type_list_rebind_t<
        row_writes,
        type_list_cat_t<type_list<>, _slot_list<Components, Is>...>>;
};

template <typename Components, typename Excluded = type_list<>>
using make_row_writes_t = make_row_writes<Components, Excluded>::type;

template <
    typename Changed, typename WritableValues, std::size_t Stride,
    bool AllowSelfWrite,
    typename Indices = std::make_index_sequence<type_list_size_v<Changed>>>
struct make_read_cursors;

template <
    typename... Tracked, typename WritableValues, std::size_t Stride,
    bool AllowSelfWrite, std::size_t... Is>
struct make_read_cursors<
    type_list<Tracked...>, WritableValues, Stride, AllowSelfWrite,
    std::index_sequence<Is...>> {
    using type = type_list<read_cursor<
        Tracked, Is, Stride,
        AllowSelfWrite && type_list_has_v<WritableValues, Tracked>>...>;
};

template <
    typename Changed, typename WritableValues, std::size_t Stride,
    typename DirectWrites,
    typename Indices = std::make_index_sequence<type_list_size_v<Changed>>>
struct make_combined_writes;

template <
    typename... Tracked, typename WritableValues, std::size_t Stride,
    typename DirectWrites, std::size_t... Is>
struct make_combined_writes<
    type_list<Tracked...>, WritableValues, Stride, DirectWrites,
    std::index_sequence<Is...>> {
    template <typename Comp, std::size_t Index>
    using _self_list = std::conditional_t<
        type_list_has_v<WritableValues, Comp>,
        type_list<self_write_slot<Comp, Index, Stride>>, type_list<>>;

    template <typename List>
    struct _bind;

    template <typename... Slots>
    struct _bind<type_list<Slots...>> {
        using type = combined_writes<DirectWrites, Slots...>;
    };

    using type =
        _bind<type_list_cat_t<type_list<>, _self_list<Tracked, Is>...>>::type;
};

template <auto Sys, typename... Caches>
class query_tuple : public neutron::shared_tuple<Caches...> {
public:
    using _base_type = neutron::shared_tuple<Caches...>;

    using _base_type::_base_type;

    template <typename Cache>
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto get_first() & noexcept -> Cache& {
        return neutron::get_first<Cache>(static_cast<_base_type&>(*this));
    }

    template <typename Cache>
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto get_first() const& noexcept -> const Cache& {
        return neutron::get_first<Cache>(static_cast<const _base_type&>(*this));
    }
};

template <typename Filter>
struct _storage_filter {
    using type = Filter;
};

template <component_like... Args>
struct _storage_filter<with<Args...>> {
    using _expanded =
        type_list_recurse_expose_t<bundle, with<Args...>, neutron::same_cvref>;

    template <typename>
    struct _impl;
    template <component... Components>
    struct _impl<with<Components...>> {
        using type = with<std::remove_cvref_t<Components>...>;
    };

    using type = _impl<_expanded>::type;
};

template <component_like... Args>
struct _storage_filter<without<Args...>> {
    using _expanded = type_list_recurse_expose_t<
        bundle, without<Args...>, neutron::same_cvref>;

    template <typename>
    struct _impl;
    template <component... Components>
    struct _impl<without<Components...>> {
        using type = without<std::remove_cvref_t<Components>...>;
    };

    using type = _impl<_expanded>::type;
};

template <component_like... Args>
struct _storage_filter<withany<Args...>> {
    using _expanded = type_list_recurse_expose_t<
        bundle, withany<Args...>, neutron::same_cvref>;

    template <typename>
    struct _impl;
    template <component... Components>
    struct _impl<withany<Components...>> {
        using type = withany<std::remove_cvref_t<Components>...>;
    };

    using type = _impl<_expanded>::type;
};

template <component_like... Args>
struct _storage_filter<changed<Args...>> {
    using _expanded = type_list_recurse_expose_t<
        bundle, changed<Args...>, neutron::same_cvref>;

    template <typename>
    struct _impl;
    template <component... Components>
    struct _impl<changed<Components...>> {
        using type = changed<std::remove_cvref_t<Components>...>;
    };

    using type = _impl<_expanded>::type;
};

} // namespace _query

namespace internal {

template <typename>
struct is_query : std::false_type {};

template <typename... Filters>
struct is_query<query<Filters...>> : std::true_type {};

template <auto Sys, typename>
struct _is_relevant_query_tuple : std::false_type {};

template <auto Sys, typename... Caches>
struct _is_relevant_query_tuple<Sys, _query::query_tuple<Sys, Caches...>> :
    std::true_type {};

template <typename>
struct _is_empty_query_tuple : std::false_type {};

template <auto Sys>
struct _is_empty_query_tuple<_query::query_tuple<Sys>> : std::true_type {};

} // namespace internal

struct _untracked {};

template <bool WithEntity, typename Writes, component... Components>
class _view_base {
    struct _no_entities {};
    using _entities =
        std::conditional_t<WithEntity, const entity_t*, _no_entities>;
    using _slice = slice<std::remove_cvref_t<Components>...>;

public:
    using value_type = std::conditional_t<
        WithEntity, std::tuple<entity_t, Components...>,
        std::tuple<Components...>>;

    class iterator {
        friend class _view_base;

        constexpr iterator(
            Writes writes, _entities entities,
            std::array<void*, sizeof...(Components)> columns,
            std::ptrdiff_t row) noexcept
            : writes_(writes), entities_(entities), columns_(columns),
              row_(row) {}

    public:
        using value_type       = _view_base::value_type;
        using reference_type   = value_type;
        using size_type        = std::size_t;
        using difference_type  = std::ptrdiff_t;
        using iterator_concept = std::random_access_iterator_tag;

        constexpr iterator() noexcept = default;

        ATOM_CONSTEXPR_SINCE_CXX26 auto operator*() const noexcept(
            (std::is_nothrow_constructible_v<
                 Components, std::remove_cvref_t<Components>&> &&
             ...)) -> value_type {
            return [this]<std::size_t... Is>(std::index_sequence<Is...>) {
                const auto row = static_cast<size_type>(row_);
                if constexpr (!std::same_as<Writes, _untracked>) {
                    writes_.touch(row);
                }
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
            }(std::index_sequence_for<Components...>());
        }

        ATOM_CONSTEXPR_SINCE_CXX26 value_type
            operator[](difference_type n) const noexcept(noexcept(**this)) {
            return *(*this + n);
        }

        constexpr auto operator++() noexcept -> iterator& { return *this += 1; }
        constexpr auto operator--() noexcept -> iterator& { return *this -= 1; }

        constexpr auto operator++(int) noexcept -> iterator {
            auto old = *this;
            ++*this;
            return old;
        }

        constexpr auto operator--(int) noexcept -> iterator {
            auto old = *this;
            --*this;
            return old;
        }

        constexpr auto operator+=(difference_type n) noexcept -> iterator& {
            row_ += n;
            return *this;
        }

        constexpr auto operator-=(difference_type n) noexcept -> iterator& {
            row_ -= n;
            return *this;
        }

        friend constexpr iterator
            operator+(iterator it, difference_type n) noexcept {
            return it += n;
        }

        friend constexpr iterator
            operator+(difference_type n, iterator it) noexcept {
            return it += n;
        }

        friend constexpr iterator
            operator-(iterator it, difference_type n) noexcept {
            return it -= n;
        }

        constexpr difference_type
            operator-(const iterator& that) const noexcept {
            return row_ - that.row_;
        }

        constexpr auto operator<=>(const iterator& that) const noexcept {
            return row_ <=> that.row_;
        }

        constexpr bool operator==(const iterator& that) const noexcept {
            return row_ == that.row_;
        }

    private:
        ATOM_NO_UNIQUE_ADDR Writes writes_{};
        ATOM_NO_UNIQUE_ADDR _entities entities_{};
        std::array<void*, sizeof...(Components)> columns_{};
        difference_type row_{};
    };

    explicit _view_base(const _slice& rows, Writes writes = {}) noexcept
        : writes_(writes), size_(static_cast<std::ptrdiff_t>(rows.size())) {
        if constexpr (WithEntity) {
            entities_ = rows.entities();
        }
        for (std::size_t i = 0; i < columns_.size(); ++i) {
            columns_[i] = *rows.buffers()[i];
        }
    }

    constexpr iterator begin() const noexcept {
        return { writes_, entities_, columns_, 0 };
    }

    constexpr iterator end() const noexcept {
        return { writes_, entities_, columns_, size_ };
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr std::size_t size() const noexcept {
        return static_cast<std::size_t>(size_);
    }

private:
    ATOM_NO_UNIQUE_ADDR Writes writes_{};
    ATOM_NO_UNIQUE_ADDR _entities entities_{};
    std::array<void*, sizeof...(Components)> columns_{};
    std::ptrdiff_t size_{};
};

/*! @endcond */

ATOM_EXPORT template <component... Components>
class view : public _view_base<false, _untracked, Components...> {
public:
    using _view_base<false, _untracked, Components...>::_view_base;
};

ATOM_EXPORT template <component... Components>
class eview : public _view_base<true, _untracked, Components...> {
public:
    using _view_base<true, _untracked, Components...>::_view_base;
};

/**
 * @brief Access-controlled component buffers selected by a query.
 */
ATOM_EXPORT template <component... Components>
class query_slice {
    using _raw_slice     = slice<std::remove_cvref_t<Components>...>;
    using component_list = type_list<Components...>;
    using _writes        = _query::make_row_writes_t<component_list>;
    static constexpr std::size_t _col_count = sizeof...(Components);
    static constexpr bool _has_writes =
        !std::same_as<_writes, _query::row_writes<>>;

    struct _no_writes {};
    using _write_handles = std::conditional_t<
        _has_writes,
        _basic_querior::handle_table<_col_count, _archetype::column_state*>,
        _no_writes>;

    template <typename T>
    using element_type = std::conditional_t<
        request_accessibility<T>::ability == accessibility::write,
        std::remove_cvref_t<T>, const std::remove_cvref_t<T>>;

public:
    using size_type = std::size_t;

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr size_type size() const noexcept { return slice_.size(); }

    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr auto entities() const noexcept -> std::span<const entity_t> {
        return { slice_.entities(), size() };
    }

    /// @brief The longest contiguous part of one column starting at row.
    template <std::size_t Index>
    requires(Index < sizeof...(Components))
    ATOM_ATTRS(ATOM_NODISCARD)
    ATOM_CONSTEXPR_SINCE_CXX26 auto chunk(size_type row = 0) const noexcept
        -> std::span<element_type<type_list_element_t<Index, component_list>>> {
        auto span = slice_.template chunk<Index>(row);
        _mark<Index>(row, span.size());
        return span;
    }

    /**
     * @brief Returns equally sized, permission-checked column spans.
     *
     * The spans cover rows starting at `row` up to the next block boundary.
     * They borrow archetype storage and become stale after structural changes.
     */
    ATOM_ATTRS(ATOM_NODISCARD)
    ATOM_CONSTEXPR_SINCE_CXX26 auto buffers(size_type row = 0) const noexcept {
        return [this,
                row]<std::size_t... Indices>(std::index_sequence<Indices...>) {
            auto spans = std::tuple{ slice_.template chunk<Indices>(row)... };
            auto count = size();
            ((count = (std::min)(count, std::get<Indices>(spans).size())), ...);
            if constexpr (_has_writes) {
                (_mark<Indices>(row, count), ...);
            }
            return std::tuple<std::span<element_type<Components>>...>{
                std::get<Indices>(spans).first(count)...
            };
        }(std::index_sequence_for<Components...>{});
    }

private:
    template <std::size_t Index>
    void _mark(size_type row, size_type count) const noexcept {
        using comp    = type_list_element_t<Index, component_list>;
        using element = element_type<comp>;
        if constexpr (!std::is_const_v<element>) {
            _query::write_slot<comp, Index, concurrent_safe<comp>>::mark_column(
                writes_.items[Index], row, count);
        }
    }

    static auto _buffers(
        const _raw_slice& storage, size_type row, size_type count) noexcept {
        return [&storage, row, count]<std::size_t... Indices>(
                   std::index_sequence<Indices...>) {
            return std::tuple<std::span<element_type<Components>>...>{
                storage.template chunk<Indices>(row).first(count)...
            };
        }(std::index_sequence_for<Components...>{});
    }

    explicit constexpr query_slice(const _raw_slice& rows) noexcept
        : slice_(rows) {}

    template <std::size_t ReadCount, bool Fetch>
    explicit constexpr query_slice(
        const _basic_querior::entry<_raw_slice, _col_count, ReadCount, Fetch>&
            rows) noexcept
        : slice_(rows) {
        if constexpr (_has_writes) {
            writes_ = rows.writes;
        }
    }

    template <typename...>
    friend class query;

    _raw_slice slice_;
    ATOM_NO_UNIQUE_ADDR _write_handles writes_{};
};

ATOM_EXPORT template <typename... Filters>
class query {
    using _traits         = internal::query_traits<Filters...>;
    using _default_writes = _traits::rnempty_comp_list;

    template <typename Alloc>
    using _manual_querior_t = _basic_querior::basic_querior<
        Alloc, false, false, _default_writes, Filters...>;

    template <typename Alloc>
    using _cached_querior_t = _basic_querior::basic_querior<
        Alloc, true, false, _default_writes, Filters...>;

public:
    /// @brief Default cached querior type for standalone query construction.
    template <typename Alloc>
    using querior_type = _cached_querior_t<rebind_alloc_t<Alloc, std::byte>>;

    using filters_type = type_list<Filters...>;
    using storage_filters_type =
        type_list<typename _query::_storage_filter<Filters>::type...>;
    using component_list      = _traits::component_list;
    using nempty_comp_list    = _traits::nempty_comp_list;
    using manual_querior_type = _manual_querior_t<std::allocator<std::byte>>;
    using cached_querior_type = _cached_querior_t<std::allocator<std::byte>>;
    using fetchable_filters =
        _cached_querior_t<std::allocator<std::byte>>::fetchable_filters;
    using changed_components = _traits::changed_components;
    using rnempty_comp_list  = _traits::rnempty_comp_list;
    using slice_t = type_list_rebind_t<query_slice, nempty_comp_list>;
    using view_t  = type_list_rebind_t<view, nempty_comp_list>;
    using eview_t = type_list_rebind_t<eview, nempty_comp_list>;

    template <
        typename Alloc, bool Construct, bool Plain, typename ActiveWrites,
        typename... QueriorFilters>
    requires(std::same_as<type_list<QueriorFilters...>, filters_type> ||
             std::same_as<type_list<QueriorFilters...>, storage_filters_type>)
    explicit query(
        _basic_querior::basic_querior<
            Alloc, Construct, Plain, ActiveWrites, QueriorFilters...>&
            querior) noexcept
        : data_(querior.slices().data()), size_(querior.size()) {
        if constexpr (!_filtered) {
            plain_ = _basic_querior::basic_querior<
                Alloc, Construct, Plain, ActiveWrites,
                QueriorFilters...>::is_plain;
        }
    }

    constexpr query() noexcept = default;

private:
    static constexpr auto _col_count  = type_list_size_v<rnempty_comp_list>;
    static constexpr auto _read_count = type_list_size_v<changed_components>;
    static constexpr bool _fetch    = type_list_size_v<fetchable_filters> != 0;
    static constexpr bool _filtered = _fetch || _read_count != 0;
    using _storage                  = _traits::slice_t;
    using _rows =
        _basic_querior::entry<_storage, _col_count, _read_count, _fetch>;
    using _writable = type_list_filter_t<_query::writable, nempty_comp_list>;
    using _writable_values = type_list_convert_t<std::remove_cvref, _writable>;
    using _all_writes      = _query::make_row_writes_t<nempty_comp_list>;
    using _direct_writes =
        _query::make_row_writes_t<nempty_comp_list, changed_components>;

    static constexpr std::size_t _raw_stride =
        _fetch
            ? std::size_t{ 1 }
            : _basic_querior::block_size<changed_components, rnempty_comp_list>;
    static constexpr std::size_t _scan_stride =
        _raw_stride == 0 ? std::size_t{ 1 } : _raw_stride;

    using _read_only_cursors = _query::make_read_cursors<
        changed_components, _writable_values, _scan_stride, false>::type;
    using _row_cursors = _query::make_read_cursors<
        changed_components, _writable_values, _scan_stride, true>::type;
    using _chunk_writes = std::conditional_t<
        _filtered,
        typename _query::make_combined_writes<
            changed_components, _writable_values, _scan_stride,
            _direct_writes>::type,
        _all_writes>;

    struct _always_entries {};

public:
    ATOM_ATTRS(ATOM_NODISCARD)
    auto get() const noexcept
    requires std::negation_v<is_empty_template<nempty_comp_list>>
    {
        return _project_rows<view_t>();
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    auto get_with_entity() const noexcept { return _project_rows<eview_t>(); }

    ATOM_ATTRS(ATOM_NODISCARD)
    auto entities() const noexcept {
        if constexpr (!_filtered) {
            return _project_slices([](const _storage& rows) noexcept {
                       return std::span<const entity_t>{ rows.entities(),
                                                         rows.size() };
                   }) |
                   std::views::join;
        } else {
            return _project_entries([](const _rows& rows) noexcept {
                       return _query::matching_rows<
                                  _rows, _read_only_cursors, _fetch,
                                  _scan_stride, false>{ rows } |
                              std::views::transform(
                                  [entities =
                                       rows.entities()](std::size_t row) {
                                      return entities[row];
                                  });
                   }) |
                   std::views::join;
        }
    }

    template <bool WithArchetype = false>
    ATOM_ATTRS(ATOM_NODISCARD)
    auto chunks() const noexcept
    requires(type_list_size_v<nempty_comp_list> != 0)
    {
        if constexpr (!_filtered) {
            return _project_with_writes([](const _storage& rows,
                                           _all_writes writes) noexcept {
                       return _unfiltered_chunks<WithArchetype>(rows, writes);
                   }) |
                   std::views::join;
        } else {
            return _project_entries([](const _rows& rows) noexcept {
                       return _filtered_chunks<WithArchetype>(
                           rows, _chunk_writes{ rows });
                   }) |
                   std::views::join;
        }
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    auto slices() const noexcept
    requires(!_filtered)
    {
        return std::views::iota(std::size_t{}, size_) |
               std::views::transform(
                   [data = data_, plain = plain_](std::size_t index) noexcept {
                       if (plain) {
                           return slice_t{ static_cast<const _storage*>(
                               data)[index] };
                       }
                       return slice_t{ static_cast<const _rows*>(data)[index] };
                   });
    }

private:
    template <bool WithArchetype>
    static auto _make_chunk_item(
        const _storage& rows, std::size_t row, std::size_t count) noexcept {
        auto buffers = slice_t::_buffers(rows, row, count);
        if constexpr (WithArchetype) {
            return std::tuple{ rows.identity(), row, buffers };
        } else {
            return std::pair{ row, buffers };
        }
    }

    template <bool WithArchetype>
    static auto
        _unfiltered_chunks(const _storage& rows, _all_writes writes) noexcept {
        if constexpr (_raw_stride == 0) {
            const std::size_t blocks = rows.size() == 0 ? 0 : 1;
            return std::views::iota(std::size_t{}, blocks) |
                   std::views::transform([&rows, writes](std::size_t) noexcept {
                       const auto count = rows.size();
                       writes.mark(0, count);
                       return _make_chunk_item<WithArchetype>(rows, 0, count);
                   });
        } else {
            constexpr auto shift =
                static_cast<unsigned int>(std::countr_zero(_raw_stride));
            const std::size_t blocks =
                rows.size() == 0 ? 0 : 1 + ((rows.size() - 1) >> shift);
            return std::views::iota(std::size_t{}, blocks) |
                   std::views::transform([&rows,
                                          writes](std::size_t block) noexcept {
                       const auto row = block << static_cast<unsigned int>(
                                            std::countr_zero(_raw_stride));
                       const auto count =
                           (std::min)(_raw_stride, rows.size() - row);
                       writes.mark(row, count);
                       return _make_chunk_item<WithArchetype>(rows, row, count);
                   });
        }
    }

    template <bool WithArchetype>
    static auto
        _filtered_chunks(const _rows& rows, _chunk_writes writes) noexcept {
        return _query::matching_rows<
                   _rows, _read_only_cursors, _fetch, _scan_stride, true>{
            rows
        } | std::views::transform([&rows, writes](std::size_t row) noexcept {
                   const auto count =
                       (std::min)(_scan_stride - (row & (_scan_stride - 1)),
                                  rows.size() - row);
                   writes.mark(row, count);
                   return _make_chunk_item<WithArchetype>(rows, row, count);
               });
    }

    template <typename View>
    auto _project_rows() const noexcept {
        constexpr bool with_entity = std::same_as<View, eview_t>;
        if constexpr (!_filtered) {
            if constexpr (type_list_size_v<_writable> == 0) {
                return _project_slices([](const _storage& rows) noexcept {
                           return View{ rows };
                       }) |
                       std::views::join;
            } else {
                return _project_with_writes([](const _storage& rows,
                                               _all_writes writes) noexcept {
                           return
                               [&]<typename... Columns>(type_list<Columns...>) {
                                   return _view_base<
                                       with_entity, _all_writes, Columns...>{
                                       rows, writes
                                   };
                               }(nempty_comp_list{});
                       }) |
                       std::views::join;
            }
        } else {
            return _project_entries([](const _rows& rows) noexcept {
                       return [&]<typename... Columns>(type_list<Columns...>) {
                           return _query::filtered_row_view<
                               with_entity, _rows, _row_cursors, _direct_writes,
                               _fetch, _scan_stride, Columns...>{ rows };
                       }(nempty_comp_list{});
                   }) |
                   std::views::join;
        }
    }

    /// @brief Keep raw column slots inaccessible through range base().
    template <typename Fn>
    auto _project_slices(Fn fn) const noexcept {
        return std::views::iota(std::size_t{}, size_) |
               std::views::transform([data = data_, plain = plain_,
                                      fn](std::size_t index) noexcept {
                   const auto& rows =
                       plain ? static_cast<const _storage*>(data)[index]
                             : static_cast<const _storage&>(
                                   static_cast<const _rows*>(data)[index]);
                   return fn(rows);
               });
    }

    template <typename Fn>
    auto _project_with_writes(Fn fn) const noexcept {
        return std::views::iota(std::size_t{}, size_) |
               std::views::transform([data = data_, plain = plain_,
                                      fn](std::size_t index) noexcept {
                   const auto& rows =
                       plain ? static_cast<const _storage*>(data)[index]
                             : static_cast<const _storage&>(
                                   static_cast<const _rows*>(data)[index]);
                   const auto writes =
                       plain ? _all_writes{}
                             : _all_writes{ static_cast<const _rows*>(
                                   data)[index] };
                   return fn(rows, writes);
               });
    }

    template <typename Fn>
    auto _project_entries(Fn fn) const noexcept {
        return std::views::iota(std::size_t{}, size_) |
               std::views::transform(
                   [data = data_, fn](std::size_t index) noexcept {
                       return fn(static_cast<const _rows*>(data)[index]);
                   });
    }

    const void* data_{};
    std::size_t size_{};
    ATOM_NO_UNIQUE_ADDR
    std::conditional_t<_filtered, _always_entries, bool> plain_{ [] {
        if constexpr (_filtered) {
            return _always_entries{};
        } else {
            return true;
        }
    }() };
};

template <typename... Filters>
struct param_spec<query<Filters...>> {
    using with_comps    = internal::query_traits<Filters...>::component_list;
    using withany_comps = type_list_recurse_expose_t<
        bundle, type_list_export_as_t<withany, type_list<Filters...>>,
        neutron::same_cvref>;

    using may_with_comps = type_list_cat_t<with_comps, withany_comps>;

    using accessibilities =
        type_list_convert_t<requested_accessibility, may_with_comps>;
    template <typename Component>
    struct _tick_access {
        using type = data_access<
            access_domain::change_tick, request_accessibility<Component>>;
    };
    using accesses = type_list_cat_t<
        type_list_convert_t<internal::component_access, accessibilities>,
        type_list_convert_t<
            _tick_access, type_list_filter_t<_query::writable, with_comps>>,
        type_list_convert_t<
            _tick_access,
            typename internal::query_traits<Filters...>::changed_components>>;
    static constexpr bool exclusive    = false;
    static constexpr bool command_list = false;
};

} // namespace neutron
