#include "../src/Precision.hpp"
#include <cstdio>
using namespace afw;
int main() {
    std::vector<Timing> one{{10, 1}}, wide{{10, 4}}, two{{10, 1}, {20, 1}};
    double a = precision(one), b = precision(wide), c = precision(two);
    double err = std::abs(expectedTime(one, a, {}) - 86400);
    std::printf("L1=%.3f L4=%.3f L2=%.3f err=%g\n", a, b, c, err);
    return !(a > b && c > a && std::abs(a / b - 4) < 1e-3 && err < 1e-3);
}
