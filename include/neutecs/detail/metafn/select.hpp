#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <cstddef>
#endif
#include "neutecs/detail/metafn/at.hpp"
#include "neutecs/detail/metafn/element.hpp"

namespace neutecs {

template <std::size_t Size>
struct selected_indices {
    std::array<std::size_t, Size> positions{};
    std::size_t count = 0;
};

template <std::size_t Size>
consteval auto make_selected_indices(std::array<bool, Size> mask) noexcept
    -> selected_indices<Size> {
    selected_indices<Size> indices;
    for (std::size_t i = 0; i < Size; ++i) {
        if (mask[i]) {
            indices.positions[indices.count++] = i;
        }
    }
    return indices;
}

template <std::size_t Size>
consteval auto make_selected_indices(std::initializer_list<bool> mask) noexcept
    -> selected_indices<Size> {
    selected_indices<Size> indices;
    const auto* it = mask.begin();
    for (std::size_t i = 0; i < Size; ++i, ++it) {
        if (*it) {
            indices.positions[indices.count++] = i;
        }
    }
    return indices;
}

template <
    selected_indices Selected, typename List,
    typename = std::make_index_sequence<Selected.count>>
struct select_elements;

template <
    selected_indices Selected, template <typename...> typename Tmp,
    typename... Tys, std::size_t... Is>
struct select_elements<Selected, Tmp<Tys...>, std::index_sequence<Is...>> {
    using type = Tmp<type_at<Selected.positions[Is], Tys...>...>;
};

template <
    selected_indices Selected, template <auto...> typename Tmp, auto... Vals,
    std::size_t... Is>
struct select_elements<Selected, Tmp<Vals...>, std::index_sequence<Is...>> {
    using type =
        Tmp<value_list_element_v<Selected.positions[Is], Tmp<Vals...>>...>;
};

template <selected_indices Selected, typename List>
using select_elements_t = select_elements<Selected, List>::type;

} // namespace neutecs
