#pragma once

#if __has_include(<lua.hpp>) && __has_include(<sol/sol.hpp>)
    #ifndef ATOM_BUILDING_MODULE
        #include <type_traits>
        #include <sol/sol.hpp>
    #endif

namespace neutecs::internal {
template <::neutecs::concepts::reflectible Ty>
nlohmann::json to_json(const Ty& obj) {
    nlohmann::json json;
    ::to_json(json, obj);
    return json;
}

template <::neutecs::concepts::reflectible Ty>
void from_json(Ty& obj, const nlohmann::json& json) {
    ::from_json(json, obj);
}
} // namespace neutecs::internal

namespace neutecs {

template <::neutecs::concepts::pure Ty>
inline sol::usertype<Ty> bind_to_lua(sol::state& lua) noexcept {
    constexpr auto name = ::neutecs::name_of<Ty>();
    auto usertype       = lua.new_usertype<Ty>();

    if constexpr (std::is_default_constructible_v<Ty>) {
        usertype["new"] = sol::constructors<Ty()>();
    }

    constexpr auto reflected = ::neutecs::reflected<Ty>();
    if constexpr (::neutecs::concepts::reflectible<Ty>) {
        if constexpr (::neutecs::concepts::aggregate<Ty>) {
            const auto& fields = reflected.fields();
            [&]<std::size_t... Is>(std::index_sequence<Is...>) {
                ((usertype[std::get<Is>(fields).name()] =
                      std::get<Is>(fields).pointer()),
                 ...);
            }(std::make_index_sequence<std::tuple_size_v<decltype(fields)>>());
        } else if constexpr (::neutecs::concepts::has_field_traits<Ty>) {
            constexpr auto& fields = reflected.fields();
            [&]<std::size_t... Is>(std::index_sequence<Is...>) {
                ((usertype[std::get<Is>(fields).name()] =
                      std::get<Is>(fields).pointer()),
                 ...);
            }(std::make_index_sequence<std::tuple_size_v<decltype(fields)>>());
        }

    #if __has_include(<nlohmann/json.hpp>)
        usertype["to_json"]   = &internal::to_json<Ty>;
        usertype["from_json"] = &internal::from_json<Ty>;
    #endif
    }

    if constexpr (::neutecs::concepts::has_function_traits<Ty>) {
        const auto& funcs = reflected.functions();
        [&]<std::size_t... Is>(std::index_sequence<Is...>) {
            ((usertype[std::get<Is>(funcs).name()] =
                  std::get<Is>(funcs).pointer()),
             ...);
        }(std::make_index_sequence<std::tuple_size_v<decltype(funcs)>>());
    }
}

} // namespace neutecs

#endif
