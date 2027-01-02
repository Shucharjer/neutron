// A vector that keeps its first few elements inline, avoiding heap allocation.
#include <neutecs/print.hpp>
#include <neutecs/small_vector.hpp>

int main() {
    neutecs::small_vector<int, 4> numbers{ 1, 2, 3 };
    neutecs::println("capacity: {}", numbers.capacity()); // inline storage

    // Growing past the inline capacity moves the elements to the heap.
    numbers.push_back(4);
    numbers.push_back(5);
    neutecs::println("capacity: {}", numbers.capacity());

    for (const int value : numbers) {
        neutecs::print("{} ", value);
    }
    neutecs::println("");
}
