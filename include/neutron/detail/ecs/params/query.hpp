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
#include "neutron/detail/ecs/core/querior.hpp"
#include "neutron/detail/metafn/cat.hpp"
#include "neutron/detail/metafn/convert.hpp"
#include "neutron/detail/metafn/element.hpp"
#include "neutron/detail/metafn/export.hpp"
#include "neutron/detail/metafn/expose.hpp"
#include "neutron/detail/metafn/filter.hpp"
#include "neutron/detail/metafn/rebind.hpp"
#include "neutron/detail/metafn/size.hpp"
#include "neutron/detail/tuple/shared_tuple.hpp"
#include "neutron/detail/type_traits/same_cvref.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

namespace _query {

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

template <typename>
struct _storage_filter;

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

    using type = typename _impl<_expanded>::type;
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

    using type = typename _impl<_expanded>::type;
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

    using type = typename _impl<_expanded>::type;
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

    using type = typename _impl<_expanded>::type;
};

// template <std_simple_allocator Alloc, typename... Filters>
// struct to_manual_querior {
//     using type =
//         basic_querior<Alloc, false, typename
//         _storage_filter<Filters>::type...>;
// };

// template <std_simple_allocator Alloc, typename... Filters>
// struct to_cached_querior {
//     using type =
//         basic_querior<Alloc, true, typename
//         _storage_filter<Filters>::type...>;
// };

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

template <bool WithEntity, component... Components>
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

        explicit iterator(const _slice& rows) noexcept {
            if constexpr (WithEntity) {
                entities_ = rows.entities();
            }
            for (std::size_t i = 0; i < columns_.size(); ++i) {
                columns_[i] = *rows.buffers()[i];
            }
        }

    public:
        using value_type       = typename _view_base::value_type;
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
        ATOM_NO_UNIQUE_ADDR _entities entities_{};
        std::array<void*, sizeof...(Components)> columns_{};
        difference_type row_{};
    };

    _view_base(const _slice& rows) noexcept
        : first_(rows), size_(static_cast<std::ptrdiff_t>(rows.size())) {}

    iterator begin() const noexcept { return first_; }
    iterator end() const noexcept { return first_ + size_; }

private:
    iterator first_;
    std::ptrdiff_t size_;
};

ATOM_EXPORT template <component... Components>
class view : public _view_base<false, Components...> {
public:
    using _view_base<false, Components...>::_view_base;
};

ATOM_EXPORT template <component... Components>
class eview : public _view_base<true, Components...> {
public:
    using _view_base<true, Components...>::_view_base;
};

/**
 * @brief Access-controlled component buffers selected by a query.
 */
ATOM_EXPORT template <component... Components>
class query_slice {
    using storage_slice  = slice<std::remove_cvref_t<Components>...>;
    using component_list = type_list<Components...>;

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
        return slice_.template chunk<Index>(row);
    }

    /**
     * @brief Returns equally sized, permission-checked column spans.
     *
     * The spans cover rows starting at `row` up to the next block boundary.
     * They borrow archetype storage and become stale after structural changes.
     */
    ATOM_ATTRS(ATOM_NODISCARD)
    ATOM_CONSTEXPR_SINCE_CXX26 auto buffers(size_type row = 0) const noexcept {
        return [this, row]<std::size_t... Is>(std::index_sequence<Is...>) {
            auto spans = std::tuple{ chunk<Is>(row)... };
            auto count = size();
            ((count = (std::min)(count, std::get<Is>(spans).size())), ...);
            return std::tuple{ std::get<Is>(spans).first(count)... };
        }(std::index_sequence_for<Components...>{});
    }

private:
    explicit query_slice(const storage_slice& slice) noexcept : slice_(slice) {}

    template <typename...>
    friend class query;

    storage_slice slice_;
};

ATOM_EXPORT template <typename... Filters>
class query {
    using _traits = internal::query_traits<Filters...>;
    template <typename Alloc>
    using _manual_querior_t =
        _basic_querior::basic_querior<Alloc, false, Filters...>;

    template <typename Alloc>
    using _cached_querior_t =
        _basic_querior::basic_querior<Alloc, true, Filters...>;

public:
    /// @brief The querior a world caches for this query.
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
    using rnempty_comp_list = _traits::rnempty_comp_list;
    using slice_t           = type_list_rebind_t<query_slice, nempty_comp_list>;
    using view_t            = type_list_rebind_t<view, nempty_comp_list>;
    using eview_t           = type_list_rebind_t<eview, nempty_comp_list>;

    template <typename Alloc, bool Construct, typename... QueriorFilters>
    requires(
        std::same_as<type_list<QueriorFilters...>, filters_type> ||
        std::same_as<type_list<QueriorFilters...>, storage_filters_type>)
    explicit query(
        _basic_querior::basic_querior<Alloc, Construct, QueriorFilters...>&
            querior) noexcept
        : slices_(querior.slices()) {}

    query() noexcept = default;

    ATOM_ATTRS(ATOM_NODISCARD)
    auto get() const noexcept
    requires std::negation_v<is_empty_template<nempty_comp_list>>
    {
        if constexpr (type_list_size_v<fetchable_filters> == 0) {
            return _project([](const auto& rows) noexcept {
                       return view_t{ rows };
                   }) |
                   std::views::join;
        } else {
            // TODO:
            static_assert(false);
        }
    }

    ATOM_ATTRS(ATOM_NODISCARD) auto get_with_entity() const noexcept {
        if constexpr (type_list_size_v<fetchable_filters> == 0) {
            return _project([](const auto& rows) noexcept {
                       return eview_t{ rows };
                   }) |
                   std::views::join;
        } else {
            // TODO:
            static_assert(false);
        }
    }

    ATOM_ATTRS(ATOM_NODISCARD) auto entities() const noexcept {
        if constexpr (type_list_size_v<fetchable_filters> == 0) {
            return _project([](const auto& rows) noexcept {
                       return std::span<const entity_t>{ rows.entities(),
                                                         rows.size() };
                   }) |
                   std::views::join;
        } else {
            // TODO:
            static_assert(false);
        }
    }

    /// @brief Access each matching archetype's buffers with query permissions.
    ATOM_ATTRS(ATOM_NODISCARD)
    auto slices() const noexcept
    requires(type_list_size_v<fetchable_filters> == 0)
    {
        return _project([](const auto& rows) noexcept {
            return slice_t{ rows };
        });
    }

private:
    /// @brief Keep raw column slots inaccessible through range base().
    template <typename Fn>
    auto _project(Fn fn) const noexcept {
        return std::views::iota(std::size_t{}, slices_.size()) |
               std::views::transform(
                   [slices = slices_, fn](std::size_t index) noexcept {
                       return fn(slices[index]);
                   });
    }

    std::span<const typename _traits::slice_t> slices_;

    template <stage Stage, auto Sys, typename Argument>
    friend struct construct_from_world_t;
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
    using accesses =
        type_list_convert_t<internal::component_access, accessibilities>;
    static constexpr bool exclusive    = false;
    static constexpr bool command_list = false;
};

} // namespace neutron
