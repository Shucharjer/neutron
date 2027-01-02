#pragma once

#if __has_include(<nlohmann/json.hpp>)
    #ifndef ATOM_BUILDING_MODULE
        #include <nlohmann/json.hpp>
    #endif

template <::neutecs::_reflection::reflectible Ty>
inline void to_json(nlohmann::json& json, const Ty& obj) {
    constexpr auto names = neutecs::member_names_of<Ty>();
    [&]<std::size_t... Is>(std::index_sequence<Is...>) {
        ((json[names[Is]] = ::neutecs::get<Is>(obj)), ...);
    }(std::make_index_sequence<neutecs::member_count_v<Ty>>());
}

template <::neutecs::_reflection::reflectible Ty>
inline void from_json(const nlohmann::json& json, Ty& obj) {
    constexpr auto names = neutecs::member_names_of<Ty>();
    [&]<std::size_t... Is>(std::index_sequence<Is...>) {
        ((json.at(names[Is]).get_to(::neutecs::get<Is>(obj))), ...);
    }(std::make_index_sequence<neutecs::member_count_v<Ty>>());
}

    #define NLOHMANN_JSON_SUPPORT                                              \
        template <::neutecs::_reflection::reflectible Ty>                      \
        inline void to_json(nlohmann::json& json, const Ty& obj) {             \
            ::to_json(json, obj);                                              \
        }                                                                      \
        template <::neutecs::_reflection::reflectible Ty>                      \
        inline void from_json(const nlohmann::json& json, Ty& obj) {           \
            ::from_json(json, obj);                                            \
        }                                                                      \
        //

template <>
struct neutecs::serialization<nlohmann::json> {
    template <typename Ty>
    auto operator()(const Ty& obj, nlohmann::json& json) const {
        if constexpr (::neutecs::_reflection::reflectible<Ty>) {
            ::to_json(json, obj);
        } else {
            json = obj;
        }
    }
};

template <>
struct neutecs::deserialization<nlohmann::json> {
    template <typename Ty>
    auto operator()(Ty& obj, const nlohmann::json& json) const {
        if constexpr (::neutecs::_reflection::reflectible<Ty>) {
            ::from_json(json, obj);
        } else {
            obj = json;
        }
    }
};

#endif
