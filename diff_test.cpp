#include "../src/Diff.hpp"
using namespace afw;
int main() {
    std::vector<Obj> a{{1, 10, 1}, {2, 500, 8}}, b{{1, 10, 1}, {3, 400, 8}};
    auto c = diff(a, b);
    return !(c.any && c.x == 400 && !diff(a, a).any && fpsChance(2, 60) == 0.5 && fpsChance(5, 60) == 1);
}
