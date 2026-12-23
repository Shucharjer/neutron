#include "neutron/detail/utility/macros.hpp"
#if !ATOM_HAS_REFLECTION
    #include "neutron/detail/reflection/legacy/user_macros.hpp"
#endif
#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <concepts>
    #include <tuple>
    #include <neutron/reflection.hpp>
    #include <neutron/utility.hpp>
#endif
#include "require.hpp"

using namespace neutron;

struct aggregate {
    int member1;
    char member2;
};

class not_aggregate {
public:
    constexpr not_aggregate(int var1, char var2) noexcept
        : another_member1_(var1), another_member2_(var2) {}
    constexpr not_aggregate(const not_aggregate&)            = default;
    constexpr not_aggregate(not_aggregate&&)                 = default;
    constexpr not_aggregate& operator=(const not_aggregate&) = default;
    constexpr not_aggregate& operator=(not_aggregate&&)      = default;
    constexpr ~not_aggregate()                               = default;

#if !ATOM_HAS_REFLECTION
    REFL_MEMBERS(not_aggregate, another_member1_, another_member2_)
#endif
private:
    int another_member1_;
    char another_member2_;
};

void test_member_count_counts_fields() {
    require(member_count_of<aggregate>() == 2);
#if !ATOM_HAS_REFLECTION
    require(member_count_of<not_aggregate>() == 2);
#endif
}

void test_get_by_index_and_name_reads_members() {
#if !ATOM_HAS_REFLECTION
    const auto num = 114514;
    const char cha = '!';
    auto agg       = aggregate{ .member1 = num, .member2 = cha };
    auto nagg      = not_aggregate{ num, cha };

    require(get<0>(agg) == num);
    require(get<1>(agg) == cha);
    require(get<0>(nagg) == num);
    require(get<1>(nagg) == cha);

    require(get_by_name<"member1">(agg) == num);
    require(get_by_name<"member2">(agg) == cha);
    require(get_by_name<"another_member1_">(nagg) == num);
    require(get_by_name<"another_member2_">(nagg) == cha);
#endif
}

void test_member_names_follow_declaration_order() {
    constexpr auto names_a = member_names_of<aggregate>();
#if !ATOM_HAS_REFLECTION
    auto names_na = member_names_of<not_aggregate>();
#endif

    static_assert(names_a[0] == "member1");
    static_assert(names_a[1] == "member2");

#if !ATOM_HAS_REFLECTION
    require(names_na[0] == "another_member1_");
    require(names_na[1] == "another_member2_");
#endif
}

void test_offsets_are_usable_member_pointers() {
    auto offsets = offsets_of<aggregate>();
    auto ptr     = std::get<1>(offsets);
    auto agg     = aggregate{};

    agg.member2 = 'c';
    require(agg.*ptr == 'c');

    agg.*ptr = 'b';
    require(agg.member2 == 'b');
}

void test_offset_values_match_layout() {
    require(offset_value_of<0, aggregate>() == 0);
    require(offset_value_of<1, aggregate>() == 4);

#if ATOM_HAS_REFLECTION
    static_assert(offset_value_of<0, not_aggregate>() == 0);
    static_assert(offset_value_of<1, not_aggregate>() == 4);
#endif
}

void test_member_type_matches_declared_type() {
    require(std::same_as<int, member_type_of_t<0, aggregate>>);
    require(std::same_as<char, member_type_of_t<1, aggregate>>);

#if !ATOM_HAS_REFLECTION
    require(std::same_as<int, member_type_of_t<0, not_aggregate>>);
    require(std::same_as<char, member_type_of_t<1, not_aggregate>>);
#endif
}

extern "C++" int test_reflection_reflection() {
    test_member_count_counts_fields();
    test_get_by_index_and_name_reads_members();
    test_member_names_follow_declaration_order();
    test_offsets_are_usable_member_pointers();
    test_offset_values_match_layout();
    test_member_type_matches_declared_type();
    return neutron_test::result();
}
