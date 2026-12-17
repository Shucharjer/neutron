// expect: contiguous_limit must be zero or a power of two
#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <neutron/ecs.hpp>
#endif

struct invalid_limit {
    using component_concept = neutron::component_tag;
    int value;
};

template <>
struct neutron::contiguous_limit<invalid_limit> {
    static constexpr auto value = 3;
};

int main() {
    neutron::archetype<> arche{ neutron::spread_type<invalid_limit> };
}
