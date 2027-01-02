#include <cstddef>
#include <iostream>
#include <stdexcept>
#include <string>
#include <neutecs/print.hpp>
#include <neutecs/string.hpp>

template <typename T>
struct throw_allocator {
    using value_type      = T;
    using size_type       = std::size_t;
    using pointer         = T*;
    using difference_type = std::ptrdiff_t;
    pointer allocate(std::size_t n) {
        throw std::logic_error("should not allocate");
    }
    void deallocate(pointer, std::size_t) const noexcept {}
};

int main() {

    {
        using alloc_t  = throw_allocator<char>;
        using traits_t = std::char_traits<char>;
        using sstring =
            neutecs::basic_short_string<16, char, traits_t, alloc_t>;
        sstring ss = "short string";

        neutecs::println("{}", ss);
        try {
            sstring ls = "this is a long string exceeds 16 bytes";
        } catch (...) {
            neutecs::println("through as expect");
        }

        neutecs::short_string<16> ls = "stores a long string exceeds 16 bytes";
        neutecs::println("{}", ls);
    }

    return 0;
}
