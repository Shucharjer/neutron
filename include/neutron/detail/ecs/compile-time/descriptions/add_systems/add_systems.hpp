#pragma once
#include "neutron/detail/ecs/compile-time/descriptions/add_systems/requires.hpp"
#include "neutron/detail/ecs/compile-time/descriptions/add_systems/system_graph.hpp"
#include "neutron/detail/ecs/compile-time/descriptions/add_systems/system_spec.hpp"
#include "neutron/detail/ecs/compile-time/descriptor.hpp"
#include "neutron/detail/utility/macros.hpp"

namespace neutron {

template <stage Stage, system_spec... Specs>
struct _add_systems_t;

template <
    stage Stage1, stage Stage2, system_spec... Specs1, system_spec... Specs2>
constexpr bool _has_same_template<
    _add_systems_t<Stage1, Specs1...>, _add_systems_t<Stage2, Specs2...>> =
    Stage1 == Stage2;

// Uniqueness, references and loops are checked by `internal::task_plan`,
// i.e. once the stage is consumed, because a single fragment may legitimately
// depend on systems that another fragment adds.
template <stage Stage, system_spec... Specs>
class _add_systems_t : public description_tag {
public:
    using spec_list = value_list<Specs...>;

    static_assert(
        systems_are_unique<Specs...>(),
        "a system was added more than once to the same stage");

    static_assert(
        system_graph<_add_systems_t>::acyclic,
        ATOM_LITERAL(
            "there is a dependency loop. please check the use of 'before' and 'after'"));

    template <typename Desc>
    consteval auto operator()(Desc) const noexcept {
        static_assert(
            Stage != stage::events || requires { Desc::enabled_events; },
            "events should be enabled before adding events systems");

        static_assert(
            Stage != stage::render || requires { Desc::enabled_render; },
            "render should be enabled before adding render systems");

        return cat_or_insert_t<Desc, _add_systems_t>();
    }
};

ATOM_EXPORT template <stage Stage, system_spec... Specs>
inline constexpr _add_systems_t<Stage, Specs...> add_systems;

} // namespace neutron
