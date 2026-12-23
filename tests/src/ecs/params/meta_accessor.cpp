#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <neutron/ecs.hpp>
#endif
#include "require.hpp"

struct position {
    using component_concept = neutron::component_tag;
    float x, y, z;
};

using namespace neutron;

int updates = 0;

void check_metadata(meta_accessor accessor, query<with<const position>>) {
    ++updates;
    constexpr auto info = typeinfo::make<position>();
    require(accessor.end() - accessor.begin() == 1);
    require(accessor.find(info.name()) == accessor.begin());
    require(accessor.find(info.hash()) == accessor.begin());
}

extern "C++" int test_ecs_params_meta_accessor() {
    constexpr auto desc = world_desc | enable_events |
                          add_systems<stage::update, &check_metadata>;
    execution::inline_scheduler sch;
    struct dummy_t {
        bool poll_events() { return false; }
        bool is_running() { return updates == 0; }
        void render_begin() {}
        void render_end() {}
    } dummy;
    require(make_runtime<desc>(sch, &dummy).run() == 0);
    require(updates == 1);
    return neutron_test::result();
}
