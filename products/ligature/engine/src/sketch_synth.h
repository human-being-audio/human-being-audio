// SPDX-License-Identifier: AGPL-3.0-or-later
// The built-in Keys synth: four cleanly separated musical voices (warm electric piano chords, mono analog-sub bass,
// mono expressive soft-lead melody, delicate kalimba pluck arp) plus a subtle dry studio metronome click.
// Allocation happens only in prepare(); everything else is [[clang::nonblocking]].
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/oscillator.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/random.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace lg {

enum class DrumKind : std::uint8_t { kick, hat, clap };

class SketchSynth {
  public:
    static constexpr int kVoices = 48;
    static constexpr int kDrums = 12;
    // A released voice stops below this envelope.
    static constexpr double kSilentEnv = 2e-4;
    // The chords' release is the longest of the four parts'; the click's drums stop within 0.16 s.
    static constexpr double kChordReleaseSeconds = 0.055;

    // From the last note-off until every voice is silent: a release falling from at most unity reaches kSilentEnv
    // after -log(kSilentEnv) time constants.
    static double tailSeconds() noexcept { return kChordReleaseSeconds * -std::log(kSilentEnv); }

    void prepare(double sampleRate) {
        sr_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
        chordHpCoefs_ = hba::dsp::SvfCoefs::make(150.0, 0.707, sr_);
        melodyHpCoefs_ = hba::dsp::SvfCoefs::make(260.0, 0.707, sr_);
        arpHpCoefs_ = hba::dsp::SvfCoefs::make(340.0, 0.707, sr_);
        woodMidCoefs_ = hba::dsp::SvfCoefs::make(1400.0, 1.8, sr_);
        woodHighCoefs_ = hba::dsp::SvfCoefs::make(1950.0, 1.8, sr_);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& v : voices_)
            v.active = false;
        for (auto& d : drums_)
            d.active = false;
        chordHpL_.reset();
        chordHpR_.reset();
        melodyHpL_.reset();
        melodyHpR_.reset();
        arpHpL_.reset();
        arpHpR_.reset();
    }

    void noteOn(int role, int pitch, float velocity) noexcept HBA_NONBLOCKING {
        // Bass (1) and Melody (2) are strictly monophonic: rapidly fade any previous note of the same role so notes
        // never smear or clash on top of each other.
        if (role == 1 || role == 2) {
            const double fastFade = coef(role == 1 ? 0.007 : 0.011);
            for (auto& v : voices_)
                if (v.active && v.role == role) {
                    v.released = true;
                    v.release = fastFade;
                }
        }
        Voice* slot = nullptr;
        for (auto& v : voices_)
            if (!v.active) {
                slot = &v;
                break;
            }
        if (slot == nullptr) { // steal the oldest
            slot = &voices_[0];
            for (auto& v : voices_)
                if (v.age > slot->age)
                    slot = &v;
        }
        Voice& v = *slot;
        v = Voice{};
        v.active = true;
        v.role = role;
        v.pitch = pitch;
        v.velocity = std::clamp(velocity, 0.0f, 1.0f);
        v.freq = hba::dsp::midiToHz(static_cast<double>(pitch));
        v.pan = role == 0   ? (std::clamp((static_cast<double>(pitch) - 64.0) / 24.0, -1.0, 1.0)) * 0.26
                : role == 2 ? 0.05
                : role == 3 ? ((counter_++ & 1u) != 0u ? 0.32 : -0.32)
                            : 0.0;
        v.gainL = std::sqrt(0.5 - v.pan) * 1.41421356;
        v.gainR = std::sqrt(0.5 + v.pan) * 1.41421356;
        const double vel = v.velocity;
        switch (role) {
        case 0: // chords: warm Rhodes/electric keys with soft bell-tine attack and crisp release
            v.cutoff = 1500.0 + 1900.0 * vel;
            v.cutoffTarget = 950.0 + 550.0 * vel;
            v.cutoffCoef = coef(0.24);
            v.peak = 0.095 * vel;
            v.attack = coef(0.0025);
            v.sustain = 0.52;
            v.decay = coef(0.32);
            v.release = coef(kChordReleaseSeconds);
            v.tineDecay = std::exp(-1.0 / (0.036 * sr_));
            v.q = 0.58;
            break;
        case 1: // bass: focused mono sub + warm low-passed analog body
            v.cutoff = 480.0 + 440.0 * vel;
            v.cutoffTarget = 210.0 + 150.0 * vel;
            v.cutoffCoef = coef(0.09);
            v.peak = 0.24 * vel;
            v.attack = coef(0.0025);
            v.sustain = 0.72;
            v.decay = coef(0.14);
            v.release = coef(0.024);
            v.q = 0.72;
            break;
        case 2: // melody: silky warm flute/celesta lead with subtle delayed vibrato
            v.cutoff = 2400.0 + 1100.0 * vel;
            v.cutoffTarget = 1250.0 + 450.0 * vel;
            v.cutoffCoef = coef(0.18);
            v.peak = 0.145 * vel;
            v.attack = coef(0.005);
            v.sustain = 0.64;
            v.decay = coef(0.18);
            v.release = coef(0.052);
            v.tineDecay = std::exp(-1.0 / (0.022 * sr_));
            v.q = 0.58;
            break;
        default: // arp: delicate kalimba / harp pluck with crisp harmonic transient
            v.cutoff = 3200.0 + 900.0 * vel;
            v.cutoffTarget = 1050.0;
            v.cutoffCoef = coef(0.055);
            v.peak = 0.088 * vel;
            v.attack = coef(0.0012);
            v.sustain = 0.10;
            v.decay = coef(0.085);
            v.release = coef(0.032);
            v.tineDecay = std::exp(-1.0 / (0.026 * sr_));
            v.q = 0.70;
            break;
        }
    }

    void noteOff(int role, int pitch) noexcept HBA_NONBLOCKING {
        for (auto& v : voices_)
            if (v.active && !v.released && v.role == role && v.pitch == pitch)
                v.released = true;
    }

    void releaseAll() noexcept HBA_NONBLOCKING {
        for (auto& v : voices_)
            v.released = true;
    }

    void drum(DrumKind kind, float velocity) noexcept HBA_NONBLOCKING {
        Drum* slot = &drums_[0];
        for (auto& d : drums_)
            if (!d.active) {
                slot = &d;
                break;
            }
        *slot = Drum{};
        slot->active = true;
        slot->kind = kind;
        slot->velocity = std::clamp(velocity, 0.0f, 1.0f);
    }

    // Adds `count` samples into left/right (which the caller has cleared or filled).
    void render(float* left, float* right, int count, float gain) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < count; ++i) {
            double chordL = 0.0, chordR = 0.0;
            double bassM = 0.0;
            double melL = 0.0, melR = 0.0;
            double arpL = 0.0, arpR = 0.0;
            for (auto& v : voices_) {
                if (!v.active)
                    continue;
                const double s = renderVoice(v);
                switch (v.role) {
                case 0:
                    chordL += s * v.gainL;
                    chordR += s * v.gainR;
                    break;
                case 1:
                    bassM += s;
                    break;
                case 2:
                    melL += s * v.gainL;
                    melR += s * v.gainR;
                    break;
                default:
                    arpL += s * v.gainL;
                    arpR += s * v.gainR;
                    break;
                }
            }
            // Per-bus high-pass filtering keeps chords, melody and arp cleanly out of the bass's low end.
            double l = chordHpL_.highpass(chordHpCoefs_, chordL) + bassM + melodyHpL_.highpass(melodyHpCoefs_, melL) +
                       arpHpL_.highpass(arpHpCoefs_, arpL);
            double r = chordHpR_.highpass(chordHpCoefs_, chordR) + bassM + melodyHpR_.highpass(melodyHpCoefs_, melR) +
                       arpHpR_.highpass(arpHpCoefs_, arpR);
            for (auto& d : drums_) {
                if (!d.active)
                    continue;
                const double s = renderDrum(d);
                l += s;
                r += s;
            }

            l = hba::dsp::softClip(l * gain);
            r = hba::dsp::softClip(r * gain);
            left[i] += static_cast<float>(l);
            right[i] += static_cast<float>(r);
        }
    }

  private:
    struct Voice {
        bool active = false;
        bool released = false;
        int role = 0;
        int pitch = 60;
        float velocity = 0.8f;
        double freq = 440.0;
        double phase[3]{};
        double vibPhase = 0.0;
        double env = 0.0;
        double tineEnv = 1.0;
        double tineDecay = 0.999;
        bool attacking = true;
        double peak = 0.05, sustain = 0.6, attack = 0.01, decay = 0.01, release = 0.01;
        double cutoff = 1000.0, cutoffTarget = 1000.0, cutoffCoef = 0.001, q = 0.7;
        double pan = 0.0;
        double gainL = 1.0;
        double gainR = 1.0;
        hba::dsp::SvfState filter;
        hba::dsp::SvfCoefs coefs{};
        double lastCoefsCutoff = -1.0;
        std::uint32_t age = 0;
    };
    struct Drum {
        bool active = false;
        DrumKind kind = DrumKind::kick;
        float velocity = 1.0f;
        double t = 0.0;
        double phase = 0.0;
        hba::dsp::SvfState filter;
    };

    double coef(double seconds) const noexcept HBA_NONBLOCKING { return hba::dsp::onePoleCoef(seconds, 1.0 / sr_); }

    double renderVoice(Voice& v) noexcept HBA_NONBLOCKING {
        ++v.age;
        if (v.released) {
            v.env += (0.0 - v.env) * v.release;
            if (v.env < kSilentEnv) {
                v.active = false;
                return 0.0;
            }
        } else if (v.attacking) {
            v.env += (v.peak * 1.05 - v.env) * v.attack;
            if (v.env >= v.peak) {
                v.env = v.peak;
                v.attacking = false;
            }
        } else {
            v.env += (v.peak * v.sustain - v.env) * v.decay;
        }
        v.cutoff += (v.cutoffTarget - v.cutoff) * v.cutoffCoef;
        double freq = v.freq;
        if (v.role == 2) { // subtle delayed vibrato on sustained melody notes
            const double ageSec = static_cast<double>(v.age) / sr_;
            const double vibDepth = std::clamp((ageSec - 0.16) * 4.5, 0.0, 1.0) * 0.0032; // ~5.5 cents
            v.vibPhase += 5.2 / sr_;
            if (v.vibPhase >= 1.0)
                v.vibPhase -= 1.0;
            freq *= 1.0 + vibDepth * std::sin(hba::dsp::kTwoPi * v.vibPhase);
        }
        const double inc = freq / sr_;
        double x = 0.0;
        switch (v.role) {
        case 0: { // warm Rhodes / electric piano
            const double p1 = hba::dsp::kTwoPi * v.phase[0];
            const double tine = std::sin(hba::dsp::kTwoPi * v.phase[2]) * 0.16 * v.velocity * v.tineEnv;
            x = 0.68 * std::sin(p1) + 0.21 * std::sin(hba::dsp::kTwoPi * v.phase[1]) + 0.06 * std::sin(3.0 * p1) + tine;
            v.tineEnv *= v.tineDecay;
            advance(v.phase[0], inc);
            advance(v.phase[1], inc * 2.0);
            advance(v.phase[2], inc * 7.0);
            break;
        }
        case 1: { // focused mono analog-sub bass
            const double sub = std::sin(hba::dsp::kTwoPi * v.phase[1]);
            const double body = hba::dsp::polyBlepSaw(v.phase[0], inc);
            x = std::tanh((0.78 * sub + 0.36 * body + 0.12 * std::sin(2.0 * hba::dsp::kTwoPi * v.phase[1])) * 1.15);
            advance(v.phase[0], inc);
            advance(v.phase[1], inc);
            break;
        }
        case 2: { // silky warm flute/celesta lead (zero square buzz)
            const double p1 = hba::dsp::kTwoPi * v.phase[0];
            const double chiff = std::sin(hba::dsp::kTwoPi * v.phase[2]) * 0.08 * v.tineEnv;
            x = 0.62 * std::sin(p1) + 0.30 * triangle(v.phase[1]) + 0.14 * std::sin(2.0 * p1) + chiff;
            v.tineEnv *= v.tineDecay;
            advance(v.phase[0], inc);
            advance(v.phase[1], inc);
            advance(v.phase[2], inc * 4.0);
            break;
        }
        default: { // delicate kalimba / harp pluck
            const double fund = std::sin(hba::dsp::kTwoPi * v.phase[0]);
            const double h2 = std::sin(hba::dsp::kTwoPi * v.phase[1]) * (0.14 + 0.20 * v.tineEnv);
            const double h3 = std::sin(hba::dsp::kTwoPi * v.phase[2]) * 0.15 * v.tineEnv;
            x = 0.72 * fund + h2 + h3;
            v.tineEnv *= v.tineDecay;
            advance(v.phase[0], inc);
            advance(v.phase[1], inc * 2.0);
            advance(v.phase[2], inc * 3.0);
            break;
        }
        }
        const double cut = std::min(v.cutoff, 0.42 * sr_);
        if (v.lastCoefsCutoff < 0.0 || std::abs(cut - v.lastCoefsCutoff) > 0.5) {
            v.coefs = hba::dsp::SvfCoefs::make(cut, v.q, sr_);
            v.lastCoefsCutoff = cut;
        }
        return v.filter.lowpass(v.coefs, x) * v.env;
    }

    // Subtle dry studio metronome (damped felt downbeat + clean woodblock ticks).
    double renderDrum(Drum& d) noexcept HBA_NONBLOCKING {
        const double t = d.t;
        d.t += 1.0 / sr_;
        double out = 0.0;
        switch (d.kind) {
        case DrumKind::kick: { // warm damped felt tap on bar 1
            const double f = 76.0 + 74.0 * std::exp(-t / 0.016);
            d.phase += f / sr_;
            out = std::sin(hba::dsp::kTwoPi * d.phase) * 0.16 * std::exp(-t / 0.032);
            if (t > 0.16)
                d.active = false;
            break;
        }
        case DrumKind::hat: { // gentle quarter-note woodblock tick (beats 2, 3, 4)
            d.phase += 1180.0 / sr_;
            const double env = std::exp(-t / 0.0095);
            const double knock = d.filter.bandpass(woodMidCoefs_, noise_.nextBipolar()) * 0.35 * std::exp(-t / 0.003);
            out = (std::sin(hba::dsp::kTwoPi * d.phase) * 0.09 + knock * 0.09) * env;
            if (t > 0.06)
                d.active = false;
            break;
        }
        case DrumKind::clap: { // crisp higher woodblock downbeat accent
            d.phase += 1740.0 / sr_;
            const double env = std::exp(-t / 0.011);
            const double knock = d.filter.bandpass(woodHighCoefs_, noise_.nextBipolar()) * 0.35 * std::exp(-t / 0.003);
            out = (std::sin(hba::dsp::kTwoPi * d.phase) * 0.11 + knock * 0.11) * env;
            if (t > 0.07)
                d.active = false;
            break;
        }
        }
        return out * d.velocity;
    }

    static double triangle(double phase) noexcept HBA_NONBLOCKING { return 1.0 - 4.0 * std::abs(phase - 0.5); }
    static void advance(double& phase, double inc) noexcept HBA_NONBLOCKING {
        phase += inc;
        if (phase >= 1.0)
            phase -= 1.0;
    }

    double sr_ = 48000.0;
    hba::dsp::SvfCoefs chordHpCoefs_ = hba::dsp::SvfCoefs::make(150.0, 0.707, 48000.0);
    hba::dsp::SvfCoefs melodyHpCoefs_ = hba::dsp::SvfCoefs::make(260.0, 0.707, 48000.0);
    hba::dsp::SvfCoefs arpHpCoefs_ = hba::dsp::SvfCoefs::make(340.0, 0.707, 48000.0);
    hba::dsp::SvfCoefs woodMidCoefs_ = hba::dsp::SvfCoefs::make(1400.0, 1.8, 48000.0);
    hba::dsp::SvfCoefs woodHighCoefs_ = hba::dsp::SvfCoefs::make(1950.0, 1.8, 48000.0);
    hba::dsp::SvfState chordHpL_, chordHpR_, melodyHpL_, melodyHpR_, arpHpL_, arpHpR_;
    std::array<Voice, kVoices> voices_{};
    std::array<Drum, kDrums> drums_{};
    std::uint32_t counter_ = 0;
    hba::dsp::XorShift32 noise_{0x6a09e667u};
};

} // namespace lg
