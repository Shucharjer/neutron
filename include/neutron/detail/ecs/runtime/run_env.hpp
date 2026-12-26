// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <chrono>
    #include <concepts>
    #include <cstddef>
    #include <memory>
    #include <tuple>
    #include <type_traits>
    #include <utility>
#endif
#include "neutron/detail/ecs/compile-time/conflict.hpp"
#include "neutron/detail/ecs/compile-time/descriptions/execute/group.hpp"
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/ecs/compile-time/queries.hpp"
#include "neutron/detail/ecs/core/world.hpp"
#include "neutron/detail/ecs/runtime/stage_sender.hpp"
#include "neutron/detail/ecs/runtime/world_state.hpp"
#include "neutron/detail/execution/core.hpp"
#include "neutron/detail/lockfree/hardware_destructive_interference_size.hpp"
#include "neutron/detail/metafn/definition.hpp"
#include "neutron/detail/metafn/element.hpp"
#include "neutron/detail/metafn/filter.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <typename T>
concept run_env = requires(T& env) {
    typename T::policy_type;
    env.template get<0>();
};

ATOM_EXPORT template <std::size_t GroupId, typename... Worlds>
class run_env_for_group;

namespace internal {

template <typename World, typename Policy>
class _single_world_env {
public:
    using policy_type     = Policy;
    using descriptor_type = World::descriptor_type;
    using allocator_type  = World::allocator_type;
    using archetype       = World::archetype;
    using command_buffer  = World::command_buffer;

    template <typename Alloc = allocator_type>
    explicit(std::same_as<Policy, individual_t>)
        _single_world_env(const Alloc& alloc = {}, std::size_t parallelism = 1)
        : world_(alloc), state_(alloc, parallelism) {}

    template <typename Alloc>
    explicit _single_world_env(run_env_config<Alloc> config)
        : _single_world_env(config.alloc, config.parallelism) {}

    template <std::size_t Index>
    requires(Index == 0)
    auto& get() & noexcept {
        return world_;
    }

    /// @brief The state the world runs with, e.g. its tick rate.
    template <std::size_t Index>
    requires(Index == 0)
    auto& params() & noexcept {
        return state_;
    }

    template <stage Stage, internal::stage_source Scheduler>
    ATOM_ATTRS(ATOM_NODISCARD)
    execution::sender auto run(Scheduler scheduler, _time_point_t time) & {
        return state_.template run<Stage>(world_, scheduler, time);
    }

private:
    World world_;
    world_state<descriptor_type, allocator_type> state_;
};

} // namespace internal

template <std::size_t GroupId, typename World>
class alignas(hdi_size) run_env_for_group<GroupId, World> :
    public internal::_single_world_env<World, group_t<GroupId>> {
public:
    using internal::_single_world_env<
        World, group_t<GroupId>>::_single_world_env;
};

template <std::size_t GroupId, typename World, typename... Others>
requires(sizeof...(Others) != 0)
class alignas(hdi_size) run_env_for_group<GroupId, World, Others...> {
    static_assert(internal::check_group_conflicts<
                  typename World::descriptor_type,
                  typename Others::descriptor_type...>());

public:
    using policy_type     = group_t<GroupId>;
    using descriptor_type = World::descriptor_type;
    using allocator_type  = World::allocator_type;
    using archetype       = World::archetype;
    using command_buffer  = World::command_buffer;

    template <typename Alloc = allocator_type>
    explicit run_env_for_group(
        const Alloc& alloc = {}, std::size_t parallelism = 1)
        : run_env_for_group(
              std::index_sequence_for<World, Others...>{}, alloc, parallelism) {
    }

    template <typename Alloc>
    explicit run_env_for_group(internal::run_env_config<Alloc> config)
        : run_env_for_group(config.alloc, config.parallelism) {}

    template <std::size_t Index>
    auto& get() & noexcept {
        return worlds_.template get<Index>();
    }

    /// @brief The state the world `Index` runs with, e.g. its tick rate.
    template <std::size_t Index>
    auto& params() & noexcept {
        return states_.template get<Index>();
    }

    /// @brief Runs a stage of every world in the group; the worlds run in
    /// parallel and the sender completes when all of them are done.
    template <stage Stage, internal::stage_source Scheduler>
    ATOM_ATTRS(ATOM_NODISCARD)
    execution::sender auto run(Scheduler scheduler, _time_point_t time) & {
        return [this, &scheduler,
                time]<std::size_t... Is>(std::index_sequence<Is...>) {
            return execution::when_all(
                states_.template get<Is>().template run<Stage>(
                    get<Is>(),
                    internal::stage_context{ scheduler }
                        .template for_child<Is == sizeof...(Others)>(),
                    time)...);
        }(std::index_sequence_for<World, Others...>{});
    }

private:
    template <std::size_t... Is, typename Alloc>
    run_env_for_group(
        std::index_sequence<Is...>, const Alloc& alloc, std::size_t parallelism)
        : worlds_((static_cast<void>(Is), alloc)...),
          states_(
              (static_cast<void>(Is),
               internal::run_env_config<Alloc>{ alloc, parallelism })...) {}

    shared_tuple<World, Others...> worlds_;
    shared_tuple<
        world_state<
            typename World::descriptor_type, typename World::allocator_type>,
        world_state<
            typename Others::descriptor_type,
            typename Others::allocator_type>...>
        states_;
};

template <std::size_t I, std::size_t GroupId, typename... Worlds>
struct type_list_element<I, run_env_for_group<GroupId, Worlds...>> {
    using type = type_at<I, Worlds...>;
};

template <std::size_t GroupId, typename... Worlds>
struct type_list_size<run_env_for_group<GroupId, Worlds...>> {
    static constexpr std::size_t value = sizeof...(Worlds);
};

ATOM_EXPORT template <typename World>
class alignas(hdi_size) run_env_for_individual :
    public internal::_single_world_env<World, individual_t> {
public:
    using internal::_single_world_env<World, individual_t>::_single_world_env;
};

ATOM_EXPORT template <typename... Envs>
class run_envs;

template <>
class run_envs<> : public std::tuple<> {
public:
    using allocator_type = std::allocator<std::byte>;

    template <typename Alloc = allocator_type>
    explicit run_envs(const Alloc& = {}, std::size_t = 1) {}

    template <stage Stage, internal::stage_source Scheduler>
    ATOM_ATTRS(ATOM_NODISCARD)
    execution::sender
        auto run(Scheduler, _time_point_t = _time_point_t::clock::now()) & {
        return execution::just();
    }
};

template <typename Env, typename... Others>
class run_envs<Env, Others...> : public std::tuple<Env, Others...> {
    // `run` runs each stage of every env at the same time.
    static_assert(internal::check_env_conflicts<
                  internal::overlap::same_stage, Env, Others...>());

public:
    using allocator_type = Env::allocator_type;

    template <typename Alloc = allocator_type>
    explicit run_envs(const Alloc& alloc = {}, std::size_t parallelism = 1)
        : run_envs(
              std::index_sequence_for<Env, Others...>{}, alloc, parallelism) {}

    template <stage Stage, internal::stage_source Scheduler>
    ATOM_ATTRS(ATOM_NODISCARD)
    execution::sender auto run(
        Scheduler scheduler,
        _time_point_t time = _time_point_t::clock::now()) & {
        if constexpr (sizeof...(Others) == 0) {
            return std::get<0>(*this).template run<Stage>(scheduler, time);
        } else {
            return [this, &scheduler, time]<std::size_t... Indices>(
                       std::index_sequence<Indices...>) {
                return execution::when_all(
                    std::get<Indices>(*this).template run<Stage>(
                        internal::stage_context{ scheduler }
                            .template for_child<Indices == sizeof...(Others)>(),
                        time)...);
            }(std::index_sequence_for<Env, Others...>{});
        }
    }

private:
    template <typename Alloc, std::size_t... Is>
    run_envs(
        std::index_sequence<Is...>, const Alloc& alloc, std::size_t parallelism)
        : std::tuple<Env, Others...>(
              (static_cast<void>(Is),
               internal::run_env_config<Alloc>{ alloc, parallelism })...) {}
};

template <typename Alloc, auto... Worlds>
struct _run_envs_for_impl {
    using worlds =
        type_list<basic_world<std::remove_cvref_t<decltype(Worlds)>, Alloc>...>;
    static constexpr std::array<
        queries::get_execution_policy_t::policy, sizeof...(Worlds)>
        policies{ get_execution_policy(Worlds)... };

    static consteval auto leaders() {
        selected_indices<sizeof...(Worlds)> result;
        for (std::size_t index = 0; index < policies.size(); ++index) {
            const auto policy = policies[index];
            bool first        = true;
            if (!policy.is_individual) {
                for (std::size_t prev = 0; prev < index; ++prev) {
                    if (!policies[prev].is_individual &&
                        policies[prev].id == policy.id) {
                        first = false;
                        break;
                    }
                }
            }
            if (first) {
                result.positions[result.count++] = index;
            }
        }
        return result;
    }

    template <std::size_t GroupId, typename... Members>
    static run_env_for_group<GroupId, Members...>
        group_for(type_list<Members...>);

    template <std::size_t Index>
    static auto environment() {
        constexpr auto policy = policies[Index];
        if constexpr (policy.is_individual) {
            using world = type_list_element_t<Index, worlds>;
            return std::type_identity<run_env_for_individual<world>>{};
        } else {
            constexpr auto members = make_selected_indices<sizeof...(Worlds)>(
                { (!get_execution_policy(Worlds).is_individual &&
                   get_execution_policy(Worlds).id == policy.id)... });
            using selected = select_elements_t<members, worlds>;
            return std::type_identity<decltype(group_for<policy.id>(
                selected{}))>{};
        }
    }

    static constexpr auto order = leaders();
    template <std::size_t... Indices>
    static auto make(std::index_sequence<Indices...>) -> run_envs<
        typename decltype(environment<order.positions[Indices]>())::type...>;

    using type = decltype(make(std::make_index_sequence<order.count>{}));
};

ATOM_EXPORT template <typename Alloc, auto... Worlds>
using run_envs_for = _run_envs_for_impl<Alloc, Worlds...>::type;

} // namespace neutron

namespace std {

template <std::size_t GroupId, typename... Worlds>
struct tuple_size<::neutron::run_env_for_group<GroupId, Worlds...>> {
    static constexpr std::size_t value = sizeof...(Worlds);
};

template <std::size_t Index, std::size_t GroupId, typename... Worlds>
struct tuple_element<Index, ::neutron::run_env_for_group<GroupId, Worlds...>> {
    using type = ::neutron::type_at<Index, Worlds...>;
};

template <typename World>
struct tuple_size<::neutron::run_env_for_individual<World>> :
    integral_constant<std::size_t, 1> {};

template <typename World>
struct tuple_element<0, ::neutron::run_env_for_individual<World>> {
    using type = World;
};

template <typename... Envs>
struct tuple_size<::neutron::run_envs<Envs...>> {
    static constexpr std::size_t value = sizeof...(Envs);
};

template <std::size_t Index, typename... Envs>
struct tuple_element<Index, ::neutron::run_envs<Envs...>> {
    using type = neutron::type_at<Index, Envs...>;
};

} // namespace std
