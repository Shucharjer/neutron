// IWYU pragma: private, include <neutecs/ecs.hpp>
#pragma once
#include "neutecs/detail/ecs/fwd.hpp"

#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
    #include <concepts>
    #include <cstddef>
    #include <cstdint>
    #include <limits>
    #include <span>
    #include <type_traits>
    #include <utility>
    #include <vector>
#endif
#include "neutecs/detail/concepts/allocator.hpp"
#include "neutecs/detail/concepts/nonempty.hpp"
#include "neutecs/detail/ecs/concepts/bundle.hpp"
#include "neutecs/detail/ecs/core/archetype.hpp"
#include "neutecs/detail/ecs/core/slice.hpp"
#include "neutecs/detail/ecs/core/world_accessor.hpp"
#include "neutecs/detail/metafn/convert.hpp"
#include "neutecs/detail/metafn/dedup.hpp"
#include "neutecs/detail/metafn/definition.hpp"
#include "neutecs/detail/metafn/expose.hpp"
#include "neutecs/detail/metafn/filter.hpp"
#include "neutecs/detail/metafn/has.hpp"
#include "neutecs/detail/metafn/rebind.hpp"
#include "neutecs/detail/metafn/size.hpp"
#include "neutecs/detail/metafn/specific.hpp"
#include "neutecs/detail/type_traits/same_cvref.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <component_like...>
struct with;
ATOM_EXPORT template <component_like...>
struct without;
ATOM_EXPORT template <component_like...>
struct withany;
ATOM_EXPORT template <component_like...>
struct changed;

ATOM_EXPORT template <component_like... Args>
struct with {
    using _with_t =
        type_list_recurse_expose_t<bundle, with<Args...>, neutecs::same_cvref>;

    template <typename>
    struct _impl;
    template <component... Components>
    struct _impl<with<Components...>> {
        template <typename Archetype>
        static constexpr bool init(const Archetype& archetype) {
            return archetype.template has<std::remove_cvref_t<Components>...>();
        }
    };

    constexpr bool init(const auto& archetype) {
        return _impl<_with_t>::init(archetype);
    }
};

ATOM_EXPORT template <component_like... Args>
struct without {
    using _without_t = type_list_recurse_expose_t<
        bundle, without<Args...>, neutecs::same_cvref>;

    template <typename>
    struct _impl;
    template <component... Components>
    struct _impl<without<Components...>> {
        template <typename Archetype>
        static constexpr bool init(const Archetype& archetype) {
            return (
                !archetype.template has<std::remove_cvref_t<Components>>() &&
                ...);
        }
    };

    constexpr bool init(const auto& archetype) {
        return _impl<_without_t>::init(archetype);
    }
};

ATOM_EXPORT template <component_like... Args>
struct withany {
    using _withany_t = neutecs::type_list_recurse_expose_t<
        bundle, withany<Args...>, neutecs::same_cvref>;

    template <typename>
    struct _impl;
    template <component... Components>
    struct _impl<withany<Components...>> {
        template <typename Archetype>
        static constexpr bool init(const Archetype& archetype) {
            return (
                archetype.template has<std::remove_cvref_t<Components>>() ||
                ...);
        }
    };

    constexpr bool init(const auto& archetype) {
        return _impl<_withany_t>::init(archetype);
    }
};

ATOM_EXPORT template <component_like... Args>
struct changed : with<Args...> {
    using conflict_list = without<Args...>;
};

/*! @cond TURN_OFF_DOXYGEN */

template <typename Ty>
struct _is_with_like {
    constexpr static auto value = is_specific_type_list_v<with, Ty> ||
                                  is_specific_type_list_v<without, Ty> ||
                                  is_specific_type_list_v<withany, Ty> ||
                                  is_specific_type_list_v<changed, Ty>;
};

template <typename Ty>
struct _is_with : is_specific_type_list<with, Ty> {};
template <typename Ty>
constexpr auto _is_with_v = _is_with<Ty>::value;

template <typename Ty>
struct _is_without : is_specific_type_list<without, Ty> {};
template <typename Ty>
constexpr auto _is_without_v = _is_without<Ty>::value;

template <typename Ty>
struct _is_withany : is_specific_type_list<withany, Ty> {};
template <typename Ty>
constexpr auto _is_withany_v = _is_withany<Ty>::value;

template <typename Ty>
struct _is_changed : is_specific_type_list<changed, Ty> {};

namespace _query_filter {

template <
    typename Filter, typename Alloc,
    typename Archetype = archetype<rebind_alloc_t<Alloc, std::byte>>>
concept _has_init = requires(Filter& filter, const Archetype& archetype) {
    { filter.init(archetype) } -> std::same_as<bool>;
};

template <
    typename Filter, typename Alloc,
    typename Archetype = archetype<rebind_alloc_t<Alloc, std::byte>>>
concept _has_fetch =
    requires(Filter& filter, const Archetype& archetype, entity_t entity) {
        { filter.fetch(archetype, entity) } -> std::same_as<bool>;
    };

} // namespace _query_filter

/*! @endcond */

ATOM_EXPORT template <typename Filter, typename Alloc>
concept query_filter = _query_filter::_has_init<Filter, Alloc> ||
                       _query_filter::_has_fetch<Filter, Alloc>;

/*! @cond TURN_OFF_DOXYGEN */

namespace internal {

template <typename... Filters>
struct query_traits {
    using filters_type       = type_list<Filters...>;
    using changed_components = dedup_type_list_t<type_list_convert_t<
        std::remove_cvref,
        type_list_recurse_expose_t<
            bundle,
            type_list_expose_t<
                changed, type_list_filter_t<_is_changed, filters_type>>>>>;
    using component_list     = type_list_recurse_expose_t<
            bundle,
            type_list_expose_t<with, type_list_filter_t<_is_with, filters_type>>,
            same_cvref>;
    using nempty_comp_list =
        type_list_filter_t<_concepts::nonempty, component_list>;
    using rnempty_comp_list =
        type_list_convert_t<std::remove_cvref, nempty_comp_list>;
    using slice_t = type_list_rebind_t<slice, rnempty_comp_list>;
};

} // namespace internal

namespace _basic_querior {

// Non-const so linkers with ICF (e.g. MSVC /OPT:ICF) never fold distinct keys.
template <typename Identity>
inline char
    observer_key = // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
    0;

template <std::size_t Count>
struct write_handles {
    std::array<_archetype::column_state*, Count> writes{};
};

template <>
struct write_handles<0> {};

template <std::size_t Count>
struct read_handles {
    std::array<_archetype::observer_state*, Count> reads{};
};

template <>
struct read_handles<0> {};

template <bool Fetch>
struct filter_slot {};

template <>
struct filter_slot<true> {
    const void* source{};
    bool (*predicate)(const void*, entity_t){};
};

template <
    typename Storage, std::size_t ColumnCount, std::size_t ReadCount,
    bool Fetch>
struct ATOM_EMPTY_BASES entry :
    Storage,
    write_handles<ColumnCount>,
    read_handles<ReadCount>,
    filter_slot<Fetch> {
    using Storage::Storage;

    explicit constexpr entry(const Storage& rows) noexcept : Storage(rows) {}

    ATOM_ATTRS(ATOM_NODISCARD)
    bool fetch(std::size_t row) const
    requires Fetch
    {
        return this->predicate(this->source, this->entities()[row]);
    }
};

/// @brief Minimum block size across tracked and blocked columns, or 0 if flat.
template <typename Changes, typename Columns>
inline constexpr std::size_t block_size =
    []<typename... Tracked, typename... Values>(
        type_list<Tracked...>, type_list<Values...>) {
        constexpr auto flat =
            (std::numeric_limits<std::size_t>::max)(); // NOLINT
        const auto result =
            (std::min)({ flat, _archetype::change_stride<Tracked>...,
                         (contiguous_limit_of<Values>() == 0
                              ? flat
                              : contiguous_limit_of<Values>())... });
        return result == flat ? std::size_t{ 0 } : result;
    }(Changes{}, Columns{});

template <
    std_simple_allocator Alloc, bool Plain, typename ActiveWrites,
    typename... Filters>
struct _basic_querior_base {
    static_assert(
        (query_filter<Filters, Alloc> && ...),
        "basic_querior filters must satisfy query_filter");

    template <typename Ty>
    using _allocator_t = rebind_alloc_t<Alloc, Ty>;

    template <typename Ty>
    using _vector_t = std::vector<Ty, _allocator_t<Ty>>;

    using _archetype_t = archetype<_allocator_t<std::byte>>;

    template <typename Filter>
    struct _has_init :
        std::bool_constant<_query_filter::_has_init<
            Filter, _allocator_t<std::byte>, _archetype_t>> {};

    template <typename Filter>
    struct _has_fetch :
        std::bool_constant<_query_filter::_has_fetch<
            Filter, _allocator_t<std::byte>, _archetype_t>> {};

    using traits             = internal::query_traits<Filters...>;
    using filters_type       = traits::filters_type;
    using component_list     = traits::component_list;
    using changed_components = traits::changed_components;
    using initable_filters   = type_list_filter_t<_has_init, filters_type>;
    using fetchable_filters  = type_list_filter_t<_has_fetch, filters_type>;
    using nempty_comp_list   = traits::nempty_comp_list;
    using rnempty_comp_list  = traits::rnempty_comp_list;
    using active_write_values =
        type_list_convert_t<std::remove_cvref, ActiveWrites>;
    static constexpr auto col_count  = type_list_size_v<rnempty_comp_list>;
    static constexpr auto read_count = type_list_size_v<changed_components>;
    static constexpr bool custom     = type_list_size_v<fetchable_filters> != 0;
    static constexpr bool is_plain   = Plain && !custom && read_count == 0;
    using entry_t =
        entry<typename traits::slice_t, col_count, read_count, custom>;
    using slice_t =
        std::conditional_t<is_plain, typename traits::slice_t, entry_t>;
    using allocator_type = _allocator_t<slice_t>;
    using value_type     = slice_t;

    _basic_querior_base() = default;

    template <typename Al = Alloc>
    explicit _basic_querior_base(const Al& alloc) : slices(alloc) {}

    template <typename... Flt>
    ATOM_ATTRS(ATOM_NODISCARD)
    static bool init(
        type_list<Flt...>, const _archetype_t& archetype) noexcept {
        return (Flt{}.init(archetype) && ...);
    }

    template <typename... Flt>
    ATOM_ATTRS(ATOM_NODISCARD)
    static bool fetch(
        type_list<Flt...>, const _archetype_t& archetype, entity_t entity) {
        return (Flt{}.fetch(archetype, entity) && ...);
    }

    static bool fetch_slice(const void* source, entity_t entity) {
        return fetch(
            fetchable_filters{}, *static_cast<const _archetype_t*>(source),
            entity);
    }

    void make(auto& archetypes, const void* key = &observer_key<filters_type>) {
        slices.clear();
        for (auto& [_, archetype] : archetypes) {
            if (!init(initable_filters{}, archetype)) {
                continue;
            }
            if constexpr (is_plain) {
                slices.emplace_back(archetype);
            } else {
                auto& item  = slices.emplace_back(archetype);
                auto& table = _archetype::change_access::table(archetype);
                if constexpr (read_count != 0) {
                    constexpr auto stride =
                        custom
                            ? std::size_t{ 1 }
                            : block_size<changed_components, rnempty_comp_list>;
                    [&]<typename... Tracked, std::size_t... Is>(
                        type_list<Tracked...>, std::index_sequence<Is...>) {
                        ((item.reads[Is] = table.template track<Tracked>(
                              key, stride, archetype.capacity())),
                         ...);
                    }(changed_components{},
                      std::make_index_sequence<read_count>{});
                }
                if constexpr (type_list_size_v<active_write_values> != 0) {
                    [&]<typename... Columns, std::size_t... Is>(
                        type_list<Columns...>, std::index_sequence<Is...>) {
                        ((item.writes[Is] =
                              type_list_has_v<active_write_values, Columns>
                                  ? table.template ensure_column<Columns>()
                                  : nullptr),
                         ...);
                    }(rnempty_comp_list{},
                      std::make_index_sequence<col_count>{});
                }
                if constexpr (custom) {
                    item.source    = &archetype;
                    item.predicate = &fetch_slice;
                }
            }
        }
    }

    _vector_t<slice_t> slices;
};

template <
    std_simple_allocator Alloc, bool AutoConstruct, bool Plain,
    typename ActiveWrites, typename... Filters>
class basic_querior :
    private _basic_querior_base<Alloc, Plain, ActiveWrites, Filters...> {
    using _base = _basic_querior_base<Alloc, Plain, ActiveWrites, Filters...>;

public:
    using typename _base::component_list;
    using typename _base::fetchable_filters;
    using typename _base::initable_filters;
    static constexpr bool is_plain = _base::is_plain;

    static_assert(
        (query_filter<Filters, Alloc> && ...),
        "basic_querior filters must satisfy query_filter");

    basic_querior() = default;

    template <typename Al = Alloc>
    requires(!internal::world<Al>)
    explicit basic_querior(const Al& alloc) : _base(alloc) {}

    template <internal::world World>
    explicit basic_querior(World& world) : _base(world.get_allocator()) {
        sync(world);
    }

    basic_querior(const basic_querior&)            = delete;
    basic_querior& operator=(const basic_querior&) = delete;

    basic_querior(basic_querior&&) noexcept = default;

    basic_querior& operator=(basic_querior&&) = delete;

    ~basic_querior() = default;

    /**
     * @brief Rebuilds the cached slices if the world's archetype set changed.
     *
     * Not thread-safe. The runtime calls it only where nothing else uses the
     * world: before a stage starts, and after a system taking `commands`
     * (which is ordered with every other system of its stage). Systems that
     * may run at the same time and share a querior therefore only read it.
     */
    template <internal::world World>
    void sync(
        World& world,
        const void* key = &observer_key<typename _base::filters_type>) {
        const auto ver = world_accessor::version(world);
        if (ver == version_) [[likely]] {
            return;
        }
        auto& archetypes = world_accessor::archetypes(world);
        this->make(archetypes, key);
        version_ = ver;
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    auto slices() const noexcept -> std::span<const typename _base::slice_t> {
        return _base::slices;
    }

    ATOM_ATTRS(ATOM_NODISCARD) std::size_t size() const noexcept {
        return _base::slices.size();
    }

    ATOM_ATTRS(ATOM_NODISCARD) std::uint64_t version() const noexcept {
        return version_;
    }

private:
    std::uint64_t version_{ 0 };
};

template <typename Alloc, typename ActiveWrites, query_filter<Alloc>... Filters>
class basic_querior<Alloc, false, false, ActiveWrites, Filters...> :
    private _basic_querior_base<Alloc, false, ActiveWrites, Filters...> {
    using _base = _basic_querior_base<Alloc, false, ActiveWrites, Filters...>;

public:
    using typename _base::component_list;
    using typename _base::fetchable_filters;
    using typename _base::initable_filters;
    static constexpr bool is_plain = _base::is_plain;

    template <internal::world World>
    explicit basic_querior(World& world) : _base(world.get_allocator()) {
        auto& archetypes = world_accessor::archetypes(world);
        this->make(archetypes);
    }

    ATOM_ATTRS(ATOM_NODISCARD)
    auto slices() const noexcept -> std::span<const typename _base::slice_t> {
        return _base::slices;
    }

    ATOM_ATTRS(ATOM_NODISCARD) std::size_t size() const noexcept {
        return _base::slices.size();
    }
};

} // namespace _basic_querior

/*! @endcond */

ATOM_EXPORT template <std_simple_allocator Alloc, typename... Filters>
using basic_querior = _basic_querior::basic_querior<
    Alloc, false, false,
    typename internal::query_traits<Filters...>::rnempty_comp_list, Filters...>;

/*! @cond TURN_OFF_DOXYGEN */

namespace internal {

template <typename Query>
struct is_querior : std::false_type {};

template <
    typename Alloc, bool AutoConstruct, bool Plain, typename ActiveWrites,
    typename... Filters>
struct is_querior<_basic_querior::basic_querior<
    Alloc, AutoConstruct, Plain, ActiveWrites, Filters...>> : std::true_type {};

} // namespace internal

/*! @endcond */

} // namespace neutecs
