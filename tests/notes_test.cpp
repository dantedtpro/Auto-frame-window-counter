#include "../src/Notes.hpp"
#include <iostream>
using namespace afw;
int main() {
    auto a = sampleNote({5.25, 5.25, 4.25, 4.25});
    auto b = splitNote({0, 1, 2, 5, 6}, 1);
    std::cout << a << "\n" << b << "\n";
    for (auto const& v : std::vector<std::vector<double>>{{2, 2, 2, 5, 2}, {1, 2, 3, 4, 5}, {1, 3, 5, 3, 1}, {1, 3, 1, 3, 1}, {1, 3, 2, 4, 1}})
        std::cout << sampleNote(v, 3) << "\n--\n";
    if (sampleNote({2, 2, 2, 5, 2}).find("can also be") == std::string::npos) return 1;
    return !(a.find("Falls after") != std::string::npos && b.find("(3) and (2)") != std::string::npos &&
        b.find("separated by 2 frames") != std::string::npos && sampleNote({2, 2, 2}).empty() && splitNote({1, 2}, 1).empty());
}
