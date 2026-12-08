// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/EngineSettings.h"
#include "engine/PadPrograms.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstddef>

using namespace livecut::engine;
using P = lc::ParamId;

TEST_CASE("The parameter table's defaults are the engine's own defaults", "[settings]") {
    const auto s = settingsFrom(lc::Params::defaults());
    CHECK(s.procedure == Procedure::cutProc11);
    CHECK(s.unitsPerBar == 8);
    CHECK(s.seed == 1);
    CHECK(s.sliceEnvelope == lc::SliceEnvelope{3.0, 0.0, 0.0, lc::SliceCurve::smooth});
    CHECK(s.swingPercent == 50.0);
    CHECK(s.accent == 0.0f);
    CHECK(s.play == lc::Play::always);
    CHECK(!s.held);
    CHECK(!s.latch);
    CHECK(s.quantize == PadQuantize::beat);
    CHECK(!s.hold);
    CHECK(s.wet == 1.0f);
    CHECK(s.outputTrimDb == 0.0f);
    CHECK(s.subAnchorHz == 0.0f);
    CHECK(!s.limiter);
    CHECK(s.requestedMode == ProcessingMode::live);
    CHECK(!s.attackAlign);
    CHECK(s.attackThresholdDb == 6.0f);
    CHECK(s.reverseChance == 0.0f);
    CHECK(s.effectRoute == EffectRoute::impactResonatorFrequency);
    CHECK(!s.requestedSpectral);
    CHECK(!s.spectralFreeze);
    CHECK(s.spectralSmearMs == 0.0f);
    CHECK(s.spectralMix == 1.0f);

    // Every field but Rush's roll and Loops' loop is the engine's default; theirs in the table (a three-beat roll,
    // a half-bar loop two levels deep) play only when chosen.
    auto cut = s.cut;
    CHECK(cut.rollBeats == 3.0);
    CHECK(cut.loopBars == 0.5);
    CHECK(cut.loopDepth == 2);
    cut.rollBeats = CutParameters{}.rollBeats;
    cut.loopBars = CutParameters{}.loopBars;
    cut.loopDepth = CutParameters{}.loopDepth;
    CHECK(cut == CutParameters{});
    CHECK(s.crusher == CrusherParameters{});
    CHECK(s.comb == CombParameters{});
    CHECK(s.impact == ImpactParameters{});
    CHECK(s.fracture == FractureParameters{});
    CHECK(s.frequency == FrequencyParameters{});
    CHECK(s.resonance == ResonatorParameters{});
}

TEST_CASE("Choices reach their engine values: procedure (8 modes), grid, loop, tape, filter, order, slice curve",
          "[settings]") {
    auto p = lc::Params::defaults();
    for (int i = 0; i < 6; ++i) {
        p.set(P::procedure, static_cast<float>(i));
        const auto s = settingsFrom(p);
        CHECK(s.procedure == static_cast<Procedure>(i));
        CHECK(s.fracture.procedure == FractureProcedure::classic);
    }
    p.set(P::procedure, static_cast<float>(lc::Procedure::grain));
    CHECK(settingsFrom(p).fracture.procedure == FractureProcedure::grainCut);
    p.set(P::procedure, static_cast<float>(lc::Procedure::tape));
    CHECK(settingsFrom(p).fracture.procedure == FractureProcedure::tapeCut);
    p.set(P::procedure, 0.0f);
    for (std::size_t i = 0; i < lc::kGridUnits.size(); ++i) {
        p.set(P::grid, static_cast<float>(i));
        CHECK(settingsFrom(p).unitsPerBar == lc::kGridUnits[i]);
    }
    p.set(P::declick, 6.0f);
    p.set(P::sliceAttack, 12.0f);
    p.set(P::sliceRelease, 45.0f);
    p.set(P::sliceCurve, static_cast<float>(lc::SliceCurve::tight));
    p.set(P::repeatDecay, 0.5f);
    {
        const auto s = settingsFrom(p);
        CHECK(s.sliceEnvelope.declickMs == 6.0);
        CHECK(s.sliceEnvelope.attackMs == 12.0);
        CHECK(s.sliceEnvelope.releaseMs == 45.0);
        CHECK(s.sliceEnvelope.curve == lc::SliceCurve::tight);
        CHECK(s.cut.repeatDecay == 0.5f);
    }
    for (std::size_t i = 0; i < lc::kLoopBars.size(); ++i) {
        p.set(P::loopLength, static_cast<float>(i));
        CHECK(settingsFrom(p).cut.loopBars == lc::kLoopBars[i]);
    }
    p.set(P::tapeLayout, static_cast<float>(lc::TapeLayout::stops));
    p.set(P::tapeStop, 3.0f);
    p.set(P::tapeDensity, 2.5f);
    const auto tape = settingsFrom(p).fracture.tape;
    CHECK(tape.layout == FractureParameters::Tape::Layout::stops);
    CHECK(tape.stopBeats == 4.0f);
    CHECK(tape.stopDensity == 2.5f);
    p.set(P::effectOrder, 2.0f);
    CHECK(settingsFrom(p).effectRoute == EffectRoute::impactFrequencyResonator);
    p.set(P::driveMode, 5.0f);
    CHECK(settingsFrom(p).impact.drive.mode == ImpactParameters::Drive::Mode::asymTube);
    p.set(P::combType, 1.0f);
    CHECK(settingsFrom(p).comb.type == CombParameters::Type::feedBack);
    p.set(P::mode, 1.0f);
    p.set(P::play, 1.0f);
    p.set(P::quantize, 1.0f);
    const auto s = settingsFrom(p);
    CHECK(s.requestedMode == ProcessingMode::studio);
    CHECK(s.play == lc::Play::held);
    CHECK(s.quantize == PadQuantize::bar);
}

TEST_CASE("Swing is a percentage, whole numbers play rounded, and Rush's and Loops' settings arrive", "[settings]") {
    auto p = lc::Params::defaults();
    p.set(P::swing, 0.75f);
    CHECK(settingsFrom(p).swingPercent == 75.0);
    p.set(P::swing, 0.625f);
    CHECK(settingsFrom(p).swingPercent == 62.5);
    // A route leaves a whole-number parameter between whole numbers: the engine plays it rounded.
    p[P::phraseMin] = 2.6f;
    p[P::phraseMax] = 5.4f;
    p[P::repeatsMax] = 2.5f;
    p[P::climb] = 6.49f;
    p[P::rollBeats] = 1.51f;
    p[P::loopDepth] = 0.49f;
    p[P::seed] = 41.7f;
    p[P::interval2] = -3.6f;
    p.set(P::rollCurve, -0.4f);
    p.set(P::rollPitch, 350.0f);
    const auto s = settingsFrom(p);
    CHECK(s.cut.minPhraseBars == 3);
    CHECK(s.cut.maxPhraseBars == 5);
    CHECK(s.cut.maxRepeats == 3);
    CHECK(s.cut.climb == 6);
    CHECK(s.cut.rollBeats == 2.0);
    CHECK(s.cut.loopDepth == 0);
    CHECK(s.seed == 42);
    CHECK(s.resonance.intervals[1] == -4);
    // Stored as floats, read as the decimals they show: -40% plays as -0.4, not -0.4000000059604645.
    CHECK(s.cut.rollCurve == -0.4);
    p.set(P::stutter, 0.37f);
    p.set(P::warpAccel, 0.93f);
    CHECK(settingsFrom(p).cut.stutterChance == 0.37);
    CHECK(settingsFrom(p).cut.accel == 0.93);
    CHECK(s.cut.rollCents == 350.0);
}

TEST_CASE("Bounce's and Straight's settings arrive, Straight starts off and Climb stays within an octave",
          "[settings]") {
    auto p = lc::Params::defaults();
    CHECK(!settingsFrom(p).cut.straight);
    p.set(P::bounce, 0.9f);
    p.set(P::ratchet, 0.2f);
    p.set(P::halftime, 0.6f);
    p.set(P::climb, 11.0f);
    p.set(P::straight, 1.0f);
    const auto cut = settingsFrom(p).cut;
    CHECK(cut.bounceChance == 0.9);
    CHECK(cut.ratchetChance == 0.2);
    CHECK(cut.halftimeChance == 0.6);
    CHECK(cut.climb == 11);
    CHECK(cut.straight);
    p.set(P::climb, 20.0f);
    CHECK(settingsFrom(p).cut.climb == 12);
    p.set(P::climb, -3.0f);
    CHECK(settingsFrom(p).cut.climb == 0);
    p.set(P::bounce, 1.5f);
    CHECK(settingsFrom(p).cut.bounceChance == 1.0);
}

TEST_CASE("Suction closes both band edges on the cutoff as the pad's did; Sweep strikes a tuned tail", "[settings]") {
    for (const float x : {0.0f, 0.3f, 0.71f, 1.0f})
        for (const float y : {0.0f, 0.5f, 1.0f}) {
            const auto pad = mapPad(PadProgram::suction, x, y, {});
            auto p = lc::Params::defaults();
            p.set(P::filterOn, 1.0f);
            p.set(P::filterType, static_cast<float>(lc::FilterType::suction));
            const auto centre = 120.0 * std::pow(5000.0 / 120.0, static_cast<double>(x));
            p.set(P::filterCutoff, static_cast<float>(centre));
            p.set(P::squeeze, 0.85f * y);
            const auto filter = settingsFrom(p).impact.filter;
            CHECK(filter.type == ImpactParameters::Filter::Type::band);
            // The table holds the cutoff and squeeze as floats: the edges agree with the pad's to a float's grain.
            CHECK(std::abs(filter.bandLowHz / pad.impact.filter.bandLowHz - 1.0f) < 1.0e-5f);
            CHECK(std::abs(filter.bandHighHz / pad.impact.filter.bandHighHz - 1.0f) < 1.0e-5f);
            // And exactly the formula from the values as stored.
            const auto c = static_cast<double>(p[P::filterCutoff]);
            const auto s = static_cast<double>(p[P::squeeze]);
            CHECK(filter.bandLowHz == static_cast<float>(std::pow(30.0, 1.0 - s) * std::pow(c, s)));
            CHECK(filter.bandHighHz == static_cast<float>(std::pow(18000.0, 1.0 - s) * std::pow(c, s)));
        }
    // Squeeze 0 leaves the band open: 30 Hz to 18 kHz.
    auto p = lc::Params::defaults();
    p.set(P::filterType, static_cast<float>(lc::FilterType::suction));
    p.set(P::squeeze, 0.0f);
    CHECK(settingsFrom(p).impact.filter.bandLowHz == 30.0f);
    CHECK(settingsFrom(p).impact.filter.bandHighHz == 18000.0f);

    p.set(P::filterType, static_cast<float>(lc::FilterType::sweep));
    p.set(P::filterCutoff, 900.0f);
    p.set(P::filterQ, 2.0f);
    p.set(P::tailLevel, 0.6f);
    p.set(P::tailDecay, 800.0f);
    const auto sweep = settingsFrom(p).impact.filter;
    CHECK(sweep.type == ImpactParameters::Filter::Type::sweep);
    CHECK(sweep.cutoffHz == 900.0f);
    CHECK(sweep.q == 2.0f);
    CHECK(sweep.tailLevel == 0.6f);
    CHECK(sweep.tailDecayMs == 800.0f);
}

TEST_CASE("The cut side carries every per-block setting, Studio's transforms included", "[settings]") {
    auto p = lc::Params::defaults();
    p.set(P::attackAlign, 1.0f);
    p.set(P::attackThreshold, 9.0f);
    p.set(P::reverse, 0.25f);
    p.set(P::stutter, 0.3f);
    p.set(P::bitsMin, 8.0f);
    const auto s = settingsFrom(p);
    const auto side = cutSide(s);
    CHECK(side.cut == s.cut);
    CHECK(side.crusher == s.crusher);
    CHECK(side.comb == s.comb);
    CHECK(side.impact == s.impact);
    CHECK(side.fracture == s.fracture);
    CHECK(side.frequency == s.frequency);
    CHECK(side.resonator == s.resonance);
    CHECK(side.transform.attackAlign);
    CHECK(side.transform.thresholdDb == 9.0);
    CHECK(side.transform.reverseChance == 0.25);
}
