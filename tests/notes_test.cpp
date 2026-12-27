#include "../src/Notes.hpp"
#include <iostream>
using namespace afw;
int main() {
    auto a = sampleNote({5.25, 5.25, 4.25, 4.25});
    auto b = splitNote({0, 1, 2, 5, 6}, 1);
    std::cout << a << "\n" << b << "\n";
    auto e = extraNotes({{5, 2, 2}, {1, 0, 0}, {1, 0, 0}, {1, 0, 0}, {8, 8, 0}, {3, 2, 0}});
    for (auto const& x : e) std::cout << "[" << x << "]";
    if (e[1].find("Tightest") == std::string::npos || e[4].find("Buffer") == std::string::npos || e[5] != "No room to be late") return 1;
    return !(a.find("(4.25) 50% of the time") != std::string::npos && b.find("(3) and (2)") != std::string::npos &&
        b.find("separated by 2 frames") != std::string::npos && sampleNote({2, 2, 2}).empty() && splitNote({1, 2}, 1).empty());
}
