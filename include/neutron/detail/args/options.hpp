#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <iostream>
    #include <span>
#endif
#include "neutron/detail/args/arg.hpp"

namespace neutron {

namespace internal {

template <typename... Opts>
consteval bool unique_options() {
    constexpr std::array<std::string_view, sizeof...(Opts)> keys{
        Opts::spelling...
    };
    for (std::size_t index = 0; index < keys.size(); ++index) {
        for (std::size_t previous = 0; previous < index; ++previous) {
            if (keys[previous] == keys[index]) {
                return false;
            }
        }
    }
    return true;
}

struct option_error {
    std::string_view message;
    std::string_view value{};
};

template <typename... Opts, typename Opt>
option_error read_option(
    Opt& opt, std::string_view token, std::size_t separator,
    std::span<const char* const>& rest) noexcept {
    using value_type = typename Opt::value_type;
    if constexpr (std::same_as<value_type, bool>) {
        if (separator != std::string_view::npos) {
            return { "flag takes no value" };
        }
        opt.value = true;
    } else {
        if (separator == std::string_view::npos) {
            if (rest.empty() || rest.front() == nullptr) {
                return { "missing value" };
            }
            token          = rest.front();
            const auto key = token.substr(0, token.find('='));
            if (token == "--" || ((key == Opts::spelling) || ...)) {
                return { "missing value" };
            }
            rest = rest.subspan(1);
        } else {
            token.remove_prefix(separator + 1);
        }
        if constexpr (std::same_as<value_type, std::string_view>) {
            opt.value = token;
        } else {
            if (token.empty()) {
                return { "missing value" };
            }
            const auto* end = token.data() + token.size();
            auto result     = std::from_chars(token.data(), end, opt.value);
            if (result.ec == std::errc::result_out_of_range) {
                return { "integer out of range", token };
            }
            if (result.ec != std::errc{} || result.ptr != end) {
                return { "invalid integer", token };
            }
        }
    }
    ++opt.count;
    return {};
}

} // namespace internal

ATOM_EXPORT template <typename... Opts>
requires(
    (internal::is_option<Opts> && ...) && internal::unique_options<Opts...>())
struct options : Opts... {
    std::span<const char* const> remaining{};

    template <typename Opt>
    requires(std::same_as<Opt, Opts> || ...)
    ATOM_ATTRS(ATOM_NODISCARD)
    constexpr const Opt& get() const noexcept {
        return *this;
    }

    bool parse(
        int argc, const char* const* argv, std::ostream& errors = std::cerr) {
        if (argc < 0 || (argc > 0 && argv == nullptr)) {
            errors << "Invalid argument list\n";
            return false;
        }
        options parsed{};
        std::span<const char* const> rest{ argv,
                                           static_cast<std::size_t>(argc) };
        if (!rest.empty()) {
            rest = rest.subspan(1);
        }
        while (!rest.empty()) {
            const auto index = static_cast<std::size_t>(argc) - rest.size();
            if (rest.front() == nullptr) {
                errors << "argv[" << index << "]: null argument\n";
                return false;
            }
            const std::string_view token = rest.front();
            rest                         = rest.subspan(1);
            if (token == "--") {
                parsed.remaining = rest;
                break;
            }
            const auto separator = token.find('=');
            const auto key       = token.substr(0, separator);
            internal::option_error error{ "unknown option" };
            auto match = [&]<typename Opt>(Opt& opt) {
                if (key != Opt::spelling) {
                    return false;
                }
                error =
                    internal::read_option<Opts...>(opt, token, separator, rest);
                return true;
            };
            (void)(match(static_cast<Opts&>(parsed)) || ...);
            if (!error.message.empty()) {
                errors << "argv[" << index << "] '" << key
                       << "': " << error.message;
                if (!error.value.empty()) {
                    errors << " '" << error.value << "'";
                }
                errors << '\n';
                return false;
            }
        }
        *this = parsed;
        return true;
    }

    static void
        print_usage(std::string_view prog, std::ostream& out = std::cout) {
        out << "Usage: " << prog;
        ((out << " [" << Opts::spelling
              << (std::same_as<typename Opts::value_type, bool> ? "]"
                                                                : " <value>]")),
         ...);
        out << '\n';
    }
};

} // namespace neutron
