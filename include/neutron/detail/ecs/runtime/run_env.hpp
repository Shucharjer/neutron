// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#ifndef ATOM_BUILDING_MODULE
    #include <chrono>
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
#include "neutron/detail/metafn/rebind.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

ATOM_EXPORT template <typename T>
concept run_env = requires(T& env) {
    typename T::policy_type;
    env.template get<0>();
};

ATOM_EXPORT template <std::size_t GroupId, typename... Worlds>
class run_env_for_group;

template <std::size_t GroupId, typename World>
class alignas(hdi_size) run_env_for_group<GroupId, World> {
public:
    using policy_type     = group_t<GroupId>;
    using descriptor_type = World::descriptor_type;
    using allocator_type  = World::allocator_type;
    using archetype       = World::archetype;
    using command_buffer  = World::command_buffer;

    template <typename Alloc = allocator_type>
    run_env_for_group(const Alloc& alloc = {}, std::size_t parallelism = 1)
        : world_(alloc), state_(alloc, parallelism) {}

    template <typename Alloc>
    explicit run_env_for_group(internal::run_env_config<Alloc> config)
        : run_env_for_group(config.alloc, config.parallelism) {}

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

    template <stage Stage, execution::scheduler Scheduler>
    ATOM_ATTRS(ATOM_NODISCARD)
    execution::sender auto run(Scheduler scheduler, _time_point_t time) & {
        return state_.template run<Stage>(world_, scheduler, time);
    }

private:
    World world_;
    world_state<descriptor_type, allocator_type> state_;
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
    template <stage Stage, execution::scheduler Scheduler>
    ATOM_ATTRS(ATOM_NODISCARD)
    execution::sender auto run(Scheduler scheduler, _time_point_t time) & {
        return [this, &scheduler,
                time]<std::size_t... Is>(std::index_sequence<Is...>) {
            return execution::when_all(
                states_.template get<Is>().template run<Stage>(
                    get<Is>(),
                    internal::_started_together<Is == sizeof...(Others)>(
                        scheduler),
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

ATOM_EXPORT template <typename World>
class alignas(hdi_size) run_env_for_individual {
public:
    using policy_type     = individual_t;
    using descriptor_type = World::descriptor_type;
    using allocator_type  = World::allocator_type;
    using archetype       = World::archetype;
    using command_buffer  = World::command_buffer;

    template <typename Alloc = allocator_type>
    explicit run_env_for_individual(
        const Alloc& alloc = {}, std::size_t parallelism = 1)
        : world_(alloc), state_(alloc, parallelism) {}

    template <typename Alloc>
    explicit run_env_for_individual(internal::run_env_config<Alloc> config)
        : run_env_for_individual(config.alloc, config.parallelism) {}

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

    template <stage Stage, execution::scheduler Scheduler>
    ATOM_ATTRS(ATOM_NODISCARD)
    execution::sender auto run(Scheduler scheduler, _time_point_t time) & {
        return state_.template run<Stage>(world_, scheduler, time);
    }

private:
    World world_;
    world_state<descriptor_type, allocator_type> state_;
};

template <typename Alloc, typename Envs, auto... Worlds>
struct _run_envs_for_impl;
template <typename Alloc, typename... Envs>
struct _run_envs_for_impl<Alloc, type_list<Envs...>> {
    using type = type_list<Envs...>;
};
template <typename Alloc, typename... Envs, auto World, auto... Others>
struct _run_envs_for_impl<Alloc, type_list<Envs...>, World, Others...> {
    static constexpr auto policy          = get_execution_policy(World);
    static constexpr bool is_individual   = policy.is_individual;
    static constexpr std::size_t group_id = policy.id;

    using descriptor_t = std::remove_cvref_t<decltype(World)>;
    using world_t      = basic_world<descriptor_t, Alloc>;
    using env_t        = std::conditional_t<
        is_individual, run_env_for_individual<world_t>,
        run_env_for_group<group_id, world_t>>;

    using type =
        _run_envs_for_impl<Alloc, type_list<Envs..., env_t>, Others...>::type;
};

template <typename>
struct _run_envs_combine;

template <typename, typename>
struct _run_envs_combine_impl;

template <template <typename...> typename Tmp, typename... Result>
struct _run_envs_combine_impl<Tmp<>, Tmp<Result...>> {
    using type = Tmp<Result...>;
};

template <typename>
struct _run_env_combine;

template <
    template <typename...> typename Tmp, std::size_t GroupId,
    typename... Worlds>
struct _run_env_combine<Tmp<run_env_for_group<GroupId, Worlds>...>> {
    using type = run_env_for_group<GroupId, Worlds...>;
};

template <
    template <typename...> typename Tmp, std::size_t GroupId, typename World,
    typename... Others, typename... Result>
struct _run_envs_combine_impl<
    Tmp<run_env_for_group<GroupId, World>, Others...>, Tmp<Result...>> {
    using policy_type = group_t<GroupId>;
    template <typename T>
    using filter = std::is_same<typename T::policy_type, policy_type>;
    template <typename T>
    using neg    = std::negation<filter<T>>;
    using envs_t = type_list_filter_t<
        filter, Tmp<run_env_for_group<GroupId, World>, Others...>>;
    using env_t    = _run_env_combine<envs_t>::type;
    using others_t = type_list_filter_t<
        neg, Tmp<run_env_for_group<GroupId, World>, Others...>>;
    using result_t = Tmp<Result..., env_t>;
    using type     = _run_envs_combine_impl<others_t, result_t>::type;
};

template <
    template <typename...> typename Tmp, typename World, typename... Others,
    typename... Result>
struct _run_envs_combine_impl<
    Tmp<run_env_for_individual<World>, Others...>, Tmp<Result...>> {
    using others_t = Tmp<Others...>;
    using result_t = Tmp<Result..., run_env_for_individual<World>>;
    using type     = _run_envs_combine_impl<others_t, result_t>::type;
};

template <template <typename...> typename Tmp, typename... Envs>
struct _run_envs_combine<Tmp<Envs...>> {
    using type = _run_envs_combine_impl<Tmp<Envs...>, Tmp<>>::type;
};

ATOM_EXPORT template <typename... Envs>
class run_envs;

template <>
class run_envs<> : public std::tuple<> {
public:
    using allocator_type = std::allocator<std::byte>;

    template <typename Alloc = allocator_type>
    explicit run_envs(const Alloc& = {}, std::size_t = 1) {}

    template <stage Stage, execution::scheduler Scheduler>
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

    template <stage Stage, execution::scheduler Scheduler>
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
                        internal::_started_together<
                            Indices == sizeof...(Others)>(scheduler),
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

ATOM_EXPORT template <typename Alloc, auto... Worlds>
using run_envs_for = type_list_rebind_t<
    run_envs, typename _run_envs_combine<typename _run_envs_for_impl<
                  Alloc, type_list<>, Worlds...>::type>::type>;

} // namespace neutron

namespace std {

template <std::size_t GroupId, typename... Worlds>
struct tuple_size<::neutron::run_env_for_group<GroupId, Worlds...>> {
    static constexpr std::size_t value = sizeof...(Worlds);
};

template <std::size_t Index, std::size_t GroupId, typename... Worlds>
struct tuple_element<Index, ::neutron::run_env_for_group<GroupId, Worlds...>> :
    ::neutron::type_list_element<Index, ::neutron::type_list<Worlds...>> {};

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
struct tuple_element<Index, ::neutron::run_envs<Envs...>> :
    ::neutron::type_list_element<Index, ::neutron::type_list<Envs...>> {};

} // namespace std
