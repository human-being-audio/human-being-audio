// SPDX-License-Identifier: GPL-3.0-or-later
// Test-only fixture presets mirroring the 2.0 pad spots used by the engine integration tests.
#pragma once

#include "engine/Cutter.h"
#include "engine/Fracture.h"
#include "engine/ImpactEffects.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace livecut::engine::testing {

enum class TestProgram { cut, bounce, glitch, suction, filter, tape, loops, rush };

struct TestMapping {
    Procedure procedure{};
    int unitsPerBar = 16;
    std::uint32_t seed = 101;
    CutParameters cut{};
    CrusherParameters crusher{};
    ImpactParameters impact{};
    FractureParameters fracture{};
};

inline int testZone(float value, int zones) noexcept {
    if (zones <= 1)
        return 0;
    const auto clamped = std::clamp(static_cast<double>(value), 0.0, 1.0);
    return std::min(static_cast<int>(clamped * zones), zones - 1);
}

inline TestMapping testProgram(TestProgram program, float x, float y) noexcept {
    const auto lerp = [](double a, double b, double t) noexcept { return a + (b - a) * t; };
    TestMapping m{};
    m.cut.minPhraseBars = 1;
    m.cut.maxPhraseBars = 2;

    switch (program) {
    case TestProgram::cut: {
        constexpr int units[]{8, 16, 32};
        m.procedure = Procedure::cutProc11;
        m.seed = 101;
        m.unitsPerBar = units[testZone(x, 3)];
        m.cut.stutterChance = lerp(.05, .9, y);
        m.cut.stutterArea = lerp(.2, .8, y);
        m.cut.maxRepeats = static_cast<int>(std::lround(lerp(0, 3, y)));
        m.cut.minRepeats = 0;
        break;
    }
    case TestProgram::bounce:
        m.procedure = Procedure::bounce;
        m.seed = 202;
        m.unitsPerBar = 16;
        m.cut.bounceChance = std::min(x / .85, 1.0);
        m.cut.halftimeChance = x >= .85 ? .5 : 0;
        m.cut.ratchetChance = y;
        m.cut.climb = static_cast<int>(std::lround(lerp(0, 12, y)));
        break;
    case TestProgram::glitch: {
        constexpr int units[]{16, 32};
        m.procedure = Procedure::sqPusher;
        m.seed = 303;
        m.unitsPerBar = units[testZone(x, 2)];
        m.cut.activity = lerp(.3, .95, x);
        m.crusher.enabled = true;
        m.crusher.minBits = m.crusher.maxBits = static_cast<float>(lerp(24, 6, x));
        m.cut.minCents = y < .5f ? -2400.f * (.5f - y) : 0.f;
        m.cut.maxCents = y >= .5f ? 2400.f * (y - .5f) : 0.f;
        break;
    }
    case TestProgram::suction: {
        m.procedure = Procedure::cutProc11;
        m.seed = 404;
        m.unitsPerBar = 16;
        m.cut.stutterChance = .25;
        m.cut.stutterArea = .5;
        m.cut.maxRepeats = 1;
        m.cut.minRepeats = 0;
        const auto centre = 120.0 * std::pow(5000.0 / 120.0, static_cast<double>(x));
        const auto squeeze = .85 * y;
        auto& filter = m.impact.filter;
        filter.enabled = true;
        filter.type = ImpactParameters::Filter::Type::band;
        filter.chance = 1.f;
        filter.mix = 1.f;
        filter.bandLowHz = static_cast<float>(std::pow(30.0, 1.0 - squeeze) * std::pow(centre, squeeze));
        filter.bandHighHz = static_cast<float>(std::pow(18000.0, 1.0 - squeeze) * std::pow(centre, squeeze));
        filter.q = static_cast<float>(.707 + 1.8 * y);
        filter.envelopeOctaves = 1.5f;
        m.impact.attackMs = 1.f;
        m.impact.decayMs = 180.f;
        break;
    }
    case TestProgram::filter: {
        m.procedure = Procedure::cutProc11;
        m.seed = 505;
        m.unitsPerBar = 16;
        m.cut.stutterChance = .5;
        m.cut.stutterArea = .5;
        m.cut.maxRepeats = 0;
        m.cut.minRepeats = 0;
        auto& filter = m.impact.filter;
        filter.enabled = true;
        filter.type = ImpactParameters::Filter::Type::sweep;
        filter.chance = 1.f;
        filter.mix = 1.f;
        filter.cutoffHz = static_cast<float>(200.0 * std::pow(90.0, static_cast<double>(x)));
        const auto bass = std::min(1.0, .15 + .85 * static_cast<double>(x) / .4);
        filter.q = static_cast<float>(.707 + 2.3 * y * (1.0 - .5 * x) * bass);
        filter.tailLevel = y;
        filter.tailDecayMs = static_cast<float>(200.0 + 1000.0 * y);
        break;
    }
    case TestProgram::tape: {
        constexpr float lengths[]{.5f, 1.f, 2.f, 4.f};
        m.procedure = Procedure::cutProc11;
        m.seed = 606;
        m.unitsPerBar = 16;
        m.fracture.procedure = FractureProcedure::tapeCut;
        auto& tape = m.fracture.tape;
        tape.layout = FractureParameters::Tape::Layout::stops;
        tape.stopBeats = lengths[std::min(static_cast<int>(4.f * x), 3)];
        tape.stopDensity = 4.f * y;
        break;
    }
    case TestProgram::rush: {
        constexpr double lengths[]{1.0, 2.0, 3.0, 4.0};
        const auto curve = 2.0 * static_cast<double>(x) - 1.0;
        m.procedure = Procedure::rush;
        m.seed = 808;
        m.unitsPerBar = 16;
        m.cut.rollBeats = lengths[std::min(static_cast<int>(4.f * y), 3)];
        m.cut.rollCurve = curve;
        m.cut.rollCents = 500.0 * curve;
        break;
    }
    case TestProgram::loops: {
        constexpr double lengths[]{1.0, .5, .25};
        m.procedure = Procedure::loops;
        m.seed = 707;
        m.unitsPerBar = 16;
        m.cut.loopBars = lengths[testZone(x, 3)];
        m.cut.loopDepth = std::min(static_cast<int>(4.f * y), 3);
        break;
    }
    }
    return m;
}

} // namespace livecut::engine::testing
