#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <type_traits>
    #include <neutron/ecs.hpp>
    #include <neutron/execution.hpp>
#endif
#include "require.hpp"

using namespace neutron;

// Not in the global namespace, where `shutdown` clashes with the winsock
// function declared by <windows.h>.
namespace {
using enum stage;
} // namespace

// A system parameter built from the world.
static_assert(std::is_nothrow_copy_constructible_v<stop_request>);

bool requested_before = true;
bool requested_after  = false;
void ask_to_stop(stop_request stop) {
    requested_before = stop.stop_requested();
    stop.request_stop();
}
void look(stop_request stop) { requested_after = stop.stop_requested(); }

void test_a_world_on_its_own_keeps_the_request() {
    constexpr auto desc = world_desc | add_systems<update, &ask_to_stop> |
                          add_systems<postupdate, &look>;
    auto world     = make_world<desc>();
    auto scheduler = execution::inline_scheduler{};

    this_thread::sync_wait(world.run<update>(scheduler, {}));
    this_thread::sync_wait(world.run<postupdate>(scheduler, {}));

    require_false(requested_before);
    require(requested_after);
}

void test_systems_may_share_it_unordered() {
    // Thread-safe: not a conflict.
    constexpr auto desc = world_desc | add_systems<update, &ask_to_stop, &look>;
    auto world          = make_world<desc>();

    require(
        this_thread::sync_wait(
            world.run<update>(execution::inline_scheduler{}, {})));
}

int main() {
    test_a_world_on_its_own_keeps_the_request();
    test_systems_may_share_it_unordered();
    return neutron_test::result();
}
