// expect: systems_of_worlds_in_different_run_envs_access_the_same_global
// The frame loops of a runtime are not synchronized: `update` of one world
// writes a global that `render` of another world reads.
#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <cstddef>
    #include <memory>
    #include <neutron/ecs.hpp>
#endif

using namespace neutron;

void write_flag(global<int&>) {}
void read_flag(global<const int>) {}

constexpr auto writer = world_desc | add_systems<stage::update, &write_flag>;
constexpr auto reader = world_desc | enable_render |
                        add_systems<stage::render, &read_flag> |
                        execute<individual>;

struct provider {
    static auto get_scheduler() noexcept {
        return execution::inline_scheduler{};
    }
};

struct payload {
    static bool poll_events() noexcept { return false; }
    static bool is_running() noexcept { return false; }
    static void render_begin() noexcept {}
    static void render_end() noexcept {}
};

int main() {
    provider sp;
    payload hooks;
    auto rt = make_runtime<writer, reader>(sp, &hooks);
    static_cast<void>(rt);
}
