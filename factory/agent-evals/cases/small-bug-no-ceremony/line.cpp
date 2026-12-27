// Draws a line over each pair of neighbours on a full curve, and says what went wrong with the first bad one.
#include <hba/dsp/curve_ops.h>

#include <cmath>
#include <cstdio>

using namespace hba::dsp;

int main() {
    Curve full = curve_ops::randomise(42, 32, 0);
    if (!curve_ops::repeat(full, 2) || full.count != kMaxCurvePoints)
        return std::puts("the curve is not full"), 2;
    for (int from = 1; from < 60; ++from) {
        Curve c = full;
        const float a = static_cast<float>(from) / 64.f, b = static_cast<float>(from + 1) / 64.f;
        if (!curve_ops::drawLine(c, a, -0.5f, b, 0.5f))
            return std::printf("a line over points %d and %d is refused\n", from, from + 1), 1;
        if (std::abs(evaluate(c, a) + 0.5f) > 1e-4f || std::abs(evaluate(c, (a + b) / 2)) > 1e-3f)
            return std::printf("no line between points %d and %d\n", from, from + 1), 1;
        const double after = (from + 2.5) / 64.0;
        if (std::abs(evaluate(c, after) - evaluate(full, after)) > 1e-4f)
            return std::printf("the shape after point %d moved\n", from + 1), 1;
    }
    return 0;
}
