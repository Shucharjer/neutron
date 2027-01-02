// A std::pair-like type whose empty members take no storage.
#include <functional>
#include <neutecs/print.hpp>
#include <neutecs/utility.hpp>

/// A limit together with its (stateless) comparator.
using threshold = neutecs::compressed_pair<std::less<>, int>;

static_assert(sizeof(threshold) == sizeof(int));

int main() {
    threshold limit{ std::less<>{}, 10 };
    limit.second() += 5;

    for (const int value : { 3, 20 }) {
        const bool below = limit.first()(value, limit.second());
        neutecs::println("{} < {}: {}", value, limit.second(), below);
    }
}
