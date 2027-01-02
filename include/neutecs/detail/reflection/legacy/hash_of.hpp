// IWYU pragma: private, include <neutecs/reflection.hpp>
#pragma once
#include "neutecs/detail/reflection/hash_fn.hpp"
#include "neutecs/detail/reflection/legacy/name_of.hpp"
#include "neutecs/detail/utility/macros.hpp"

namespace neutecs::_refl_legacy {

ATOM_EXPORT template <typename Ty, auto Hasher = ::neutecs::internal::hash>
requires std::is_same_v<Ty, std::remove_cvref_t<Ty>>
consteval auto hash_of() noexcept {
    constexpr auto name = name_of<Ty>();
    return Hasher(name);
}

} // namespace neutecs::_refl_legacy
