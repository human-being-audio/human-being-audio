// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The three modes' oscillator banks, one sample at a time, from the formulas in tg/manifold.h (the same the editor
// draws and linesAt reports).
#include "tg/engine.h"

#include <hba/dsp/pitch.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace tg {

namespace {
using hba::dsp::midiToHz;

constexpr std::array<double, kVoiceCount> kBasePans{0.0, -0.78, 0.78, -0.42, 0.42};
} // namespace

void Engine::renderSpiralSample(const ModeRenderArgs& a, double& sumBodyL, double& sumBodyR, double& sumSub,
                                double& lastEffectiveBellLog2) noexcept HBA_NONBLOCKING {
    // One exp2 per partial: every chord voice plays the same seven partials times its own ratio.
    const manifold::SpiralBank bank =
        manifold::spiralBank(a.rootMidi, a.curSpiralPos, a.ratioSemi, a.bellLog2, a.bellWidth);
    lastEffectiveBellLog2 = bank.effBellLog2;

    const int chordVoices = a.spiralChord.count;
    const double chordNorm = 1.0 / std::sqrt(static_cast<double>(chordVoices));
    const double maxHz = manifold::kMaxHzOfRate * a.sr;

    for (int v = 0; v < chordVoices; ++v) {
        const auto vi = static_cast<std::size_t>(v);
        const double chordSemi = a.spiralChord.intervals[vi];
        const double chordRatio = a.chordRatio[vi];
        const double pan = (chordVoices == 1) ? 0.0 : (kBasePans[vi] * a.width);
        const double panL = std::cos((pan + 1.0) * 0.25 * hba::dsp::kPi);
        const double panR = std::sin((pan + 1.0) * 0.25 * hba::dsp::kPi);

        for (int k = 0; k < kOctaveCount; ++k) {
            const auto ki = static_cast<std::size_t>(k);
            const double u = bank.u[ki];
            const double hz = std::clamp(bank.hz[ki] * chordRatio, manifold::kSpiralMinHz, maxHz);
            const double bell = bank.bell[ki] * bank.rmsNorm;

            if (v == 0 && a.captureTelemetry) {
                telemetry_.spiralPartialU[ki] = static_cast<float>(u);
                telemetry_.spiralPartialGain[ki] = static_cast<float>(bank.bell[ki]);
            }

            auto& ps = partials_[vi][ki];
            const double incA = (hz / a.detuneRatio) * a.invSr;
            const double incB = (hz * a.detuneRatio) * a.invSr;
            ps.phaseA = hba::dsp::frac(ps.phaseA + incA);
            ps.phaseB = hba::dsp::frac(ps.phaseB + incB);

            if (bell > 1e-5) {
                const double sA = manifold::timbreSample(a.timbre, ps.phaseA, incA, a.formantRatio, a.foldAmt, a.pw);
                const double sB = manifold::timbreSample(a.timbre, ps.phaseB, incB, a.formantRatio, a.foldAmt, a.pw);
                const double w = bell * manifold::kSpiralBodyLevel * chordNorm;
                const double mid = 0.5 * (sA + sB);
                const double side = 0.5 * (sA - sB) * a.width;
                sumBodyL += w * (mid * panL + side);
                sumBodyR += w * (mid * panR - side);
            }

            if (v == 0) {
                const double subW = manifold::subAnchorWeightAtMidi(bank.midi[ki] + chordSemi, hz) *
                                    manifold::subBoundaryGuard(u, static_cast<double>(kOctaveCount));
                ps.phaseSub = hba::dsp::frac(ps.phaseSub + hz * a.invSr);
                if (subW > 1e-5)
                    sumSub += subW * std::sin(hba::dsp::kTwoPi * ps.phaseSub) * manifold::kSpiralSubLevel;
            }
        }
    }
}

void Engine::renderCopedentSample(const ModeRenderArgs& a, double& sumBodyL, double& sumBodyR,
                                  double& sumSub) noexcept HBA_NONBLOCKING {
    const double maxHz = manifold::kMaxHzOfRate * a.sr;
    for (int v = 0; v < kVoiceCount; ++v) {
        const auto vi = static_cast<std::size_t>(v);
        const double rampedPitch = voicePitchRamp_[vi].next();
        const double smoothedPitch = voicePitchSmooth_[vi].step(rampedPitch, a.voicePitchCoef);
        const double hz = std::clamp(midiToHz(smoothedPitch), manifold::kVoiceMinHz, maxHz);

        auto& ps = partials_[vi][0];
        const double incA = (hz / a.detuneRatio) * a.invSr;
        const double incB = (hz * a.detuneRatio) * a.invSr;
        ps.phaseA = hba::dsp::frac(ps.phaseA + incA);
        ps.phaseB = hba::dsp::frac(ps.phaseB + incB);

        const double sA = manifold::timbreSample(a.timbre, ps.phaseA, incA, a.formantRatio, a.foldAmt, a.pw);
        const double sB = manifold::timbreSample(a.timbre, ps.phaseB, incB, a.formantRatio, a.foldAmt, a.pw);
        const double pan = kBasePans[vi] * a.width;
        const double panL = std::cos((pan + 1.0) * 0.25 * hba::dsp::kPi);
        const double panR = std::sin((pan + 1.0) * 0.25 * hba::dsp::kPi);
        const double mid = 0.5 * (sA + sB);
        const double side = 0.5 * (sA - sB) * a.width * manifold::kCopedentSideShare;
        const double gainV =
            (v == 0 ? manifold::kCopedentRootGain : manifold::kCopedentVoiceGain) * manifold::kCopedentLevel;

        sumBodyL += gainV * (mid * panL + side);
        sumBodyR += gainV * (mid * panR - side);

        if (v == 0) {
            ps.phaseSub = hba::dsp::frac(ps.phaseSub + hz * a.invSr);
            sumSub += std::sin(hba::dsp::kTwoPi * ps.phaseSub) * manifold::kCopedentSubLevel;
        }
    }
}

void Engine::renderMobiusSample(const ModeRenderArgs& a, double& sumBodyL, double& sumBodyR,
                                double& sumSub) noexcept HBA_NONBLOCKING {
    const double floorMidi = manifold::mobiusFloorMidi(a.rootMidi);
    const double bellCenterU = manifold::mobiusBellCentreLog2(a.bellLog2, floorMidi);
    const double maxHz = manifold::kMaxHzOfRate * a.sr;
    constexpr double kCopies = static_cast<double>(manifold::kMobiusCopies);

    for (int v = 0; v < kVoiceCount; ++v) {
        const auto vi = static_cast<std::size_t>(v);
        const double rampedPitch = voicePitchRamp_[vi].next();
        const double smoothedPitch = voicePitchSmooth_[vi].step(rampedPitch, a.voicePitchCoef);
        const double pan = kBasePans[vi] * a.width;
        const double panL = std::cos((pan + 1.0) * 0.25 * hba::dsp::kPi);
        const double panR = std::sin((pan + 1.0) * 0.25 * hba::dsp::kPi);

        for (int c = 0; c < manifold::kMobiusCopies; ++c) {
            const auto ci = static_cast<std::size_t>(c);
            const double relSemi = smoothedPitch - floorMidi + static_cast<double>(c) * 12.0;
            const double wrappedSemi = hba::dsp::frac(relSemi / manifold::kMobiusSpanSemi) * manifold::kMobiusSpanSemi;
            const double uOct = wrappedSemi / 12.0;
            const double midi = floorMidi + wrappedSemi;
            const double hz = std::clamp(midiToHz(midi), manifold::kVoiceMinHz, maxHz);
            const double bell = manifold::bellWeight(uOct, kCopies, bellCenterU, a.bellWidth);

            if (v == 0 && a.captureTelemetry) {
                telemetry_.spiralPartialU[ci] = static_cast<float>(uOct * (7.0 / 4.0));
                telemetry_.spiralPartialGain[ci] = static_cast<float>(bell);
            }

            auto& ps = partials_[vi][ci];
            const double incA = (hz / a.detuneRatio) * a.invSr;
            const double incB = (hz * a.detuneRatio) * a.invSr;
            ps.phaseA = hba::dsp::frac(ps.phaseA + incA);
            ps.phaseB = hba::dsp::frac(ps.phaseB + incB);

            if (bell > 1e-5) {
                const double sA = manifold::timbreSample(a.timbre, ps.phaseA, incA, a.formantRatio, a.foldAmt, a.pw);
                const double sB = manifold::timbreSample(a.timbre, ps.phaseB, incB, a.formantRatio, a.foldAmt, a.pw);
                const double w = bell * manifold::kMobiusBodyLevel;
                const double mid = 0.5 * (sA + sB);
                const double side = 0.5 * (sA - sB) * a.width * manifold::kMobiusSideShare;
                sumBodyL += w * (mid * panL + side);
                sumBodyR += w * (mid * panR - side);
            }
            if (v == 0) {
                // The sub's guard at the wrap keeps an octave wrap from thumping.
                const double subW =
                    manifold::subAnchorWeightAtMidi(midi, hz) * manifold::subBoundaryGuard(uOct, kCopies);
                ps.phaseSub = hba::dsp::frac(ps.phaseSub + hz * a.invSr);
                if (subW > 1e-5)
                    sumSub += subW * std::sin(hba::dsp::kTwoPi * ps.phaseSub) * manifold::kMobiusSubLevel;
            }
        }
    }
}

// A finger joins the path at its own pitch. Capture the lane's position once so even a
// chord struck halfway through an automatic turn starts at the intervals the player chose.
void Engine::renderFingers(Mode mode, const ModeRenderArgs& a, double& bodyL, double& bodyR,
                           double& sub) noexcept HBA_NONBLOCKING {
    const double anchor = fingers_.anchor;
    const double floor = manifold::mobiusFloorMidi(anchor);
    const bool spiral = mode == Mode::spiral;
    const int copies = spiral ? kOctaveCount : mode == Mode::mobius ? manifold::kMobiusCopies : 1;
    const double step = spiral ? a.ratioSemi : 12.0;
    const double span = static_cast<double>(copies);
    const double maxHz = manifold::kMaxHzOfRate * a.sr;
    const double slew = hba::dsp::onePoleCoef(0.005, a.invSr);
    for (std::size_t i = 0; i < fingers_.lanes.size(); ++i) {
        auto& f = fingers_.lanes[i];
        const double motion = spiral ? a.curSpiralPos * step : voicePitchRamp_[i].next();
        if (f.channel == 0 && f.level < kSilentEnvelope)
            continue;
        if (f.world != static_cast<int>(mode)) {
            f.world = static_cast<int>(mode);
            f.origin = motion;
        }
        const double pitch = f.pitch.step(
            static_cast<double>(f.note) + f.held.bend + pitchBendSt_ + (motion - f.origin), a.voicePitchCoef);
        f.pressure += slew * (f.held.pressure - f.pressure);
        f.slide += slew * (f.held.slide - f.slide);
        f.level += (f.channel != 0 ? attackCoef_ : std::min(1.0, releaseCoef_ * f.releaseRate)) *
                   ((f.channel != 0 ? f.velocity : 0.0) - f.level);
        const double pan = (1.0 + kBasePans[i] * a.width) * 0.25 * hba::dsp::kPi;
        const double gain = f.level * (0.78 + 0.44 * f.pressure);
        const double l = std::cos(pan), r = std::sin(pan);
        const double centre = copies == 1 ? 0.0
                                          : std::clamp((a.bellLog2 + (69.0 - floor) / 12.0 - manifold::kLog2A4Hz +
                                                        1.6 * f.slide + 0.45 * f.pressure) *
                                                           12.0 / step,
                                                       0.7, span - 0.7);
        double loudest = -1.0;
        for (int c = 0; c < copies; ++c) {
            const auto ci = static_cast<std::size_t>(c);
            const double u = hba::dsp::frac(((pitch - floor) / step + c) / span) * span;
            const double weight = copies == 1 ? 1.0 : manifold::bellWeight(u, span, centre, a.bellWidth);
            const double midi = copies == 1 ? pitch : floor + u * step;
            const double hz = std::clamp(midiToHz(midi), manifold::kVoiceMinHz, maxHz);
            if (a.captureTelemetry && weight > loudest) {
                loudest = weight;
                telemetry_.memberHeard[i] = static_cast<float>(midi);
            }
            auto& ps = partials_[i][ci];
            const auto osc = [&](double& phase, double inc) noexcept HBA_NONBLOCKING {
                phase = hba::dsp::frac(phase + inc);
                if (weight < 1e-6)
                    return 0.0;
                const double wave = manifold::timbreSample(a.timbre, phase, inc, a.formantRatio, a.foldAmt, a.pw);
                // Down isolates the fundamental. Up adds a bright octave, tapering before Nyquist.
                const double octave = std::clamp((0.245 - inc) * 20.0, 0.0, 1.0);
                const double colour = std::clamp(f.slide + 0.25 * f.pressure, -1.0, 1.0);
                const double mix = colour < 0 ? -0.82 * colour : 0.55 * colour * octave;
                return wave * (1.0 - mix) + mix * std::sin((colour < 0 ? 1.0 : 2.0) * hba::dsp::kTwoPi * phase);
            };
            const double x = osc(ps.phaseA, hz * a.invSr / a.detuneRatio);
            const double y = osc(ps.phaseB, hz * a.invSr * a.detuneRatio);
            const double mid = 0.5 * (x + y), side = 0.32 * (x - y) * a.width;
            const double w = gain * weight * (copies == 1 ? 0.42 : 0.28);
            bodyL += w * (mid * l + side);
            bodyR += w * (mid * r - side);
        }
    }
    // Keep the first key in the bass register throughout the phrase, independent of member bends.
    const double root = anchor - 12.0 * std::floor((anchor - 30.0) / 12.0) + pitchBendSt_;
    fingers_.subPhase = hba::dsp::frac(fingers_.subPhase + midiToHz(root) * a.invSr);
    sub = std::sin(hba::dsp::kTwoPi * fingers_.subPhase) * manifold::kCopedentSubLevel;
}
} // namespace tg
