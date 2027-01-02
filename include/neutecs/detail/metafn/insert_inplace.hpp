// IWYU pragma: private, include <neutecs/metafn.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <type_traits>
#endif
#include "neutecs/detail/metafn/append.hpp"
#include "neutecs/detail/metafn/cat.hpp"
#include "neutecs/detail/metafn/definition.hpp"
#include "neutecs/detail/metafn/empty.hpp"
#include "neutecs/detail/metafn/filter.hpp"
#include "neutecs/detail/metafn/first_last.hpp"
#include "neutecs/detail/metafn/has.hpp"
#include "neutecs/detail/metafn/specific.hpp"
#include "neutecs/detail/metafn/substitute.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

namespace _metafn_insert_inplace {

template <
    template <typename...> typename Template, typename TypeList, typename Ty>
struct _type_list_impl;

template <
    template <typename...> typename Template,
    template <typename...> typename Tmp, typename... Tys, typename Ty>
struct _type_list_impl<Template, Tmp<Tys...>, Ty> {
    using type = Tmp<Tys..., Template<Ty>>;
};

template <
    template <typename...> typename Template,
    template <typename...> typename Tmp, typename... Tys, typename Ty>
requires(false || ... || is_specific_type_list_v<Template, Tys>)
struct _type_list_impl<Template, Tmp<Tys...>, Ty> {
    template <typename T>
    struct convert {
        using type = T;
    };
    template <typename T>
    requires is_specific_type_list_v<Template, T>
    struct convert<T> {
        using type = type_list_cat_t<T, Template<Ty>>;
    };
    using type = Tmp<typename convert<Tys>::type...>;
};

} // namespace _metafn_insert_inplace

ATOM_EXPORT template <
    template <typename...> typename Template, typename TypeList, typename Ty>
struct insert_type_list_inplace {
    using type = typename _metafn_insert_inplace::_type_list_impl<
        Template, Ty, TypeList>::type;
};
ATOM_EXPORT template <
    template <typename...> typename Template, typename Ty, typename Target>
using insert_type_list_inplace_t =
    typename insert_type_list_inplace<Template, Ty, Target>::type;

ATOM_EXPORT template <
    typename Tag, typename TypeList, typename Ty,
    template <typename, typename...> typename TaggedList = tagged_type_list>
struct insert_tagged_type_list_inplace;

namespace _metafn_insert_inplace {

template <
    typename Tag, template <typename...> typename Template, typename Ty,
    template <typename, typename...> typename TaggedList, typename... Tls>
struct _tagged_type_list_impl {
    using type = Template<Tls..., TaggedList<Tag, Ty>>;
};

template <
    typename Tag, template <typename...> typename Template, typename Ty,
    template <typename, typename...> typename TaggedList, typename... Tls>
requires type_list_has_tag_v<Template<Tls...>, Tag>
struct _tagged_type_list_impl<Tag, Template, Ty, TaggedList, Tls...> {
    template <typename T>
    struct convert {
        using type = T;
    };
    template <template <typename, typename...> typename Tmp, typename... Tys>
    struct convert<Tmp<Tag, Tys...>> {
        using type = Tmp<Tag, Tys..., Ty>;
    };
    using type = Template<typename convert<Tls>::type...>;
};

} // namespace _metafn_insert_inplace

template <
    typename Tag, template <typename...> typename Template, typename... Tls,
    typename Ty, template <typename, typename...> typename TaggedList>
struct insert_tagged_type_list_inplace<Tag, Template<Tls...>, Ty, TaggedList> {
    using type = typename _metafn_insert_inplace::_tagged_type_list_impl<
        Tag, Template, Ty, TaggedList, Tls...>::type;
};
ATOM_EXPORT template <
    typename Tag, typename TypeList, typename Ty,
    template <typename, typename...> typename TaggedList = tagged_type_list>
using insert_tagged_type_list_inplace_t =
    typename insert_tagged_type_list_inplace<
        Tag, TypeList, Ty, TaggedList>::type;

ATOM_EXPORT template <
    typename Tag, typename TypeList,
    template <typename, auto...> typename TaggedList, auto... Vals>
struct insert_range_tagged_value_list_inplace;

template <
    typename Tag, typename TypeList,
    template <typename, auto...> typename TaggedList>
struct insert_range_tagged_value_list_inplace<Tag, TypeList, TaggedList> {
    using type = TypeList;
};

template <
    typename Tag, template <typename...> typename Template, typename... Lists,
    template <typename, auto...> typename TaggedList, auto... Vals>
requires(sizeof...(Vals) != 0)
struct insert_range_tagged_value_list_inplace<
    Tag, Template<Lists...>, TaggedList, Vals...> {
    template <typename List>
    struct convert {
        using type = List;
    };
    template <template <typename, auto...> typename Tmp, auto... Existing>
    struct convert<Tmp<Tag, Existing...>> {
        using type = Tmp<Tag, Existing..., Vals...>;
    };

    static auto _insert() {
        if constexpr (type_list_has_tag_v<Template<Lists...>, Tag>) {
            return std::type_identity<
                Template<typename convert<Lists>::type...>>{};
        } else {
            return std::type_identity<
                Template<Lists..., TaggedList<Tag, Vals...>>>{};
        }
    }
    using type = decltype(_insert())::type;
};

ATOM_EXPORT template <
    typename Tag, typename TypeList, auto Val,
    template <typename, auto...> typename TaggedList = tagged_value_list>
struct insert_tagged_value_list_inplace {
    using type = insert_range_tagged_value_list_inplace<
        Tag, TypeList, TaggedList, Val>::type;
};
ATOM_EXPORT template <
    typename Tag, typename TypeList, auto Val,
    template <typename, auto...> typename TaggedList = tagged_value_list>
using insert_tagged_value_list_inplace_t =
    typename insert_tagged_value_list_inplace<
        Tag, TypeList, Val, TaggedList>::type;

ATOM_EXPORT template <
    typename Tag, typename TypeList,
    template <typename, auto...> typename TaggedList, auto... Vals>
using insert_range_tagged_value_list_inplace_t =
    typename insert_range_tagged_value_list_inplace<
        Tag, TypeList, TaggedList, Vals...>::type;

} // namespace neutecs
