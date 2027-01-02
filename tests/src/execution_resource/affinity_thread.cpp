#ifdef ATOM_USES_MODULES
import std;
import neutecs;
#else
    #include <cstdint>
    #include <cstdlib>
    #include <ctime>
    #include <thread>
    #include <neutecs/execution.hpp>
    #include <neutecs/execution_resource.hpp>
#endif
#include "require.hpp"

using namespace neutecs;
using namespace neutecs::execution;
using namespace neutecs::this_thread;

namespace {

void test_sender_completes_on_thread_pinned_to_last_cpu() {
    auto concurrency = std::thread::hardware_concurrency();
    if (concurrency == 0) {
        concurrency = 1;
    }

    affinity_thread thread(concurrency - 1);
    scheduler auto sch = thread.get_scheduler();
    auto sndr = just(1024ULL) // run for a while, check cpu use percentage
                | continues_on(sch) | then([](std::uint64_t val) {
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

    auto result = sync_wait(std::move(sndr));

    require(result.has_value());
}

} // namespace

extern "C++" int test_execution_resources_affinity_thread() {
    test_sender_completes_on_thread_pinned_to_last_cpu();
    return neutecs_test::result();
}
