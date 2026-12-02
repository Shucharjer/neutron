// IWYU pragma: private, include <neutron/reflection.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <string_view>
    #include <tuple>
#endif
#include "neutron/detail/concepts/value.hpp"
#include "neutron/detail/reflection/legacy/concepts.hpp"
#include "neutron/detail/reflection/legacy/destroy.hpp"
#include "neutron/detail/reflection/legacy/hash_of.hpp"
#include "neutron/detail/reflection/legacy/member_count.hpp"
#include "neutron/detail/reflection/legacy/member_names.hpp"
#include "neutron/detail/reflection/legacy/member_offset.hpp"
#include "neutron/detail/reflection/legacy/member_traits.hpp"
#include "neutron/detail/reflection/legacy/name_of.hpp"
#include "neutron/detail/reflection/type_traits.hpp"
#include "neutron/detail/string/tstring.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron::_refl_legacy {

inline constexpr std::string_view empty_string;
inline constexpr std::tuple<> empty_tuple{};

/**
 * @brief Recording basic information about a type.
 *
 */
ATOM_EXPORT struct basic_reflected {
public:
    constexpr basic_reflected(const basic_reflected&) noexcept = default;
    constexpr basic_reflected&
        operator=(const basic_reflected&) noexcept = default;

    constexpr basic_reflected(basic_reflected&& obj) noexcept
        : name_(obj.name_), hash_(obj.hash_) {}
    constexpr basic_reflected& operator=(basic_reflected&& obj) noexcept {
        name_    = obj.name_;
        hash_    = obj.hash_;
        destroy_ = obj.destroy_;
        return *this;
    }

    constexpr ~basic_reflected() noexcept = default;

    /**
     * @brief Get the name of this reflected type.
     *
     * @return std::string_view The name.
     */
    [[nodiscard]] constexpr auto name() const noexcept -> std::string_view {
        return name_;
    }

    /**
     * @brief Get the hash value of this reflected type.
     *
     * @return std::size_t
     */
    [[nodiscard]] constexpr auto hash() const noexcept -> std::size_t {
        return hash_;
    }

    constexpr void destroy(void* ptr) const { destroy_(ptr); }

protected:
    constexpr explicit basic_reflected(
        std::string_view name, const std::size_t hash,
        void (*destroy)(void*) = nullptr) noexcept
        : name_(name), hash_(hash), destroy_(destroy) {}

private:
    std::string_view name_;
    std::size_t hash_;
    void (*destroy_)(void*) = nullptr;
};

/**
 * @brief A type stores reflected information.
 *
 * @tparam Ty The reflected type.
 */
ATOM_EXPORT template <value Ty>
struct reflected final : public basic_reflected {
    constexpr reflected() noexcept
        : basic_reflected(
              name_of<Ty>(), hash_of<Ty>(),
              &::neutron::_refl_legacy::wrapped_destroy<Ty>) {}

    reflected(const reflected&) noexcept            = default;
    reflected(reflected&&) noexcept                 = default;
    reflected& operator=(const reflected&) noexcept = default;
    reflected& operator=(reflected&&) noexcept      = default;
    constexpr ~reflected() noexcept                 = default;

private:
    static const auto& _traits()
    requires default_reflectible_aggregate<Ty>
    {
        constexpr auto names = member_names_of<Ty>();
        const auto& offsets  = offsets_of<Ty>();
        static const auto tuple =
            [&]<std::size_t... Is>(std::index_sequence<Is...>) {
                return std::make_tuple(
                    field_traits<std::tuple_element_t<
                        Is, std::remove_cvref_t<decltype(offsets)>>>{
                        names[Is], std::get<Is>(offsets) }...);
            }(std::make_index_sequence<member_count_of<Ty>()>());
        return tuple;
    }

public:
    /**
     * @brief Fields exploded to outside in the type.
     *
     * You could get the constexpr val when Ty isn't a aggregate.
     * @return constexpr const auto& A tuple contains function traits.
     */
    constexpr const auto& fields() const noexcept {
        if constexpr (default_reflectible_aggregate<Ty>) {
            // static, but not constexpr.
            return reflected::_traits();
        } else if constexpr (has_field_traits<Ty>) {
            return Ty::field_traits();
        } else {
            return empty_tuple;
        }
    }

    /**
     * @brief Functions exploded to outside in the type.
     *
     * @return constexpr const auto& A tuple contains function traits.
     */
    constexpr const auto& functions() const noexcept {
        if constexpr (has_function_traits<Ty>) {
            return Ty::function_traits();
        } else {
            return empty_tuple;
        }
    }
};

/*! @cond TURN_OFF_DOXYGEN */
namespace internal {
template <::neutron::tstring Name, std::size_t Index, typename Tuple>
constexpr void find_traits(const Tuple& tuple, std::size_t& result) {
    if (std::get<Index>(tuple).name() == Name.val) {
        result = Index;
    }
}

template <tstring Name, typename Tuple>
consteval std::size_t index_of(const Tuple& tuple) noexcept {
    constexpr auto index_sequence =
        std::make_index_sequence<std::tuple_size_v<Tuple>>();
    std::size_t result = std::tuple_size_v<Tuple>;
    []<std::size_t... Is>(
        const Tuple& tuple, std::size_t& result, std::index_sequence<Is...>) {
        (internal::find_traits<Name, Is>(tuple, result), ...);
    }(tuple, result, index_sequence);
    return result;
}
} // namespace internal
/*! @endcond */

template <tstring Name, typename Tuple>
consteval std::size_t index_of(const Tuple& tuple) noexcept {
    constexpr auto index = index_of<Name, Tuple>(tuple);
    static_assert(
        index <= std::tuple_size_v<Tuple>,
        "there is no member named as expceted.");
    return index;
}

} // namespace neutron::_refl_legacy
