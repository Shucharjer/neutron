// IWYU pragma: private, include <neutron/ecs.hpp>
#pragma once
#include "neutron/detail/ecs/fwd.hpp"

#ifndef ATOM_BUILDING_MODULE
    #include <array>
    #include <chrono>
    #include <cstddef>
    #include <memory>
    #include <stdexcept>
    #include <tuple>
    #include <vector>
#endif
#include "neutron/detail/concepts/allocator.hpp"
#include "neutron/detail/ecs/compile-time/collect_params/local.hpp"
#include "neutron/detail/ecs/compile-time/collect_params/query.hpp"
#include "neutron/detail/ecs/compile-time/collect_params/res.hpp"
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/ecs/compile-time/queries.hpp"
#include "neutron/detail/ecs/core/archetype.hpp"
#include "neutron/detail/ecs/core/command_buffer.hpp"
#include "neutron/detail/ecs/core/world_base.hpp"
#include "neutron/detail/ecs/runtime/tasks.hpp"
#include "neutron/detail/ecs/utility/byte_allocator.hpp"
#include "neutron/detail/execution/core.hpp"
#include "neutron/detail/memory/rebind_alloc.hpp"
#include "neutron/detail/metafn/convert.hpp"
#include "neutron/detail/metafn/export.hpp"
#include "neutron/detail/metafn/rebind.hpp"
#include "neutron/detail/metafn/size.hpp"
#include "neutron/detail/metafn/unique.hpp"
#include "neutron/detail/tuple/shared_tuple.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

class _tick_rate_base {
public:
    void set_last_update(_time_point_t time) noexcept { _last_update = time; }
    ATOM_ATTRS(ATOM_NODISCARD) _time_point_t get_last_update() const noexcept {
        return _last_update;
    }

protected:
    _time_point_t _last_update{};
};

template <typename Descriptor>
class _basic_world_tick_rate_t : public _tick_rate_base {
public:
    static constexpr auto get_tick_interval() noexcept {
        constexpr auto rate = get_forward_tick_rate(Descriptor());
        return std::chrono::duration<double>{ rate == 0.0 ? 0.0 : 1.0 / rate };
    }

    ATOM_ATTRS(ATOM_NODISCARD) bool should_update(_time_point_t time) const noexcept {
        using namespace std::chrono;
        constexpr double forward_tick_rate =
            get_forward_tick_rate(Descriptor());
        if constexpr (forward_tick_rate == 0.0) {
            return true;
        } else {
            const auto dur = duration<double>(1 / forward_tick_rate);
            return time >= _last_update + dur;
        }
    }
};
template <typename Descriptor>
requires(get_forward_tick_rate(Descriptor()) < 0.0)
class _basic_world_tick_rate_t<Descriptor> : public _tick_rate_base {
public:
    ATOM_ATTRS(ATOM_NODISCARD) bool should_update(_time_point_t time) const noexcept {
        using namespace std::chrono;
        return time >= _last_update + interval_;
    }
    ATOM_ATTRS(ATOM_NODISCARD) int get_tick_rate() const noexcept { return rate_; }
    ATOM_ATTRS(ATOM_NODISCARD) auto get_tick_interval() const noexcept { return interval_; }
    void set_tick_rate(int tick_rate) {
        if (tick_rate < 0) {
            throw std::invalid_argument("tick rate must be nonnegative");
        }
        rate_     = tick_rate;
        interval_ = std::chrono::duration<double>(
            tick_rate == 0 ? 0.0 : 1.0 / tick_rate);
    }

private:
    int rate_ = 120;
    std::chrono::duration<double> interval_{ 1.0 / 120.0 }; // NOLINT
};

template <typename Descriptor>
class _basic_world_task_base : public _basic_world_tick_rate_t<Descriptor> {
protected:
    ATOM_NO_UNIQUE_ADDR internal::world_tasks<Descriptor> tasks_;
};

ATOM_EXPORT template <
    typename Desc, unfancy_allocator Alloc = std::allocator<std::byte>>
class basic_world;

template <typename Alloc>
constexpr bool _is_byte_allocator =
    std::same_as<typename std::allocator_traits<Alloc>::value_type, std::byte>;

template <typename Descriptor, unfancy_allocator Alloc>
requires internal::byte_allocator<Alloc>
class basic_world<Descriptor, Alloc> :
    public _basic_world_task_base<Descriptor>,
    public world_base<Alloc> {
    template <stage Stage, auto, typename>
    friend struct construct_from_world_t;
    friend struct world_accessor;

    template <typename TypeList>
    using _shared_tuple = type_list_rebind_t<shared_tuple, TypeList>;

    auto _base() & noexcept -> world_base<Alloc>& {
        return *static_cast<world_base<Alloc>*>(this);
    }

    auto _base() const& noexcept -> const world_base<Alloc>& {
        return *static_cast<const world_base<Alloc>*>(this);
    }

    template <typename Ty>
    using _allocator_t = rebind_alloc_t<Alloc, Ty>;

    template <typename Ty>
    using _vector_t = ::std::vector<Ty, _allocator_t<Ty>>;

public:
    using descriptor_type = Descriptor;
    using allocator_type  = Alloc;
    using archetype       = ::neutron::archetype<Alloc>;
    using command_buffer  = ::neutron::command_buffer<Alloc>;

    static constexpr bool individual =
        get_execution_policy(Descriptor()).is_individual;
    static constexpr std::size_t group_id =
        get_execution_policy(Descriptor()).id;

    template <typename Al = Alloc>
    constexpr explicit basic_world(const Al& alloc = {})
        : basic_world(
              std::make_index_sequence<type_list_size_v<queriors_type>>{},
              alloc) {}

    template <stage Stage>
    static consteval auto get_tasks() noexcept {
        return get_systems<Stage>(Descriptor{});
    }

    template <stage Stage, execution::scheduler Scheduler>
    ATOM_ATTRS(ATOM_NODISCARD)
    execution::sender auto run(
        Scheduler scheduler,
        _time_point_t time = _time_point_t::clock::now()) & {
        auto& tasks = std::get<static_cast<std::size_t>(Stage)>(this->tasks_);
        if constexpr (
            std::remove_reference_t<decltype(tasks)>::plan::count == 0) {
            return execution::just();
        } else {
            auto sender = tasks.run(*this, scheduler, time);
            if constexpr (
                is_hifreq_stage(Stage) &&
                get_forward_tick_rate(Descriptor{}) != 0.0) {
                return internal::conditional_sender{
                    tasks.clock.due(time, this->get_tick_interval()),
                    std::move(sender) | execution::then([&tasks, time] {
                        tasks.clock.complete(time);
                    })
                };
            } else {
                return sender;
            }
        }
    }

    template <stage Stage, auto Function>
    void set_system_tick_rate(int rate) {
        using plan = internal::task_plan<decltype(get_tasks<Stage>())>;
        constexpr auto index = plan::template index_of<Function>();
        static_assert(
            index < plan::count, "system was not added to this stage");
        if constexpr (index < plan::count) {
            static_assert(
                is_hifreq_stage(Stage) && plan::tick_rates[index] < 0,
                "system requires dynamic_tick_rate in a high-frequency stage");
            auto& tasks =
                std::get<static_cast<std::size_t>(Stage)>(this->tasks_);
            std::get<index>(tasks.clocks).set_tick_rate(rate);
        }
    }

private:
    // The command buffers of stage S are those from `_command_offsets[S]` up
    // to `_command_offsets[S + 1]`, one per system taking a `command_list`, in
    // the order of the systems.
    static constexpr auto _command_offsets = []<std::size_t... Ss>(
                                                 std::index_sequence<Ss...>) {
        constexpr std::array<std::size_t, _stage_count> counts{
            internal::task_plan<decltype(get_systems<static_cast<stage>(Ss)>(
                Descriptor{}))>::command_list_count...
        };
        std::array<std::size_t, _stage_count + 1> result{};
        for (std::size_t index = 0; index < _stage_count; ++index) {
            result[index + 1] = result[index] + counts[index];
        }
        return result;
    }(std::make_index_sequence<_stage_count>());

    /// @brief The command buffers of the systems of `Stage`.
    template <stage Stage>
    command_buffer* _command_buffers() noexcept {
        return command_buffers_.data() +
               _command_offsets[static_cast<std::size_t>(Stage)];
    }

    template <typename Query>
    struct _to_querior {
        using type = typename Query::template querior_type<Alloc>;
    };

    /// @brief One cached querior per distinct query requested by a system.
    using queriors_type = type_list_convert_t<
        _to_querior, unique_type_list_t<query_cache_of<descriptor_type>>>;
    using resources_type = unique_type_list_t<type_list_convert_t<
        std::remove_cvref,
        type_list_export_as_t<
            res, collect_params_of<descriptor_type, res, false>>>>;
    using locals_type =
        collect_params_with_sys_of<descriptor_type, local, false>;

    template <std::size_t... Is, typename Al>
    constexpr basic_world(std::index_sequence<Is...>, const Al& alloc)
        : world_base<Alloc>(alloc), queries_((static_cast<void>(Is), alloc)...),
          command_buffers_(_allocator_t<command_buffer>{ alloc }) {
        command_buffers_.reserve(_command_offsets.back());
        for (std::size_t index = 0; index < _command_offsets.back(); ++index) {
            command_buffers_.emplace_back(alloc);
        }
    }

    // Called where nothing else uses the world, see `basic_querior::sync`.
    void _sync_queriors() {
        constexpr auto count = type_list_size_v<queriors_type>;
        if constexpr (count != 0) {
            [this]<std::size_t... Is>(std::index_sequence<Is...>) {
                (queries_.template get<Is>().sync(*this), ...);
            }(std::make_index_sequence<count>());
        }
    }

    ATOM_NO_UNIQUE_ADDR _shared_tuple<queriors_type> queries_;
    ATOM_NO_UNIQUE_ADDR _shared_tuple<resources_type> resources_;
    ATOM_NO_UNIQUE_ADDR _shared_tuple<locals_type> locals_;
    _vector_t<command_buffer> command_buffers_;
    // `stop_request` signals this source; the runtime points it at its own.
    execution::inplace_stop_source own_stop_source_;
    execution::inplace_stop_source* stop_source_ = &own_stop_source_;
};

ATOM_EXPORT template <typename Desc, unfancy_allocator Alloc>
class basic_world : public basic_world<Desc, rebind_alloc_t<Alloc, std::byte>> {
public:
    using basic_world<Desc, rebind_alloc_t<Alloc, std::byte>>::basic_world;
};

ATOM_EXPORT template <auto Desc, typename Alloc = std::allocator<std::byte>>
using world_of = basic_world<std::remove_cvref_t<decltype(Desc)>, Alloc>;

ATOM_EXPORT template <
    descriptor auto Descriptor,
    unfancy_allocator Alloc = std::allocator<std::byte>>
auto make_world(const Alloc& alloc = {})
    -> basic_world<decltype(Descriptor), Alloc> {
    return basic_world<decltype(Descriptor), Alloc>(alloc);
}

ATOM_EXPORT template <
    descriptor auto... Descriptors,
    unfancy_allocator Alloc = std::allocator<std::byte>>
auto make_worlds(const Alloc& alloc = {}) -> std::tuple<
    basic_world<decltype(Descriptors), rebind_alloc_t<Alloc, std::byte>>...> {
    return {
        basic_world<decltype(Descriptors), rebind_alloc_t<Alloc, std::byte>>(
            alloc)...
    };
}

} // namespace neutron
