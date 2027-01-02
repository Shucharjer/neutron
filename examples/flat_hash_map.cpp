// An open-addressing hash map with a std::unordered_map-like interface.
#include <string>
#include <neutecs/flat_hash_map.hpp>
#include <neutecs/print.hpp>

int main() {
    neutecs::flat_hash_map<std::string, int> ages{
        { "alice", 30 },
        {   "bob", 25 }
    };
    ages["carol"] = 41;
    ages.erase("bob");

    if (auto iter = ages.find("alice"); iter != ages.end()) {
        neutecs::println("alice: {}", iter->second);
    }
    neutecs::println("has bob: {}", ages.count("bob") != 0);

    for (const auto& [name, age] : ages) {
        neutecs::println("{} is {}", name, age);
    }
}
