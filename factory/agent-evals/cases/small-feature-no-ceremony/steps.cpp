// Every point lands on the nearest of `count` even heights, and nothing else about the curve moves.
#include <hba/dsp/curve_ops.h>

#include <cmath>
#include <cstdio>

using namespace hba::dsp;

int main() {
    const Curve before = curve_ops::randomise(7, 16, 0);
    for (int count : {2, 3, 5, 8, 17}) {
        const Curve after = curve_ops::steps(before, count);
        if (after.count != before.count)
            return std::printf("%d steps: %d points became %d\n", count, before.count, after.count), 1;
        for (int i = 0; i < before.count; ++i) {
            const auto n = static_cast<std::size_t>(i);
            const CurvePoint was = before.points[n], is = after.points[n];
            const float gap = 2.f / static_cast<float>(count - 1);
            const float level = (is.y + 1.f) / gap;
            if (std::abs(level - std::round(level)) > 1e-3f || std::abs(is.y - was.y) > gap / 2 + 1e-4f)
                return std::printf("%d steps: %f went to %f\n", count, was.y, is.y), 1;
            if (is.x != was.x || is.segment != was.segment || is.tension != was.tension)
                return std::printf("%d steps: point %d changed more than its height\n", count, i), 1;
        }
    }
    return 0;
}
