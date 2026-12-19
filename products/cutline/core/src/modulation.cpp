// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cl/modulation.h"

namespace cl {

std::optional<ModSource> findModSource(std::string_view name) {
    for (std::size_t i = 1; i < kModSources.size(); ++i)
        if (kModSources[i].name == name)
            return static_cast<ModSource>(i);
    return std::nullopt;
}

MotionCurves defaultMotionCurves() {
    using hba::dsp::Segment;
    MotionCurves curves;
    // Motion 1: a rise that breathes back once in the bar; Motion 2: a triangle.
    curves[0] = hba::dsp::curves::make({{0.0f, -0.55f, -0.25f, Segment::smooth},
                                        {0.35f, 0.72f, 0.25f, Segment::smooth},
                                        {0.68f, -0.15f, -0.2f, Segment::line},
                                        {0.88f, 0.92f, 0.35f, Segment::smooth}});
    curves[1] = hba::dsp::curves::triangle();
    return curves;
}

std::string_view sourceName(ModSource source) { return modSourceInfo(source).name; }

std::string_view destKey(ModDest dest) { return spec(modDestInfo(dest).param).key; }

std::optional<ModDest> findDest(std::string_view key) {
    const auto id = findParam(key);
    if (!id)
        return std::nullopt;
    return modDestFor(*id);
}

} // namespace cl
