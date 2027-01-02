// IWYU pragma: private, include <neutecs/concepts.hpp>
#pragma once
#include "neutecs/detail/utility/macros.hpp"

#if ATOM_HAS_FEATURE(__cpp_trivial_relocatability) &&                          \
    __cpp_trivial_relocatability >= 202502L && false

namespace neutecs {

template <typename Ty>
using trivially_relocatible =
    std::is_trivially_relocatible_v<Ty>; // the prossible interface

}

#else

    #if ATOM_HAS_REFLECTION

        #ifndef ATOM_BUILDING_MODULE
            #include <meta>
        #endif

namespace neutecs {

namespace _trivially_relocatible {

consteval bool _is_trivially_relocatible(std::meta::info type);

/// @note Private bases and members must be inspected as well, so all queries
/// use an unchecked access context.
consteval std::meta::access_context _context() noexcept {
    return std::meta::access_context::unchecked();
}

consteval bool _is_trivially_relocatible_subobject(std::meta::info subobject) {
    const auto type = std::meta::type_of(subobject);
    return std::meta::is_reference_type(type) ||
           _is_trivially_relocatible(type);
}

consteval bool _is_eligible_for_relocation(std::meta::info type) {
    for (auto base : std::meta::bases_of(type, _context())) {
        if (std::meta::is_virtual(base) ||
            !_is_trivially_relocatible_subobject(base)) {
            return false;
        }
    }
    for (auto member : std::meta::nonstatic_data_members_of(type, _context())) {
        if (!_is_trivially_relocatible_subobject(member)) {
            return false;
        }
    }
    return std::meta::is_destructible_type(type);
}

consteval bool _is_trivially_relocatible_if_eligible(std::meta::info) {
    return false; // `trivially_relocatible_if_eligible` is not implemented
}

consteval bool _is_union_without_user_declared_special_member_functions(
    std::meta::info type) {
    if (!std::meta::is_union_type(type)) {
        return false;
    }
    for (auto member : std::meta::members_of(type, _context())) {
        if (std::meta::is_special_member_function(member) &&
            std::meta::is_user_declared(member)) {
            return false;
        }
    }
    return true;
}

consteval bool _is_neither_user_provided_nor_deleted(std::meta::info member) {
    return !std::meta::is_user_provided(member) &&
           !std::meta::is_deleted(member);
}

/// @brief Checks the special member selected for an xvalue of the class.
/// @note A defaulted move operation defined as deleted is ignored by overload
/// resolution, so the copy operation is selected instead.
consteval bool _is_default_movable(std::meta::info type) {
    bool move_ctor      = false;
    bool move_assign    = false;
    bool copy_ctor_ok   = true;
    bool copy_assign_ok = true;
    for (auto member : std::meta::members_of(type, _context())) {
        if (!std::meta::is_special_member_function(member)) {
            continue;
        }
        if (std::meta::is_move_constructor(member) ||
            std::meta::is_move_assignment(member)) {
            if (std::meta::is_defaulted(member) &&
                std::meta::is_deleted(member)) {
                continue;
            }
            if (!_is_neither_user_provided_nor_deleted(member)) {
                return false;
            }
            move_ctor |= std::meta::is_move_constructor(member);
            move_assign |= std::meta::is_move_assignment(member);
        } else if (std::meta::is_copy_constructor(member)) {
            copy_ctor_ok &= _is_neither_user_provided_nor_deleted(member);
        } else if (std::meta::is_copy_assignment(member)) {
            copy_assign_ok &= _is_neither_user_provided_nor_deleted(member);
        } else if (
            std::meta::is_destructor(member) &&
            !_is_neither_user_provided_nor_deleted(member)) {
            return false;
        }
    }
    return (move_ctor || copy_ctor_ok) && (move_assign || copy_assign_ok);
}

consteval bool _is_trivially_relocatible(std::meta::info type) {
    type = std::meta::remove_cv(std::meta::remove_all_extents(type));
    if (std::meta::is_scalar_type(type)) {
        return true;
    }

    // void, references and functions are not relocatable
    if (!std::meta::is_class_type(type) && !std::meta::is_union_type(type)) {
        return false;
    }

    return _is_eligible_for_relocation(type) &&
           (_is_trivially_relocatible_if_eligible(type) ||
            _is_union_without_user_declared_special_member_functions(type) ||
            _is_default_movable(type));
}

} // namespace _trivially_relocatible

ATOM_EXPORT template <typename Ty>
concept trivially_relocatible =
    _trivially_relocatible::_is_trivially_relocatible(^^Ty);

} // namespace neutecs

    #elif __has_builtin(__builtin_is_cpp_trivially_relocatible)

namespace neutecs {

ATOM_EXPORT template <typename Ty>
concept trivially_relocatible = __builtin_is_cpp_trivially_relocatible(Ty);
}

    #elif !defined(__clang__) && ATOM_HAS_BUILTIN(__is_trivially_relocatible)

namespace neutecs {

/// @note: The implementation of `__is_trivially_relocatible` is since cxx03 and
/// it does not implement the semantics of any current or future trivial
/// relocation proposal and it can lead to incorrect optimizations on some
/// platforms (Windows) and supported compilers (AppleClang).
ATOM_EXPORT template <typename Ty>
concept trivially_relocatible = __is_trivially_relocatible(Ty);

} // namespace neutecs

    #else

        #ifndef ATOM_BUILDING_MODULE
            #include <type_traits>
        #endif

namespace neutecs {

ATOM_EXPORT template <typename Ty>
concept trivially_relocatible = std::is_trivially_copyable_v<Ty>;

} // namespace neutecs

    #endif

#endif
