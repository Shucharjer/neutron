// With modules, an implementation unit of neutron that imports std, see
// `internal_tests`.
#ifndef ATOM_USES_MODULES
    #include <array>
    #include <concepts>
    #include <functional>
    #include <string_view>
    #include <tuple>
    #include <utility>
    #include <neutron/concepts.hpp>
    #include <neutron/metafn.hpp>
    #include <neutron/reflection.hpp>
#endif
#include "require.hpp"

using namespace neutron;

extern "C++" int test_reflection_hash() {
    // name_of yields the spelled type name; hash_of hashes that name.
    {
        static_assert(name_of<int>() == "int");
        static_assert(name_of<char>() == "char");
        static_assert(name_of<double>() == "double");
        static_assert(
            name_of<std::tuple<int, char>>() == "std::tuple<int, char>");
        static_assert(hash_of<int>() == internal::hash("int"));
        static_assert(hash_of<char>() == internal::hash("char"));
        static_assert(hash_of<int>() != hash_of<char>());
    }

    // hash_list_t sorts by hash, so the input order does not matter.
    {
        static_assert(
            same<
                hash_list_t<type_list<char, int>>,
                hash_list_t<type_list<int, char>>>,
            "types sorted by hash should have same result");

        static_assert(
            same<
                hash_list_t<type_list<char, int, double>>,
                hash_list_t<type_list<char, double, int>>,
                hash_list_t<type_list<int, char, double>>,
                hash_list_t<type_list<int, double, char>>,
                hash_list_t<type_list<double, char, int>>,
                hash_list_t<type_list<double, int, char>>>,
            "types sorted by hash should have same result");
    }

    // hash_sequence_t gives each input type's position in the sorted list.
    {
        using list_t = hash_list_t<type_list<char, int>>;
        static_assert(same<list_t, type_list<int, char>>);
        static_assert(same<
                      hash_sequence_t<type_list<char, int>>,
                      std::index_sequence<1, 0>>);
        static_assert(hash_sequence<type_list<char, int>>::find<char>() == 1);
        static_assert(hash_sequence<type_list<char, int>>::find<int>() == 0);
        static_assert(hash_sequence<type_list<char, int>>::find<float>() == 0);
    }

    {
        using empty = type_list<>;
        static_assert(same<hash_list_t<empty>, empty>);
        static_assert(same<hash_value_t<empty>, value_list<>>);
        static_assert(same<hash_sequence_t<empty>, std::index_sequence<>>);
        static_assert(make_hash_array<empty>().empty());
        static_assert(
            same<hash_sequence_t<type_list<int>>, std::index_sequence<0>>);
    }

    {
        constexpr auto rank = [](std::string_view name) -> hash_t {
            if (name == "int") {
                return 3;
            }
            return name == "char" ? 1 : 2;
        };
        using input = std::tuple<int, char, double>;
        static_assert(
            same<hash_list_t<input, rank>, std::tuple<char, double, int>>);
        static_assert(same<
                      hash_value_t<input, rank>,
                      value_list<hash_t{ 1 }, hash_t{ 2 }, hash_t{ 3 }>>);
        static_assert(
            same<hash_sequence_t<input, rank>, std::index_sequence<2, 0, 1>>);
        constexpr std::array<hash_t, 3> descending{ 3, 2, 1 };
        static_assert(same<
                      hash_list_t<input, rank, std::less<>>,
                      hash_list_t<input, rank>>);
        static_assert(same<
                      hash_list_t<input, rank, std::greater<>>,
                      std::tuple<int, double, char>>);
        static_assert(same<
                      hash_sequence_t<input, rank, std::greater<>>,
                      std::index_sequence<0, 2, 1>>);
        static_assert(same<
                      hash_value_t<input, rank, std::greater<>>,
                      value_list<hash_t{ 3 }, hash_t{ 2 }, hash_t{ 1 }>>);
        static_assert(
            make_hash_array<input, rank, std::greater<>>() == descending);
        static_assert(
            make_array_hash<input, rank, std::greater<>>() ==
            hash_combine(descending));
        using even_first = decltype([](hash_t left, hash_t right) {
            return (left % 2) < (right % 2);
        });
        static_assert(same<
                      hash_list_t<input, rank, even_first>,
                      std::tuple<double, int, char>>);
        static_assert(same<
                      hash_sequence_t<input, rank, even_first>,
                      std::index_sequence<1, 2, 0>>);
        static_assert(
            same<
                hash_list_t<type_list<char, int>, rank, std::greater<hash_t>>,
                type_list<int, char>>);
        constexpr auto collision = [](std::string_view) -> hash_t {
            return 0;
        };
        static_assert(
            same<hash_list_t<input, collision>, std::tuple<int, double, char>>);
    }

    return neutron_test::result();
}
