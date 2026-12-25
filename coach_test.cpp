#include "../src/Coach.hpp"
#include <cstdio>
using namespace afw;
int main() {
    Habit good, late;
    for (int i = 0; i < 50; ++i) { good.add(i % 2 ? 0.5 : -0.5); late.add(i % 2 ? 3.0 : 2.0); }
    double a = good.chance(1, 1), b = late.chance(1, 1), c = good.chance(4, 4);
    std::printf("centrado=%.3f tarde=%.3f ancha=%.3f aim=%.1f\n", a, b, c, aim(0, 3));
    return !(a > 0.98 && b < 0.05 && c > a - 1e-9 && aim(0, 3) == 1.5 && std::abs(late.mean() - 2.5) < 1e-9);
}
