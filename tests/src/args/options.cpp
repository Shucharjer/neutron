#ifdef ATOM_USES_MODULES
import std;
import neutron;
#else
    #include <array>
    #include <cstdint>
    #include <limits>
    #include <sstream>
    #include <string_view>
    #include <neutron/args.hpp>
#endif
#include "require.hpp"

namespace {

using number = neutron::option<"-", "n", std::int64_t>;
using size   = neutron::option<"--", "size", std::uint64_t>;
using name   = neutron::option<"--", "name", std::string_view>;
using help   = neutron::option<"--", "help", bool>;
using args   = neutron::options<number, size, name, help>;

template <typename... Opts>
concept valid_options = requires { typename neutron::options<Opts...>; };

static_assert(number::option_name == "n");
static_assert(name::option_prefix == "--");
static_assert(!valid_options<int>);
static_assert(!valid_options<number, number>);
static_assert(!valid_options<size, neutron::option<"--", "size", int>>);
static_assert(!valid_options<size, neutron::option<"-", "-size", int>>);

void test_parse() {
    args parsed;
    const std::array input{ "app",    "-n",    "-7",         "--size=42",
                            "--name", "first", "--name=a=b", "--help",
                            "--",     "-n" };
    require(parsed.parse(input.size(), input.data()));
    require(parsed.get<number>().value == -7);
    require(parsed.get<size>().value == 42);
    require(parsed.get<name>().value == "a=b");
    require(parsed.get<name>().count == 2);
    require(parsed.get<help>().value);
    require_or_return(parsed.remaining.size() == 1, );
    require(std::string_view(parsed.remaining.front()) == "-n");

    require(parsed.parse(1, input.data()));
    require(parsed.get<name>().count == 0);
    require(parsed.get<number>().value == 0);
    require_false(parsed.get<help>().value);
    require(parsed.remaining.empty());
}

void test_invalid_options() {
    args parsed;
    const std::array valid{ "app", "-n=9" };
    require(parsed.parse(valid.size(), valid.data()));
    const auto check_error = [&](const char* token, std::string_view expected) {
        std::ostringstream errors;
        const std::array input{ "app", "-n=3", token };
        require_false(parsed.parse(input.size(), input.data(), errors));
        require(errors.str() == expected);
        require(parsed.get<number>().value == 9);
    };
    check_error("--unknown", "argv[2] '--unknown': unknown option\n");
    check_error("--name", "argv[2] '--name': missing value\n");
    check_error("--size=-1", "argv[2] '--size': invalid integer '-1'\n");
    check_error("--help=1", "argv[2] '--help': flag takes no value\n");
    check_error(
        "--size=18446744073709551616",
        "argv[2] '--size': integer out of range '18446744073709551616'\n");
    check_error("-n=1x", "argv[2] '-n': invalid integer '1x'\n");
    check_error("-n=", "argv[2] '-n': missing value\n");

    std::ostringstream errors;
    const std::array missing{ "app", "--name", "--help" };
    require_false(parsed.parse(missing.size(), missing.data(), errors));
    require(errors.str() == "argv[1] '--name': missing value\n");
    errors.str({});
    const std::array invalid{ "app", "--size", "bad" };
    require_false(parsed.parse(invalid.size(), invalid.data(), errors));
    require(errors.str() == "argv[1] '--size': invalid integer 'bad'\n");
    errors.str({});
    require_false(parsed.parse(1, nullptr, errors));
    require(errors.str() == "Invalid argument list\n");
    errors.str({});
    require(parsed.parse(0, nullptr, errors));
    require(errors.str().empty());
}

void test_limits_and_usage() {
    args parsed;
    const std::array input{ "app",
                            "-n=-9223372036854775808",
                            "--size=18446744073709551615",
                            "--name=",
                            "--help",
                            "--help" };
    require(parsed.parse(input.size(), input.data()));
    require(
        parsed.get<number>().value ==
        (std::numeric_limits<std::int64_t>::min)());
    require(
        parsed.get<size>().value ==
        (std::numeric_limits<std::uint64_t>::max)());
    require(parsed.get<name>().value.empty());
    require(parsed.get<name>().count == 1);
    require(parsed.get<help>().count == 2);

    std::ostringstream output;
    args::print_usage("app", output);
    require(
        output.str() == "Usage: app [-n <value>] [--size <value>] "
                        "[--name <value>] [--help]\n");
}

} // namespace

extern "C++" int test_args_options() {
    test_parse();
    test_invalid_options();
    test_limits_and_usage();
    return neutron_test::result();
}
