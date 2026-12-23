#pragma once
#include "require.hpp"

#define TEST_CASE(name, entry) extern "C++" int entry();
#include "test_cases.inc"
#undef TEST_CASE

namespace neutron_test {

struct test_case {
    std::string_view name;
    int (*invoke)();
};

inline constexpr test_case cases[] = {
#define TEST_CASE(name, entry) { name, entry },
#include "test_cases.inc"
#undef TEST_CASE
};

} // namespace neutron_test
