#pragma once
#include "neutecs/detail/concepts/list_like.hpp"
#include "neutecs/detail/metafn/dedup.hpp"
#include "neutecs/detail/metafn/size.hpp"

namespace neutecs {

ATOM_EXPORT template <typename T>
concept deduped_type_list =
    type_list_like<T> &&
    (type_list_size_v<dedup_type_list_t<T>> == type_list_size_v<T>);

ATOM_EXPORT template <typename T>
concept deduped_value_list =
    value_list_like<T> &&
    (value_list_size_v<dedup_value_list_t<T>> == value_list_size_v<T>);

ATOM_EXPORT template <typename T>
concept deduped_list = deduped_type_list<T> || deduped_value_list<T>;

} // namespace neutecs
