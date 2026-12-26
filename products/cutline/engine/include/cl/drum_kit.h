// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Cutline's kit as it sounds: a voice per lane playing cl/kit.h's formulas, and the bus they play through (the
// filter, Drive, Glue, Pump and the two shelves). The engine strikes a lane with the voice as the hit plays it
// (cl::voiceAtHit), the hit picture renders one voice alone, and the random kits render it to measure its level.
// Pure C++20, zero allocation after prepare(), [[clang::nonblocking]].
#pragma once

#include "cl/engine.h"
#include "cl/kit.h"
#include "cl/params.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/biquad.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/oscillator.h>
#include <hba/dsp/random.h>
#include <hba/dsp/svf.h>

#include <hba/dsp/filter_response.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>

namespace cl {

// One hit of one voice, from its strike until it has fallen silent (or was faded out by a retrigger or a choke).
class DrumVoice {
  public:
    static constexpr double kSilent = kit::kSilent;
    // How fast a retriggered or choked hit fades: 3 ms and 6 ms time constants.
    static constexpr double kStealSeconds = 0.003;
    static constexpr double kChokeSeconds = 0.006;

    bool active() const noexcept HBA_NONBLOCKING { return active_; }
    bool filtered() const noexcept HBA_NONBLOCKING { return voice_.filter; }
    int output() const noexcept HBA_NONBLOCKING { return output_; }

    void start(const kit::Voice& v, double velocity, double sampleRate, std::uint32_t seed,
               int output = 0) noexcept HBA_NONBLOCKING {
        voice_ = v;
        output_ = std::clamp(output, 0, kit::kVoiceCount);
        fs_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
        noiseScale_ = hba::dsp::noiseRateScale(fs_);
        active_ = true;
        n_ = 0;
        fade_ = 1.0;
        fadeCoef_ = 1.0;
        gain_ = kit::levelGain(v) * kit::velocityGain(velocity) * engineGain(v.engine);
        kit::panGains(v.pan, panL_, panR_);
        env_ = 1.0;
        envCoef_ = std::exp(-1.0 / (kit::decayTau(v.decayMs) * fs_));
        fall_ = 1.0;
        fallCoef_ = std::exp(-1.0 / (std::max(v.sweepMs, kit::kSweepTimeMinMs) * 0.001 * fs_));
        noise_.seed(seed | 1u);
        noise2_.seed((seed * 2654435761u) | 1u);
        switch (v.engine) {
        case kit::Engine::oscillator:
            startOscillator();
            break;
        case kit::Engine::resonator:
            startResonator();
            break;
        case kit::Engine::noise:
            startNoise();
            break;
        case kit::Engine::metal:
            startMetal();
            break;
        case kit::Engine::clap:
            startClap();
            break;
        }
    }

    // A new hit on the same lane: this one fades out quickly under it.
    void steal() noexcept HBA_NONBLOCKING {
        if (active_)
            fadeCoef_ = std::min(fadeCoef_, std::exp(-1.0 / (kStealSeconds * fs_)));
    }
    // The closed hat cuts the open one.
    void choke() noexcept HBA_NONBLOCKING {
        if (active_)
            fadeCoef_ = std::min(fadeCoef_, std::exp(-1.0 / (kChokeSeconds * fs_)));
    }
    void stop() noexcept HBA_NONBLOCKING { active_ = false; }

    // One sample, added to `l` and `r`.
    void render(double& l, double& r) noexcept HBA_NONBLOCKING {
        if (!active_)
            return;
        const double t = static_cast<double>(n_) / fs_;
        const double rise = std::min(1.0, t / kit::kAttackSeconds);
        double left = 0.0, right = 0.0;
        switch (voice_.engine) {
        case kit::Engine::oscillator:
            left = right = renderOscillator();
            break;
        case kit::Engine::resonator:
            left = right = renderResonator();
            break;
        case kit::Engine::noise:
            left = right = renderNoise();
            break;
        case kit::Engine::metal:
            left = right = renderMetal();
            break;
        case kit::Engine::clap:
            renderClap(t, left, right);
            break;
        }
        const double g = gain_ * fade_ * rise;
        l += left * g * panL_;
        r += right * g * panR_;
        if (voice_.engine != kit::Engine::clap || t >= tailStart_) // a clap's decay counts from its tail
            env_ *= envCoef_;
        fall_ *= fallCoef_;
        fade_ *= fadeCoef_;
        ++n_;
        if (env_ * fade_ < kSilent && t > kit::kAttackSeconds)
            active_ = false;
    }

    // How each engine's raw output is scaled: each default voice of the engine (kit::kDefaultKit) at 0 dB peaks near
    // -1 dBFS alone.
    static constexpr double engineGain(kit::Engine e) noexcept {
        switch (e) {
        case kit::Engine::oscillator:
            return 0.71;
        case kit::Engine::resonator:
            return 0.65;
        case kit::Engine::noise:
            return 1.0;
        case kit::Engine::metal:
            return 2.75;
        case kit::Engine::clap:
            return 1.4;
        }
        return 1.0;
    }

  private:
    static constexpr double kTwoPi = 6.283185307179586;

    double pitchNow() const noexcept HBA_NONBLOCKING {
        const double hz = voice_.pitchHz * std::exp2(voice_.sweepSt * fall_ / 12.0);
        return std::clamp(hz, 1.0, 0.45 * fs_);
    }

    // ---- Oscillator
    void startOscillator() noexcept HBA_NONBLOCKING {
        phase_ = 0.0;
        fmPhase_ = 0.0;
        drive_ = kit::oscillatorDrive(voice_.character);
        driveNorm_ = 1.0 / std::tanh(drive_);
        fmIndex_ = kit::oscillatorFmIndex(voice_.toneA);
        fmEnv_ = 1.0;
        fmCoef_ = std::exp(-3.0 / (kit::decayTau(voice_.decayMs) * fs_));
        click_ = voice_.toneB;
        clickEnv_ = 1.0;
        clickCoef_ = std::exp(-1.0 / (kit::kClickTau * fs_));
        clickCoefs_ = hba::dsp::SvfCoefs::make(kit::kClickHighpassHz, 0.7071, fs_);
        svfA_.reset();
        shaper_.reset();
    }
    double renderOscillator() noexcept HBA_NONBLOCKING {
        const double hz = pitchNow();
        const double mod = fmIndex_ * fmEnv_ * std::sin(kTwoPi * fmPhase_);
        const double s = std::sin(kTwoPi * phase_ + mod);
        double y = s;
        if (voice_.character > 0.0)
            y = shaper_.process(drive_ * s) * driveNorm_;
        phase_ += hz / fs_;
        phase_ -= std::floor(phase_);
        fmPhase_ += kit::kOscillatorFmRatio * hz / fs_;
        fmPhase_ -= std::floor(fmPhase_);
        fmEnv_ *= fmCoef_;
        double out = y * env_;
        if (click_ > 0.0 && clickEnv_ > kSilent) {
            out += 1.6 * click_ * clickEnv_ * svfA_.highpass(clickCoefs_, noise_.nextBipolar() * noiseScale_);
            clickEnv_ *= clickCoef_;
        }
        return out;
    }

    // ---- Resonator
    struct ModeState {
        double re = 0.0, im = 0.0;
        double c = 1.0, s = 0.0; // r cos w, r sin w
        double r = 0.0;
        double ratio = 1.0;
        double weight = 0.0;
    };
    void startResonator() noexcept HBA_NONBLOCKING {
        const kit::Modes modes = kit::resonatorModes(voice_.character, voice_.toneA);
        const double tau = kit::decayTau(voice_.decayMs);
        modeCount_ = 0;
        for (const auto& m : modes) {
            auto& st = modes_[static_cast<std::size_t>(modeCount_)];
            st = {};
            st.ratio = m.ratio;
            st.weight = m.weight;
            st.r = std::exp(-1.0 / (std::max(tau * m.tauScale, 0.002) * fs_));
            ++modeCount_;
        }
        retuneModes();
        pulseLength_ =
            std::max(1, static_cast<int>(std::lround(kit::malletSeconds(voice_.toneB, voice_.pitchHz) * fs_)));
        pulseNorm_ = 2.0 / static_cast<double>(pulseLength_);
    }
    void retuneModes() noexcept HBA_NONBLOCKING {
        const double f0 = pitchNow();
        for (int k = 0; k < modeCount_; ++k) {
            auto& m = modes_[static_cast<std::size_t>(k)];
            const double hz = f0 * m.ratio;
            if (hz >= 0.45 * fs_) {
                m.c = 0.0;
                m.s = 0.0;
                continue;
            }
            const double w = kTwoPi * hz / fs_;
            m.c = m.r * std::cos(w);
            m.s = m.r * std::sin(w);
        }
    }
    double renderResonator() noexcept HBA_NONBLOCKING {
        if (voice_.sweepSt != 0.0 && (n_ & 15) == 0 && fall_ > 1.0e-4)
            retuneModes();
        double x = 0.0;
        if (n_ < pulseLength_)
            x = pulseNorm_ * 0.5 *
                (1.0 - std::cos(kTwoPi * (static_cast<double>(n_) + 0.5) / static_cast<double>(pulseLength_)));
        double out = 0.0;
        for (int k = 0; k < modeCount_; ++k) {
            auto& m = modes_[static_cast<std::size_t>(k)];
            const double re = m.c * m.re - m.s * m.im + x;
            const double im = m.s * m.re + m.c * m.im;
            m.re = re;
            m.im = im;
            out += m.weight * im;
        }
        // The modes carry their own decays (the lowest the envelope's); the envelope only says when the hit ends.
        return out;
    }

    // ---- Noise
    void startNoise() noexcept HBA_NONBLOCKING {
        phase_ = 0.0;
        bodyEnv_ = 1.0;
        bodyCoef_ = std::exp(-1.0 / (kit::decayTau(voice_.decayMs) * kit::kNoiseBodyDecayShare * fs_));
        snapEnv_ = 1.0;
        snapCoef_ =
            std::exp(-1.0 / (std::max(kit::decayTau(voice_.decayMs) * kit::kSnapDecayShare, kit::kSnapMinTau) * fs_));
        snapCoefs_ = hba::dsp::SvfCoefs::make(std::min(kit::kSnapHighpassHz, 0.45 * fs_), 0.7071, fs_);
        svfA_.reset();
        svfB_.reset();
        updateNoiseBand();
    }
    void updateNoiseBand() noexcept HBA_NONBLOCKING {
        const double hz = std::clamp(kit::noiseColorHz(voice_.character) * std::exp2(voice_.sweepSt * fall_ / 12.0),
                                     40.0, 0.45 * fs_);
        bandCoefs_ = hba::dsp::SvfCoefs::make(hz, 0.9, fs_);
        // Equal loudness across the band: white noise through a band hz / 0.9 wide.
        bandNorm_ = std::sqrt(std::clamp(0.5 * fs_ / (hz / 0.9), 1.0, 400.0)) * 0.35;
    }
    double renderNoise() noexcept HBA_NONBLOCKING {
        if (voice_.sweepSt != 0.0 && (n_ & 7) == 0 && fall_ > 1.0e-4)
            updateNoiseBand();
        const double body = voice_.toneA;
        const double hz = pitchNow();
        const double tone = std::sin(kTwoPi * phase_) * bodyEnv_;
        phase_ += hz / fs_;
        phase_ -= std::floor(phase_);
        bodyEnv_ *= bodyCoef_;
        const double snap = voice_.toneB;
        const double white = noise_.nextBipolar();
        const double n = svfA_.bandpass(bandCoefs_, white) * bandNorm_ * env_ * (1.0 - 0.6 * snap);
        const double crack = svfB_.highpass(snapCoefs_, white) * noiseScale_ * snapEnv_ * snap * 1.6;
        snapEnv_ *= snapCoef_;
        return body * 1.1 * tone + (1.0 - 0.7 * body) * (n + crack);
    }

    // ---- Metal
    void startMetal() noexcept HBA_NONBLOCKING {
        metalPhase_ = {0.0, 0.31, 0.62, 0.13, 0.47, 0.81};
        svfA_.reset();
        svfB_.reset();
        updateMetalBand();
    }
    void updateMetalBand() noexcept HBA_NONBLOCKING {
        const double centre = std::clamp(pitchNow() * kit::metalColorRatio(voice_.character), 200.0, 0.45 * fs_);
        bandCoefs_ = hba::dsp::SvfCoefs::make(centre, kit::metalQ(voice_.toneA), fs_);
        highCoefs_ = hba::dsp::SvfCoefs::make(std::max(150.0, 0.5 * centre), 0.7071, fs_);
    }
    double renderMetal() noexcept HBA_NONBLOCKING {
        if (voice_.sweepSt != 0.0 && (n_ & 7) == 0 && fall_ > 1.0e-4)
            updateMetalBand();
        const double hz = pitchNow();
        double sum = 0.0;
        for (std::size_t i = 0; i < metalPhase_.size(); ++i) {
            const double inc = std::min(hz * kit::kMetalRatios[i] / fs_, 0.45);
            sum += hba::dsp::polyBlepPulse(metalPhase_[i], inc, 0.5);
            metalPhase_[i] += inc;
            metalPhase_[i] -= std::floor(metalPhase_[i]);
        }
        const double noiseMix = voice_.toneB;
        const double x = (1.0 - 0.6 * noiseMix) * sum / 6.0 + noiseMix * 0.9 * noise_.nextBipolar() * noiseScale_;
        const double band = svfA_.bandpass(bandCoefs_, x) * std::sqrt(kit::metalQ(voice_.toneA));
        return svfB_.highpass(highCoefs_, band) * env_;
    }

    // ---- Clap
    void startClap() noexcept HBA_NONBLOCKING {
        svfA_.reset();
        svfB_.reset();
        updateClapBand();
        spacing_ = kit::clapSpacingSeconds(voice_.character);
        tailStart_ = kit::clapTailStart(voice_);
    }
    void updateClapBand() noexcept HBA_NONBLOCKING {
        const double hz = std::clamp(pitchNow(), 200.0, 0.45 * fs_);
        bandCoefs_ = hba::dsp::SvfCoefs::make(hz, 1.6, fs_);
    }
    void renderClap(double t, double& l, double& r) noexcept HBA_NONBLOCKING {
        if (voice_.sweepSt != 0.0 && (n_ & 7) == 0 && fall_ > 1.0e-4)
            updateClapBand();
        double e = 0.0;
        double side = 0.0;
        if (t < tailStart_) {
            const int k = static_cast<int>(std::floor(t / spacing_));
            e = std::exp(-(t - static_cast<double>(k) * spacing_) / kit::kClapBurstTau);
            side = (k % 2 == 0 ? 1.0 : -1.0) * voice_.toneB;
        } else {
            const double since = t - tailStart_;
            e = 0.35 * std::exp(-since / kit::kClapBurstTau) + 0.65 * std::exp(-since / kit::decayTau(voice_.decayMs));
        }
        const double a = svfA_.bandpass(bandCoefs_, noise_.nextBipolar() * noiseScale_);
        const double b = svfB_.bandpass(bandCoefs_, noise2_.nextBipolar() * noiseScale_);
        const double w = 0.5 * voice_.toneB;
        const double mid = 2.2 * e;
        // Bursts alternate sides by Width; the tail is two noises, decorrelated by Width.
        if (t < tailStart_) {
            l = a * mid * (1.0 + side * 0.5);
            r = a * mid * (1.0 - side * 0.5);
        } else {
            l = mid * ((1.0 - w) * a + w * b);
            r = mid * ((1.0 - w) * a - w * b);
        }
    }

    kit::Voice voice_{};
    int output_ = 0;
    double fs_ = 48000.0;
    bool active_ = false;
    int n_ = 0;
    double gain_ = 0.0, panL_ = 1.0, panR_ = 1.0;
    double env_ = 0.0, envCoef_ = 0.0;
    double fall_ = 0.0, fallCoef_ = 0.0;
    double fade_ = 1.0, fadeCoef_ = 1.0;
    hba::dsp::Lcg32 noise_{0x1234567u};
    hba::dsp::Lcg32 noise2_{0x7654321u};
    hba::dsp::SvfState svfA_{}, svfB_{};
    hba::dsp::SvfCoefs bandCoefs_{}, highCoefs_{};

    // Oscillator
    double phase_ = 0.0, fmPhase_ = 0.0, drive_ = 1.0, driveNorm_ = 1.0, fmIndex_ = 0.0, fmEnv_ = 0.0, fmCoef_ = 0.0;
    double click_ = 0.0, clickEnv_ = 0.0, clickCoef_ = 0.0, noiseScale_ = 1.0;
    hba::dsp::SvfCoefs clickCoefs_{}, snapCoefs_{};
    hba::dsp::Adaa1<hba::dsp::TanhShaper> shaper_{};
    // Resonator
    std::array<ModeState, hba::dsp::kModalModes> modes_{};
    int modeCount_ = 0;
    int pulseLength_ = 1;
    double pulseNorm_ = 1.0;
    // Noise
    double bodyEnv_ = 0.0, bodyCoef_ = 0.0, snapEnv_ = 0.0, snapCoef_ = 0.0, bandNorm_ = 1.0;
    // Metal
    std::array<double, 6> metalPhase_{};
    // Clap
    double spacing_ = 0.01, tailStart_ = 0.0;
};

// The bus as it plays: what cl::Params sets of it, read once a block.
struct BusSettings {
    kit::BusFilter filter = kit::BusFilter::lp24;
    double cutoffHz = 20000.0;
    double resonance = 0.0;
    double drive = 0.0;
    double glue = 0.0;
    double pump = 0.0;
    double lowHz = 90.0, lowDb = 0.0, highHz = 8000.0, highDb = 0.0;
};

inline BusSettings busOf(const Params& p) noexcept HBA_NONBLOCKING {
    BusSettings b;
    b.filter = static_cast<kit::BusFilter>(std::clamp(p.choice(ParamId::busFilter), 0, kit::kBusFilterCount - 1));
    b.cutoffHz = static_cast<double>(p[ParamId::busCutoff]);
    b.resonance = static_cast<double>(p[ParamId::busResonance]);
    b.drive = static_cast<double>(p[ParamId::busDrive]);
    b.glue = static_cast<double>(p[ParamId::busGlue]);
    b.pump = static_cast<double>(p[ParamId::busPump]);
    b.lowHz = static_cast<double>(p[ParamId::eqLowHz]);
    b.lowDb = static_cast<double>(p[ParamId::eqLowDb]);
    b.highHz = static_cast<double>(p[ParamId::eqHighHz]);
    b.highDb = static_cast<double>(p[ParamId::eqHighDb]);
    return b;
}

constexpr hba::dsp::FilterModel busFilterModel(kit::BusFilter f) noexcept {
    switch (f) {
    case kit::BusFilter::lp24:
        return hba::dsp::FilterModel::ladder24;
    case kit::BusFilter::lp12:
        return hba::dsp::FilterModel::lp12;
    case kit::BusFilter::hp24:
        return hba::dsp::FilterModel::hp24;
    case kit::BusFilter::hp12:
        return hba::dsp::FilterModel::hp12;
    case kit::BusFilter::bp12:
        return hba::dsp::FilterModel::bp12;
    case kit::BusFilter::comb:
        return hba::dsp::FilterModel::combPos;
    case kit::BusFilter::vowel:
        return hba::dsp::FilterModel::vowel;
    }
    return hba::dsp::FilterModel::ladder24;
}

// What Glue's make-up and Drive add to a quiet sine at every frequency (dB).
inline double busLiftDb(const BusSettings& bus) {
    double lift = bus.glue > 0.0 ? kit::glueMakeupDb(bus.glue) : 0.0;
    if (bus.drive > 0.0) // a quiet sine meets tanh where it is straight: the drive's gain times its make-up
        lift += 20.0 * std::log10(kit::driveGain(bus.drive) * kit::driveMakeup(bus.drive));
    return lift;
}

// A quiet sine's gain through the bus at `hz`, Pump at rest and under Glue's threshold: the filter when `filtered` (a
// voice with Filter on), busLiftDb, then the two shelves; from the coefficients the bus runs. The Bus page draws it.
inline double busGainDb(const BusSettings& bus, double hz, double sampleRate, bool filtered) {
    std::complex<double> h{1.0, 0.0};
    if (filtered) {
        hba::dsp::FilterSpec spec;
        spec.model = busFilterModel(bus.filter);
        spec.res = std::clamp(bus.resonance, 0.0, 1.0);
        spec.cutoffHz = std::clamp(bus.cutoffHz, 20.0, 20000.0);
        const auto rate = hba::dsp::FilterRate::make(sampleRate);
        hba::dsp::FilterCoefs coefs;
        coefs.set(spec, rate);
        h *= hba::dsp::filterResponse(coefs, hz);
    }
    const std::complex<double> z1 = std::polar(1.0, -2.0 * 3.141592653589793 * hz / sampleRate), z2 = z1 * z1;
    const auto biquad = [z1, z2](const hba::dsp::BiquadCoefs& c) {
        return (c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2);
    };
    if (bus.lowDb != 0.0)
        h *= biquad(hba::dsp::BiquadCoefs::lowShelf(bus.lowHz, 0.9, bus.lowDb, sampleRate));
    if (bus.highDb != 0.0)
        h *= biquad(
            hba::dsp::BiquadCoefs::highShelf(std::min(bus.highHz, 0.45 * sampleRate), 0.9, bus.highDb, sampleRate));
    if (bus.drive > 0.0) // the drive's first-order antialiasing, which where tanh is straight averages each sample
                         // with the one before
        h *= 0.5 * (1.0 + z1);
    return 20.0 * std::log10(std::max(std::abs(h), 1.0e-12)) + busLiftDb(bus);
}

// The eight lanes' voices and the bus. Each lane has two voice slots, so a retrigger fades the ringing hit under the
// new one instead of cutting it.
class DrumKit {
  public:
    static constexpr int kClosedHat = 4;
    static constexpr int kOpenHat = 5;
    static constexpr int kKick = 0;
    // The bus (the filter, the shelves) runs on this long after the last voice ends, so nothing it rings is cut.
    static constexpr double kBusRingSeconds = 0.5;
    static constexpr double kFilterFadeSeconds = 0.03;

    // Allocates (the comb filter's delay line): off the audio thread.
    void prepare(double sampleRate) {
        fs_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
        rate_ = hba::dsp::FilterRate::make(fs_);
        filterL_.prepare(fs_);
        filterR_.prepare(fs_);
        smoothCoef_ = std::exp(-1.0 / (0.010 * fs_));
        glueAttack_ = std::exp(-1.0 / (0.010 * fs_));
        glueRelease_ = std::exp(-1.0 / (0.120 * fs_));
        gainCoef_ = std::exp(-1.0 / (0.010 * fs_));
        glideCoef_ = std::exp(-1.0 / (0.001 * fs_));
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& lane : slots_)
            for (auto& v : lane)
                v.stop();
        resetFilter();
        filterQuiet_ = 0;
        driveL_.reset();
        driveR_.reset();
        lowL_ = lowR_ = highL_ = highR_ = {};
        glueEnv_ = 0.0;
        quiet_ = 0;
        sinceKick_ = -1.0;
        kickVelocity_ = 0.0;
        cutoff_ = -1.0;
        gain_ = 0.0;
        duck_ = filterFade_ = 1.0;
        seed_ = 0x2545F491u;
    }

    void trigger(int lane, const kit::Voice& voice, double velocity, int output = 0) noexcept HBA_NONBLOCKING {
        if (lane < 0 || lane >= kit::kVoiceCount)
            return;
        auto& pair = slots_[static_cast<std::size_t>(lane)];
        int pick = pair[0].active() ? 1 : 0;
        if (pair[0].active() && pair[1].active())
            pick = next_[static_cast<std::size_t>(lane)];
        pair[static_cast<std::size_t>(1 - pick)].steal();
        seed_ = seed_ * 1664525u + 1013904223u;
        pair[static_cast<std::size_t>(pick)].start(voice, velocity, fs_, seed_, output);
        next_[static_cast<std::size_t>(lane)] = 1 - pick;
        if (lane == kClosedHat)
            for (auto& v : slots_[static_cast<std::size_t>(kOpenHat)])
                v.choke();
        if (lane == kKick) {
            sinceKick_ = 0.0;
            kickVelocity_ = velocity;
        }
    }

    bool active() const noexcept HBA_NONBLOCKING {
        for (const auto& lane : slots_)
            for (const auto& v : lane)
                if (v.active())
                    return true;
        return false;
    }

    // Adds `numSamples` of the kit through the bus into `left` and `right`, its gain gliding to `gain` (10 ms).
    // Voices whose output targets a connected stereo aux bus in `aux` render dry (scaled by the same gain) straight
    // into that bus; disabled aux buses fall back to Main. A kit turned down to nothing stops every voice.
    void render(const BusSettings& bus, double gain, float* left, float* right, int numSamples,
                const AuxOutputs* aux = nullptr) noexcept HBA_NONBLOCKING {
        if (gain <= 0.0 && gain_ < 1.0e-5) {
            if (active())
                reset();
            return;
        }
        setBus(bus);
        const double driveG = kit::driveGain(bus.drive);
        const double driveNorm = kit::driveMakeup(bus.drive);
        const double threshold = std::pow(10.0, kit::glueThresholdDb(bus.glue) / 20.0);
        const double ratio = kit::glueRatio(bus.glue);
        const double makeup = std::pow(10.0, kit::glueMakeupDb(bus.glue) / 20.0);
        const double step = 1.0 / fs_;
        // Silent, the level moves at once: nothing plays to glide, and the next hit comes in at its own level.
        if (quiet_ <= 0)
            gain_ = gain;
        if (!active() && quiet_ <= 0)
            return;
        for (int i = 0; i < numSamples; ++i) {
            double fl = 0.0, fr = 0.0, dl = 0.0, dr = 0.0;
            std::array<double, kit::kVoiceCount> auxL{}, auxR{};
            // The duck glides over a millisecond, into the kick's hit and out of a retrigger, so no tail is cut.
            const double duckTarget = kit::pumpGain(bus.pump, sinceKick_, kickVelocity_);
            duck_ = duckTarget + (duck_ - duckTarget) * glideCoef_;
            const double duck = duck_;
            bool anySounding = false, filtering = false, auxActive = false;
            for (int lane = 0; lane < kit::kVoiceCount; ++lane) {
                double l = 0.0, r = 0.0, lf = 0.0, rf = 0.0;
                for (auto& v : slots_[static_cast<std::size_t>(lane)]) {
                    if (!v.active())
                        continue;
                    anySounding = true;
                    const int out = v.output();
                    if (aux != nullptr && out > 0 && out <= kit::kVoiceCount) {
                        const auto idx = static_cast<std::size_t>(out - 1);
                        if ((*aux)[idx].left != nullptr && (*aux)[idx].right != nullptr) {
                            auxActive = true;
                            v.render(auxL[idx], auxR[idx]);
                            continue;
                        }
                    }
                    if (v.filtered()) {
                        filtering = true;
                        v.render(lf, rf);
                    } else {
                        v.render(l, r);
                    }
                }
                const double g = lane == kKick ? 1.0 : duck;
                dl += l * g;
                dr += r * g;
                fl += lf * g;
                fr += rf * g;
            }
            if (sinceKick_ >= 0.0)
                sinceKick_ += step;
            const int ring = static_cast<int>(kBusRingSeconds * fs_);
            quiet_ = anySounding ? ring : quiet_ - 1;
            cutoff_ = cutoffTarget_ + (cutoff_ - cutoffTarget_) * smoothCoef_;
            double l = dl, r = dr;
            // The filter runs only while a voice plays into it (and rings on after): its ladders have a noise floor of
            // their own, which no unfiltered kit should carry.
            if (filtering && filterQuiet_ <= 0)
                resetFilter();
            filterQuiet_ = filtering ? ring : filterQuiet_ - 1;
            if (filterQuiet_ > 0) {
                if ((i & 15) == 0) {
                    spec_.cutoffHz = cutoff_;
                    coefs_.set(spec_, rate_);
                }
                // Over the ring's last 30 ms its output fades out, so a resonance still singing is not cut dead.
                const double fadeTarget = std::min(1.0, static_cast<double>(filterQuiet_) / (kFilterFadeSeconds * fs_));
                // Down it follows the ramp to zero exactly; back up (a voice sent while it fades) it glides.
                filterFade_ =
                    fadeTarget <= filterFade_ ? fadeTarget : fadeTarget + (filterFade_ - fadeTarget) * glideCoef_;
                l += filterL_.process(coefs_, fl, -1.0) * filterFade_;
                r += filterR_.process(coefs_, fr, 1.0) * filterFade_;
            }
            if (bus.drive > 0.0) {
                l = driveL_.process(driveG * l) * driveNorm;
                r = driveR_.process(driveG * r) * driveNorm;
            }
            if (bus.glue > 0.0) {
                const double level = std::max(std::abs(l), std::abs(r));
                glueEnv_ = level > glueEnv_ ? level + (glueEnv_ - level) * glueAttack_
                                            : level + (glueEnv_ - level) * glueRelease_;
                double g = makeup;
                if (glueEnv_ > threshold)
                    g *= std::pow(glueEnv_ / threshold, 1.0 / ratio - 1.0);
                l *= g;
                r *= g;
            }
            if (bus.lowDb != 0.0) {
                l = lowL_.process(lowCoefs_, l);
                r = lowR_.process(lowCoefs_, r);
            }
            if (bus.highDb != 0.0) {
                l = highL_.process(highCoefs_, l);
                r = highR_.process(highCoefs_, r);
            }
            gain_ = gain + (gain_ - gain) * gainCoef_;
            left[i] += static_cast<float>(l * gain_);
            right[i] += static_cast<float>(r * gain_);
            if (auxActive) {
                for (std::size_t b = 0; b < kit::kVoiceCount; ++b) {
                    const auto& dst = (*aux)[b];
                    if (dst.left != nullptr && dst.right != nullptr && (auxL[b] != 0.0 || auxR[b] != 0.0)) {
                        dst.left[i] += static_cast<float>(auxL[b] * gain_);
                        dst.right[i] += static_cast<float>(auxR[b] * gain_);
                    }
                }
            }
        }
    }

  private:
    void resetFilter() noexcept HBA_NONBLOCKING {
        filterL_.reset(0x23456789u);
        filterR_.reset(0x9E3779B9u);
        spec_.cutoffHz = cutoff_ > 0.0 ? cutoff_ : cutoffTarget_;
        coefs_.set(spec_, rate_);
    }

    void setBus(const BusSettings& bus) noexcept HBA_NONBLOCKING {
        spec_.model = busFilterModel(bus.filter);
        spec_.res = std::clamp(bus.resonance, 0.0, 1.0);
        cutoffTarget_ = std::clamp(bus.cutoffHz, 20.0, 20000.0);
        if (cutoff_ < 0.0) {
            cutoff_ = cutoffTarget_;
            spec_.cutoffHz = cutoff_;
            coefs_.set(spec_, rate_);
        }
        if (bus.lowHz != lowHz_ || bus.lowDb != lowDb_) {
            lowHz_ = bus.lowHz;
            lowDb_ = bus.lowDb;
            lowCoefs_ = hba::dsp::BiquadCoefs::lowShelf(lowHz_, 0.9, lowDb_, fs_);
        }
        if (bus.highHz != highHz_ || bus.highDb != highDb_) {
            highHz_ = bus.highHz;
            highDb_ = bus.highDb;
            highCoefs_ = hba::dsp::BiquadCoefs::highShelf(std::min(highHz_, 0.45 * fs_), 0.9, highDb_, fs_);
        }
    }

    double fs_ = 48000.0;
    std::array<std::array<DrumVoice, 2>, kit::kVoiceCount> slots_{};
    std::array<int, kit::kVoiceCount> next_{};
    std::uint32_t seed_ = 0x2545F491u;
    double sinceKick_ = -1.0;
    double kickVelocity_ = 0.0;

    hba::dsp::FilterRate rate_{};
    hba::dsp::FilterSpec spec_{};
    hba::dsp::FilterCoefs coefs_{};
    hba::dsp::Filter filterL_{}, filterR_{};
    double cutoff_ = -1.0, cutoffTarget_ = 20000.0, smoothCoef_ = 0.99;
    int quiet_ = 0, filterQuiet_ = 0;
    double filterFade_ = 1.0, duck_ = 1.0, glideCoef_ = 0.98;
    double gain_ = 0.0, gainCoef_ = 0.99;
    hba::dsp::Adaa1<hba::dsp::TanhShaper> driveL_{}, driveR_{};
    double glueEnv_ = 0.0, glueAttack_ = 0.0, glueRelease_ = 0.0;
    hba::dsp::BiquadCoefs lowCoefs_{}, highCoefs_{};
    hba::dsp::BiquadState lowL_{}, lowR_{}, highL_{}, highR_{};
    double lowHz_ = -1.0, lowDb_ = 0.0, highHz_ = -1.0, highDb_ = 0.0;
};

} // namespace cl
