// IWYU pragma: private, include <neutecs/concepts.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <utility>
#endif
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs {

ATOM_EXPORT template <typename Tag, typename... Args>
concept tag_invocable = requires(Args&&... args) {
    tag_invoke(Tag{}, std::forward<Args>(args)...);
};

ATOM_EXPORT template <typename Tag, typename... Args>
concept nothrow_tag_invocable =
    tag_invocable<Tag, Args...> && requires(Args... args) {
        { tag_invoke(Tag{}, std::forward<Args>(args)...) } noexcept;
    };

} // namespace neutecs
