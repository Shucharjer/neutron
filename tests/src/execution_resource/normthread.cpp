#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <cstdint>
    #include <cstdlib>
    #include <ctime>
    #include <neutecs/execution.hpp>
    #include <neutecs/execution_resource.hpp>
#endif
#include "require.hpp"

using namespace neutecs;
using namespace neutecs::execution;

namespace {

void test_sender_completes_on_normthread() {
    normthread thread;
    scheduler auto sch = thread.get_scheduler();
    auto sndr = just(1024ULL) | continues_on(sch) | then([](std::uint64_t val) {
                    std::uint64_t num{};
                    std::srand(std::time(nullptr));
                    for (auto i = 0; i < val; ++i) {
                        for (auto j = 0; j < val; ++j) {
                            if ((j & 0x1) == 0) {
                                num += std::rand();
                            } else {
                                num -= j;
                            }
                        }
                    }
                    return num;
                });

    auto result = this_thread::sync_wait(std::move(sndr));

    require(result.has_value());
}

} // namespace

extern "C++" int test_execution_resources_normthread() {
    test_sender_completes_on_normthread();
    return neutecs_test::result();
}
