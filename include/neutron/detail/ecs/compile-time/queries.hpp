// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <concepts>
    #include <cstddef>
    #include <utility>
#endif
#include "neutron/detail/ecs/compile-time/descriptions/add_systems/add_systems.hpp"
#include "neutron/detail/ecs/compile-time/descriptions/enable_features/enable_events.hpp"
#include "neutron/detail/ecs/compile-time/descriptions/enable_features/enable_render.hpp"
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/metafn/element.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

namespace queries {

ATOM_EXPORT template <stage Stage>
struct get_systems_t {
    template <typename... Args>
    consteval auto operator()(world_descriptor_t<Args...>) const noexcept {
        using desc_t       = world_descriptor_t<Args...>;
        constexpr auto pos = []<std::size_t... Is>(std::index_sequence<Is...>) {
            constexpr std::size_t num = sizeof...(Args);
            std::size_t idx           = num;
            std::size_t cur           = 0;
            std::ignore =
                ((idx == num && _has_same_template<
                                    _add_systems_t<Stage>,
                                    type_list_element_t<Is, type_list<Args...>>>
                      ? idx = cur
                      : 0,
                  ++cur) &&
                 ...);
            return idx;
        }(std::index_sequence_for<Args...>());
        if constexpr (pos == sizeof...(Args)) {
            return _add_systems_t<Stage>{};
        } else {
            return type_list_element_t<pos, type_list<Args...>>{};
        }
    }
};

ATOM_EXPORT template <stage Stage>
constexpr get_systems_t<Stage> get_systems;

ATOM_EXPORT inline constexpr struct get_forward_tick_rate_t {
    template <typename... Args>
    consteval double operator()(world_descriptor_t<Args...>) const noexcept {
        using desc_t = world_descriptor_t<Args...>;
        if constexpr (requires { desc_t::_tick_rate; }) {
            return desc_t::_tick_rate;
        } else {
            return 0.0;
        }
    }
} get_forward_tick_rate;

ATOM_EXPORT inline constexpr struct get_execution_policy_t {
    struct policy {
        bool is_individual = false;
        std::size_t id     = 0;
    };

    template <typename... Args>
    consteval policy operator()(world_descriptor_t<Args...>) const noexcept {
        using desc_t = world_descriptor_t<Args...>;
        if constexpr (requires { desc_t::_is_individual; }) {
            if constexpr (desc_t::_is_individual) {
                return policy{ .is_individual = true, .id = 0 };
            } else if constexpr (requires { desc_t::_group_id; }) {
                return policy{ .is_individual = false,
                               .id            = desc_t::_group_id };
            } else {
                return policy{ .is_individual = false, .id = 0 };
            }
        } else {
            // No `execute<>` clause was piped through — default to group<0>.
            return policy{ .is_individual = false, .id = 0 };
        }
    }
} get_execution_policy;

ATOM_EXPORT template <typename Feature>
struct get_enabled_feature_t {
    template <typename... Args>
    consteval bool operator()(world_descriptor_t<Args...>) const noexcept {
        return std::derived_from<world_descriptor_t<Args...>, Feature>;
    }
};

ATOM_EXPORT inline constexpr get_enabled_feature_t<enable_events_t>
    get_enabled_events;
ATOM_EXPORT inline constexpr get_enabled_feature_t<enable_render_t>
    get_enabled_render;

} // namespace queries

ATOM_EXPORT using queries::get_systems;
ATOM_EXPORT using queries::get_forward_tick_rate;
ATOM_EXPORT using queries::get_execution_policy;
ATOM_EXPORT using queries::get_enabled_events;
ATOM_EXPORT using queries::get_enabled_render;

} // namespace neutron
