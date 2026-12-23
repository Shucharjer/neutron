#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <algorithm>
    #include <array>
    #include <charconv>
    #include <concepts>
    #include <cstddef>
    #include <cstdint>
    #include <string_view>
    #include <system_error>
#endif
#include "neutron/detail/string/tstring.hpp"

namespace neutron {

ATOM_EXPORT template <tstring Prefix, tstring OptionName>
struct option_base {
    static constexpr auto option_name   = OptionName.view();
    static constexpr auto option_prefix = Prefix.view();
    static constexpr auto key           = [] {
        std::array<char, Prefix.size() + OptionName.size()> chars{};
        auto next = std::ranges::copy(Prefix.view(), chars.begin()).out;
        std::ranges::copy(OptionName.view(), next);
        return chars;
    }();
    static constexpr std::string_view spelling{ key.data(), key.size() };
    std::size_t count = 0;
};

namespace internal {

template <typename Value>
concept option_value =
    std::same_as<Value, bool> || std::same_as<Value, std::string_view> ||
    (std::integral<Value> && requires(const char* ptr, Value& value) {
        std::from_chars(ptr, ptr, value);
    });

template <typename>
inline constexpr bool is_option = false;

} // namespace internal

ATOM_EXPORT template <
    tstring Prefix, tstring OptionName, internal::option_value Value>
requires(
    !OptionName.empty() && Prefix.view().find('=') == std::string_view::npos &&
    OptionName.view().find('=') == std::string_view::npos &&
    option_base<Prefix, OptionName>::spelling != "--")
struct option : option_base<Prefix, OptionName> {
    using value_type = Value;
    Value value{};
};

namespace internal {

template <tstring Prefix, tstring OptionName, typename Value>
inline constexpr bool is_option<option<Prefix, OptionName, Value>> = true;

} // namespace internal
} // namespace neutron
