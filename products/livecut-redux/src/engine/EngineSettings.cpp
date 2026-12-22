// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/EngineSettings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace livecut::engine {

namespace {
using P = lc::ParamId;

// A stored value as the engine's doubles read it: the double nearest the shortest decimal that reads back as the
// float, so 0.8f plays as 0.8, the value the parameter shows (and the engine's own default), not 0.800000011920929.
double decimal(float value) noexcept HBA_NONBLOCKING {
    if (!std::isfinite(value) || value == 0.0f)
        return static_cast<double>(value);
    const auto exact = static_cast<double>(value);
    const auto magnitude = static_cast<int>(std::floor(std::log10(std::abs(exact))));
    constexpr std::array<double, 23> powers{1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                                            1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
    for (int digits = 1; digits <= 9; ++digits) {
        // Powers of ten up to 1e22 are exact, so each candidate is the double nearest its decimal.
        const int shift = digits - 1 - magnitude;
        if (shift > 22 || shift < -22)
            break;
        const auto power = powers[static_cast<std::size_t>(std::abs(shift))];
        const auto candidate = shift >= 0 ? std::round(exact * power) / power : std::round(exact / power) * power;
        if (static_cast<float>(candidate) == value)
            return candidate;
    }
    return exact;
}

template <typename Enum> Enum pick(const lc::Params& p, P id) noexcept HBA_NONBLOCKING {
    return static_cast<Enum>(p.choice(id));
}
} // namespace

Settings settingsFrom(const lc::Params& p) noexcept HBA_NONBLOCKING {
    Settings s;
    const auto mode = pick<lc::Procedure>(p, P::procedure);
    s.performance = performanceFrom(p);
    if (s.performance.enabled) {
        s.procedure = Procedure::cutProc11;
        s.fracture.procedure = FractureProcedure::classic;
    } else if (mode == lc::Procedure::tape) {
        s.procedure = Procedure::cutProc11;
        s.fracture.procedure = FractureProcedure::tapeCut;
    } else {
        s.procedure = static_cast<Procedure>(mode);
        s.fracture.procedure = FractureProcedure::classic;
    }
    s.unitsPerBar = lc::kGridUnits[static_cast<std::size_t>(p.choice(P::grid))];
    s.seed = static_cast<std::uint32_t>(p.whole(P::seed));
    s.sliceEnvelope.declickMs = decimal(p.real(P::declick));
    s.sliceEnvelope.attackMs = decimal(p.real(P::sliceAttack));
    s.sliceEnvelope.releaseMs = decimal(p.real(P::sliceRelease));
    s.sliceEnvelope.curve = pick<lc::SliceCurve>(p, P::sliceCurve);
    s.swingPercent = decimal(p.real(P::swing)) * 100.0;
    s.accent = p.real(P::accent);
    s.groove = decimal(p.real(P::cutGroove));
    s.humanise = decimal(p.real(P::humanise));

    s.play = pick<lc::Play>(p, P::play);
    s.held = p.flag(P::held);
    s.latch = p.flag(P::latch);
    s.quantize = pick<PadQuantize>(p, P::quantize);
    s.hold = p.flag(P::hold);

    s.wet = p.real(P::mix);
    s.outputTrimDb = p.real(P::output);
    s.subAnchorHz = p.real(P::subAnchor);
    s.limiter = p.flag(P::limiter);

    s.requestedMode = pick<ProcessingMode>(p, P::mode);
    s.attackAlign = p.flag(P::attackAlign);
    s.attackThresholdDb = p.real(P::attackThreshold);
    s.reverseChance = p.real(P::reverse);

    auto& cut = s.cut;
    cut.minPhraseBars = p.whole(P::phraseMin);
    cut.maxPhraseBars = p.whole(P::phraseMax);
    cut.minAmp = p.real(P::ampMin);
    cut.maxAmp = p.real(P::ampMax);
    cut.minPan = p.real(P::panMin);
    cut.maxPan = p.real(P::panMax);
    cut.minCents = p.real(P::pitchMin);
    cut.maxCents = p.real(P::pitchMax);
    cut.dutyCycle = decimal(p.real(P::gate));
    cut.fillDutyCycle = decimal(p.real(P::fillGate));
    cut.repeatDecay = p.real(P::repeatDecay);
    cut.straight = p.flag(P::straight);
    cut.stretch = p.choice(P::pitchMode) == 1;
    cut.stutterChance = decimal(p.real(P::stutter));
    cut.stutterArea = decimal(p.real(P::stutterArea));
    cut.minRepeats = p.whole(P::repeatsMin);
    cut.maxRepeats = p.whole(P::repeatsMax);
    cut.straightChance = decimal(p.real(P::warpSlices));
    cut.regularChance = decimal(p.real(P::warpEven));
    cut.ritardChance = decimal(p.real(P::warpRitard));
    cut.accel = decimal(p.real(P::warpAccel));
    cut.activity = decimal(p.real(P::activity));
    cut.bounceChance = decimal(p.real(P::bounce));
    cut.ratchetChance = decimal(p.real(P::ratchet));
    cut.climb = p.whole(P::climb);
    cut.halftimeChance = decimal(p.real(P::halftime));
    cut.rollBeats = static_cast<double>(p.whole(P::rollBeats));
    cut.rollCurve = decimal(p.real(P::rollCurve));
    cut.rollCents = decimal(p.real(P::rollPitch));
    cut.loopBars = lc::kLoopBars[static_cast<std::size_t>(p.choice(P::loopLength))];
    cut.loopDepth = p.whole(P::loopDepth);

    auto& crusher = s.crusher;
    crusher.enabled = p.flag(P::crusher);
    crusher.minBits = p.real(P::bitsMin);
    crusher.maxBits = p.real(P::bitsMax);
    crusher.minHz = decimal(p.real(P::rateMin));
    crusher.maxHz = decimal(p.real(P::rateMax));

    auto& comb = s.comb;
    comb.enabled = p.flag(P::comb);
    comb.type = p.choice(P::combType) == 0 ? CombParameters::Type::feedForward : CombParameters::Type::feedBack;
    comb.feedback = p.real(P::combFeedback);
    comb.minDelayMs = p.real(P::delayMin);
    comb.maxDelayMs = p.real(P::delayMax);

    auto& filter = s.impact.filter;
    filter.enabled = p.flag(P::filterOn);
    const auto type = pick<lc::FilterType>(p, P::filterType);
    switch (type) {
    case lc::FilterType::lowPass:
        filter.type = ImpactParameters::Filter::Type::lowPass;
        break;
    case lc::FilterType::bandPass:
        filter.type = ImpactParameters::Filter::Type::bandPass;
        break;
    case lc::FilterType::highPass:
        filter.type = ImpactParameters::Filter::Type::highPass;
        break;
    case lc::FilterType::suction:
        filter.type = ImpactParameters::Filter::Type::band;
        break;
    case lc::FilterType::sweep:
        filter.type = ImpactParameters::Filter::Type::sweep;
        break;
    }
    filter.chance = p.real(P::filterChance);
    filter.cutoffHz = p.real(P::filterCutoff);
    filter.q = p.real(P::filterQ);
    filter.envelopeOctaves = p.real(P::filterEnv);
    filter.repeatOctaves = p.real(P::filterRepeat);
    filter.mix = p.real(P::filterMix);
    if (type == lc::FilterType::suction) {
        // As the pad's Suction: both edges close in on the cutoff.
        const auto centre = static_cast<double>(p.real(P::filterCutoff));
        const auto squeeze = static_cast<double>(p.real(P::squeeze));
        filter.bandLowHz = static_cast<float>(std::pow(30.0, 1.0 - squeeze) * std::pow(centre, squeeze));
        filter.bandHighHz = static_cast<float>(std::pow(18000.0, 1.0 - squeeze) * std::pow(centre, squeeze));
    }
    filter.tailLevel = p.real(P::tailLevel);
    filter.tailDecayMs = p.real(P::tailDecay);

    auto& drive = s.impact.drive;
    drive.enabled = p.flag(P::driveOn);
    drive.mode = pick<ImpactParameters::Drive::Mode>(p, P::driveMode);
    drive.chance = p.real(P::driveChance);
    drive.driveDb = p.real(P::driveDb);
    drive.envelopeDb = p.real(P::driveEnv);
    drive.repeatDb = p.real(P::driveRepeat);
    drive.mix = p.real(P::driveMix);

    auto& transient = s.impact.transient;
    transient.enabled = p.flag(P::transientOn);
    transient.chance = p.real(P::transientChance);
    transient.attackDb = p.real(P::transientAttack);
    transient.sustainDb = p.real(P::transientSustain);
    transient.timeMs = p.real(P::transientTime);
    transient.mix = p.real(P::transientMix);
    s.impact.attackMs = p.real(P::impactAttack);
    s.impact.decayMs = p.real(P::impactDecay);

    s.print = {p.real(P::samplerMix), p.real(P::samplerClock), p.real(P::grainMix)};
    auto& fracture = s.fracture;
    fracture.activity = p.real(P::grainActivity);
    fracture.grain.sizeMs = p.real(P::grainSize);
    fracture.grain.density = p.real(P::grainDensity);
    fracture.grain.positionSpreadMs = p.real(P::grainSpread);
    fracture.grain.pitchSpreadCents = p.real(P::grainPitch);
    fracture.grain.panSpread = p.real(P::grainPan);
    auto& tape = fracture.tape;
    tape.startSpeed = p.real(P::tapeStart);
    tape.endSpeed = p.real(P::tapeEnd);
    tape.curve = pick<FractureParameters::Tape::Curve>(p, P::tapeCurve);
    tape.cycle = pick<FractureParameters::Tape::Cycle>(p, P::tapeCycle);
    tape.alternate = p.flag(P::tapeAlternate);
    tape.layout = pick<lc::TapeLayout>(p, P::tapeLayout) == lc::TapeLayout::stops
                      ? FractureParameters::Tape::Layout::stops
                      : FractureParameters::Tape::Layout::cycle;
    tape.stopBeats = static_cast<float>(lc::kBeatChoices[static_cast<std::size_t>(p.choice(P::tapeStop))]);
    tape.stopDensity = p.real(P::tapeDensity);

    auto& frequency = s.frequency;
    frequency.enabled = p.flag(P::shiftOn);
    frequency.mode = pick<FrequencyParameters::Mode>(p, P::shiftMode);
    frequency.chance = p.real(P::shiftChance);
    frequency.rateHz = p.real(P::shiftHz);
    frequency.envelopeHz = p.real(P::shiftEnv);
    frequency.repeatHz = p.real(P::shiftRepeat);
    frequency.mix = p.real(P::shiftMix);

    auto& resonance = s.resonance;
    resonance.enabled = p.flag(P::resonatorOn);
    resonance.rootHz = p.real(P::resonatorRoot);
    resonance.decayMs = p.real(P::resonatorDecay);
    resonance.excitationDb = p.real(P::resonatorExcite);
    for (int v = 0; v < lc::kResonatorVoices; ++v) {
        resonance.intervals[static_cast<std::size_t>(v)] = p.whole(lc::intervalParam(v));
        resonance.weights[static_cast<std::size_t>(v)] = p.real(lc::weightParam(v));
    }
    resonance.mix = p.real(P::resonatorMix);
    s.effectRoute = pick<EffectRoute>(p, P::effectOrder);

    if (p.flag(P::glitchBypass)) {
        s.print = {};
        s.crusher.enabled = false;
        s.comb.enabled = false;
        s.frequency.enabled = false;
    }
    s.requestedSpectral = p.flag(P::spectral);
    s.spectralFreeze = p.flag(P::freeze);
    s.spectralSmearMs = p.real(P::smear);
    s.spectralMix = p.real(P::spectralMix);
    return s;
}

Cutter::CutSideSettings cutSide(const Settings& s) noexcept HBA_NONBLOCKING {
    Cutter::CutSideSettings side;
    side.performance = s.performance;
    side.cut = s.cut;
    side.crusher = s.crusher;
    side.comb = s.comb;
    side.impact = s.impact;
    side.fracture = s.fracture;
    side.frequency = s.frequency;
    side.resonator = s.resonance;
    side.transform = {s.attackAlign, decimal(s.attackThresholdDb), decimal(s.reverseChance)};
    side.accent = s.accent;
    side.groove = s.groove;
    side.humanise = s.humanise;
    side.swing = s.swingPercent;
    return side;
}

void apply(Cutter& cutter, const Settings& s) {
    cutter.setPerformance(s.performance);
    cutter.setProcedure(s.procedure);
    cutter.setUnitsPerBar(s.unitsPerBar);
    cutter.setSeed(s.seed);
    cutter.setSwing(s.swingPercent);
    cutter.setAccent(s.accent);
    cutter.setGroove(s.groove);
    cutter.setHumanise(s.humanise);
    cutter.setTransforms(cutSide(s).transform);
    cutter.setSliceEnvelope(s.sliceEnvelope);
    cutter.setParameters(s.cut);
    cutter.setCrusher(s.crusher);
    cutter.setComb(s.comb);
    cutter.setImpact(s.impact);
    cutter.setFracture(s.fracture);
    cutter.setPrint(s.print);
    cutter.setFrequency(s.frequency);
    cutter.setResonator(s.resonance);
    cutter.setEffectRoute(s.effectRoute);
}

} // namespace livecut::engine
