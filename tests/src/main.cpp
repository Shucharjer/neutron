#ifdef _WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#else
    #include <unistd.h>
#endif
#include <neutecs/macros.hpp>
#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <cstddef>
    #include <exception>
    #include <iostream>
    #include <string_view>
    #include <neutecs/args.hpp>
#endif
#include "test.hpp"

namespace {

bool enable_terminal() {
#ifdef _WIN32
    const auto output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode{};
    return GetConsoleMode(output, &mode) &&
           SetConsoleMode(output, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
#else
    return ::isatty(STDOUT_FILENO) != 0;
#endif
}

const bool terminal = enable_terminal();
std::string_view current_test;

} // namespace

void neutecs_test::record_failure() {
    if (failures.fetch_add(1, std::memory_order_relaxed) == 0) {
        std::cout << (terminal ? "\r\033[K[ RUN \033[31mFAILED\033[0m ] "
                               : "[ RUN FAILED ] ")
                  << current_test << '\n' << std::flush;
    }
}

void neutecs_test::report_failure(
    bool expected, const char* expression, const std::source_location& loc) {
    record_failure();
    std::cerr << loc.file_name() << ':' << loc.line() << ": in "
              << loc.function_name() << "\n  "
              << (expected ? "require" : "require_false") << '(' << expression
              << ") failed\n";
}

int main(int argc, char** argv) {
    using filter    = neutecs::option<"--", "filter", std::string_view>;
    using help      = neutecs::option<"--", "help", bool>;
    using arguments = neutecs::options<filter, help>;
    arguments args;
    if (!args.parse(argc, argv) || !args.remaining.empty()) {
        arguments::print_usage(argv[0], std::cerr);
        return 2;
    }
    if (args.get<help>().value) {
        arguments::print_usage(argv[0]);
        return 0;
    }

    std::size_t total  = 0;
    std::size_t passed = 0;
    for (const auto& test : neutecs_test::cases) {
        if (test.name.find(args.get<filter>().value) ==
            std::string_view::npos) {
            continue;
        }
        ++total;
        current_test = test.name;
        std::cout << "[ RUN        ] " << test.name
                  << (terminal ? "" : "\n") << std::flush;
        neutecs_test::failures.store(0, std::memory_order_relaxed);
        ATOM_TRY {
            if (test.invoke() != 0 && neutecs_test::result() == 0) {
                neutecs_test::record_failure();
            }
        }
#if ATOM_ENABLE_EXCEPTIONS
        ATOM_CATCH(const std::exception& error) {
            neutecs_test::record_failure();
            std::cerr << error.what() << '\n';
        }
#endif
        ATOM_CATCH(...) {
            neutecs_test::record_failure();
            std::cerr << "Unknown exception\n";
        }
        if (neutecs_test::result() == 0) {
            ++passed;
            std::cout << (terminal ? "\r\033[K[ RUN \033[32mPASSED\033[0m ] "
                                   : "[ RUN PASSED ] ")
                      << test.name << '\n';
        }
    }
    std::cout << passed << '/' << total << " test cases passed\n";
    return total != 0 && passed == total ? 0 : 1;
}
