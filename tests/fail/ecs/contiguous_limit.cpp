// expect: contiguous_limit must be zero or a power of two
#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <neutecs/ecs.hpp>
#endif

struct invalid_limit {
    using component_concept = neutecs::component_tag;
    int value;
};

template <>
struct neutecs::contiguous_limit<invalid_limit> {
    static constexpr auto value = 3;
};

int main() {
    neutecs::archetype<> arche{ neutecs::spread_type<invalid_limit> };
}
