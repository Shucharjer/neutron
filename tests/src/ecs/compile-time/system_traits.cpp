#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <concepts>
    #include <memory_resource>
    #include <type_traits>
    #include <neutron/ecs.hpp>
#endif
#include "require.hpp"

using namespace neutron;

constexpr int fixed_rate                       = 60;
constexpr int extension_rate                   = 30;
constexpr std::size_t custom_requirement_count = 5;

struct position {
    using component_concept = component_tag;
    int value               = 0;
};
struct marker {
    using component_concept = component_tag;
};
struct score {
    using resource_concept = resource_tag;
    int value              = 0;
};
struct custom_param {};
struct unknown_param {};
struct malformed_param {};
struct custom_rate {};
struct custom_requirement {};

namespace neutron {
template <>
struct param_spec<custom_param> :
    param_spec_base<
        false,
        data_access<access_domain::resource, request_accessibility<score&>>> {};
template <>
struct param_spec<malformed_param> {
    using accesses                     = type_list<int>;
    static constexpr bool exclusive    = false;
    static constexpr bool command_list = false;
};
template <>
inline constexpr bool as_system_requirement<custom_rate> = true;
template <>
inline constexpr bool as_system_requirement<custom_requirement> = true;
template <>
struct system_requirement_traits<custom_rate> {
    static constexpr int tick_rate = extension_rate;
};
} // namespace neutron

void empty_system() noexcept {}
void read_system(query<with<const position&>>, res<score>, global<const int&>) {
}
void write_system(custom_param, const commands&, pmr::command_list) noexcept {}
void local_system(local<int>, stop_request) {}
void unknown_system(unknown_param) {}
void malformed_system(malformed_param) {}

using empty_traits = system_traits<decltype(system_spec{ &empty_system })>;
static_assert(std::same_as<empty_traits::arg_list, type_list<>>);
static_assert(empty_traits::count == 0 && !empty_traits::exclusive);
static_assert(empty_traits::tick_rate == 0 && !empty_traits::individual);
static_assert(empty_traits::parallelism == 1);
static_assert(!empty_traits::use_commands && !empty_traits::use_command_list);

using read_spec =
    decltype(system_spec{ &read_system, tick_rate<fixed_rate>, individual });
using read_traits = system_traits<const read_spec&>;
static_assert(std::same_as<read_spec::arg_list, read_traits::arg_list>);
static_assert(read_traits::count == 3 && !read_traits::exclusive);
static_assert(read_traits::tick_rate == fixed_rate && read_traits::individual);
static_assert(
    type_list_element_t<0, read_traits::accesses>::domain ==
    access_domain::component);
static_assert(
    type_list_element_t<1, read_traits::accesses>::domain ==
    access_domain::resource);
static_assert(
    type_list_element_t<2, read_traits::accesses>::domain ==
    access_domain::global);
static_assert(
    type_list_element_t<0, read_traits::accesses>::ability ==
    accessibility::read);
static_assert(
    type_list_element_t<1, read_traits::accesses>::ability ==
    accessibility::read);
static_assert(
    type_list_element_t<2, read_traits::accesses>::ability ==
    accessibility::read);

using write_traits = system_traits<decltype(system_spec{ &write_system })>;
static_assert(write_traits::exclusive && write_traits::use_commands);
static_assert(write_traits::use_command_list && write_traits::count == 1);
static_assert(
    type_list_element_t<0, write_traits::accesses>::ability ==
    accessibility::write);
using local_traits = system_traits<decltype(system_spec{ &local_system })>;
static_assert(!local_traits::exclusive && local_traits::count == 0);
static_assert(
    system_traits<decltype(system_spec{ &unknown_system })>::exclusive);

using custom_traits = system_traits<decltype(system_spec{
    &empty_system, custom_rate{}, custom_requirement{}, before<&read_system>,
    after<&write_system>, before<&local_system> })>;
static_assert(custom_traits::tick_rate == extension_rate);
static_assert(
    type_list_size_v<custom_traits::require_list> == custom_requirement_count);
using parallel_traits = system_traits<decltype(system_spec{
    &empty_system, invoke_parallel<4>, dynamic_tick_rate })>;
static_assert(parallel_traits::parallelism == 4);
static_assert(parallel_traits::tick_rate == -1);
static_assert(
    system_traits<decltype(system_spec{
        &empty_system, invoke_parallel<> })>::parallelism == 0);

template <typename T>
concept has_system_traits = requires { typename system_traits<T>; };
static_assert(!has_system_traits<int>);
static_assert(!has_system_traits<decltype(&empty_system)>);
static_assert(!has_system_traits<decltype(system_spec{ &malformed_system })>);

using bundled_query = query<with<bundle<position&, marker>>>;
static_assert(
    std::same_as<bundled_query::component_list, type_list<position&, marker>>);
static_assert(
    std::same_as<bundled_query::nempty_comp_list, type_list<position&>>);
static_assert(
    std::same_as<bundled_query::rnempty_comp_list, type_list<position>>);
static_assert(std::same_as<bundled_query::slice_t, query_slice<position&>>);
static_assert(std::same_as<
              bundled_query::component_list,
              bundled_query::manual_querior_type::component_list>);
static_assert(std::same_as<
              bundled_query::component_list,
              bundled_query::cached_querior_type::component_list>);

extern "C++" int test_ecs_compile_time_system_traits() { return neutron_test::result(); }
