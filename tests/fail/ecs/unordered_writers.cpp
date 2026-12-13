// expect: systems_that_may_run_at_the_same_time_access_the_same_data
// Two systems of a stage write the same resource without being ordered.
#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <cstddef>
    #include <memory>
    #include <neutron/ecs.hpp>
#endif

using namespace neutron;

struct score {
    using resource_concept = resource_tag;
    int value              = 0;
};

void first(res<score&>) {}
void second(res<score&>) {}

constexpr auto desc = world_desc | add_systems<stage::update, &first, &second>;

int main() {
    run_envs_for<std::allocator<std::byte>, desc> envs;
    static_cast<void>(envs);
}
