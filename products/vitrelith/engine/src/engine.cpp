// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Vitrelith 12-voice polyphonic Physical-Modeling, VPM & Formant-Exciter Synthesizer Engine.
#include "vt/engine.h"

#include "chamber.h"
#include "vt/preset.h"
#include "formant_filter.h"
#include "modal_body.h"
#include "waveguide.h"

#include <hba/core/motion.h>
#include <hba/dsp/adsr.h>
#include <hba/dsp/control.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/last_value.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/member_notes.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/random.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace vt {

namespace {

inline constexpr int kAudition = hba::dsp::MemberNotes::kAudition;
inline constexpr int kMaxUnison = 5;
inline constexpr int kControlBlock = 32;
inline constexpr int kSpecFftSize = 256;
// Every playing voice, and after them as many places for the ring a new strike takes the place of.
inline constexpr int kVoiceSlots = 2 * kMaxVoices;
// The old ring goes as the new strike comes in: over the attack, but never so fast it clicks or so slow it lingers.
inline constexpr double kRingOutMinMs = 4.0;
inline constexpr double kRingOutMaxMs = 25.0;

inline int nextPow2(int n) noexcept {
    int p = 64;
    while (p < n)
        p <<= 1;
    return p;
}

inline double wrapPhase01(double p) noexcept HBA_NONBLOCKING {
    p -= std::floor(p);
    return p;
}

inline constexpr std::array<std::array<double, kMaxUnison>, 4> kUnisonDetuneTable{{
    {0.0, 0.0, 0.0, 0.0, 0.0},
    {-0.65, 0.65, 0.0, 0.0, 0.0},
    {-1.0, 0.0, 1.0, 0.0, 0.0},
    {-1.0, -0.46, 0.0, 0.46, 1.0},
}};

inline constexpr std::array<std::array<double, kMaxUnison>, 4> kUnisonPanTable{{
    {0.0, 0.0, 0.0, 0.0, 0.0},
    {-0.65, 0.65, 0.0, 0.0, 0.0},
    {-0.80, 0.0, 0.80, 0.0, 0.0},
    {-0.90, -0.45, 0.0, 0.45, 0.90},
}};

// Precomputed 32-sample chunk coefficients for exponential ADSR envelopes.
struct AdsrCoefs {
    double atk = 0.01;
    double dec = 0.001;
    double sus = 0.7;
    double susSmooth = 0.001;
    double rel = 0.001;
};

inline AdsrCoefs makeAdsrCoefs(double sr, double atkMs, double decMs, double sus,
                               double relMs) noexcept HBA_NONBLOCKING {
    const double fs = std::max(8000.0, sr);
    AdsrCoefs c{};
    c.atk = 1.0 - std::exp(-1.6094379124341003 / (std::max(0.0005, atkMs * 0.001) * fs));
    c.dec = 1.0 - std::exp(-4.605170185988091 / (std::max(0.005, decMs * 0.001) * fs));
    c.sus = std::clamp(sus, 0.0, 1.0);
    c.susSmooth = 1.0 - std::exp(-1.0 / (0.015 * fs));
    c.rel = 1.0 - std::exp(-6.907755278982137 / (std::max(0.005, relMs * 0.001) * fs));
    return c;
}

struct AdsrEnv {
    enum class Stage : std::uint8_t { idle, attack, decay, sustain, release };

    Stage stage = Stage::idle;
    double value = 0.0;

    void reset() noexcept HBA_NONBLOCKING {
        stage = Stage::idle;
        value = 0.0;
    }

    double lift = 1.0;
    void setReleaseVelocity(float velocity) noexcept HBA_NONBLOCKING { lift = hba::dsp::liftRate(velocity); }
    void trigger() noexcept HBA_NONBLOCKING {
        lift = 1.0;
        stage = Stage::attack;
    }

    void release() noexcept HBA_NONBLOCKING {
        if (stage != Stage::idle)
            stage = Stage::release;
    }

    bool active() const noexcept HBA_NONBLOCKING { return stage != Stage::idle; }

    double tick(const AdsrCoefs& c) noexcept HBA_NONBLOCKING {
        switch (stage) {
        case Stage::idle:
            value = 0.0;
            return 0.0;
        case Stage::attack:
            value += (1.25 - value) * c.atk;
            if (value >= 1.0) {
                value = 1.0;
                stage = Stage::decay;
            }
            return value;
        case Stage::decay:
            value += (c.sus - value) * c.dec;
            if (std::abs(value - c.sus) < 1.0e-4) {
                value = c.sus;
                stage = Stage::sustain;
            }
            return value;
        case Stage::sustain:
            value += (c.sus - value) * c.susSmooth;
            return value;
        case Stage::release:
            value += (0.0 - value) * std::min(1.0, c.rel * lift);
            if (value <= 1.0e-4) {
                value = 0.0;
                stage = Stage::idle;
            }
            return value;
        }
        return 0.0;
    }
};

// Tri-layer Physical Exciter A (Mallet / Pick / Bow / Breath / Scrape / Click + Unvoiced Formant Spectral Noise).
struct HybridExciterA {
    // What each use takes of the white noise, so that the factory presets sit at the level they are voiced for.
    static constexpr double kFormedNoise = 0.5, kPickNoise = 0.7;

    hba::dsp::XorShift32 rng{0x5A3C91u};
    double burstEnv = 0.0;
    double attackRise = 0.0;
    double phase1 = 0.0;
    double phase2 = 0.0;
    double lpState = 0.0;
    TptSvf noiseFormant1;
    TptSvf noiseFormant2;

    void reset(std::uint32_t seed) noexcept HBA_NONBLOCKING {
        rng.seed(seed);
        burstEnv = 0.0;
        attackRise = 0.0;
        phase1 = 0.0;
        phase2 = 0.0;
        lpState = 0.0;
        noiseFormant1.reset();
        noiseFormant2.reset();
    }

    void trigger() noexcept HBA_NONBLOCKING {
        burstEnv = 1.0;
        attackRise = 0.0;
        phase1 = 0.0;
        phase2 = 0.0;
    }

    struct Coefs {
        double pitchHz, skirt, burstDecay;
        TptSvf::Coefs first, second;
    };

    hba::dsp::LastValue<> contactPace{}, scrapeRise{};
    hba::dsp::LastValue<2> malletPole{}, pickPole{}, bowRise{}, breathRise{};

    static Coefs coefficients(double sr, double pitchHz, double noiseFreqHz, double noiseSkirt01, double noiseKeyTrk,
                              double burstMs) noexcept HBA_NONBLOCKING {
        const double fs = std::max(8000.0, sr);
        // Unvoiced formant-shaped spectral noise with continuous skirt bandwidth control.
        const double ktRatio = std::pow(std::max(0.25, pitchHz / 261.625565), std::clamp(noiseKeyTrk, 0.0, 1.0));
        const double nf1 = std::clamp(noiseFreqHz * ktRatio, 120.0, 0.42 * fs);
        const double nf2 = std::clamp(nf1 * 1.68, 200.0, 0.44 * fs);
        const double skirt = std::clamp(noiseSkirt01, 0.0, 1.0);
        const double nq = 1.2 + 12.0 * skirt * skirt;
        const double ng1 = std::tan(kPi * nf1 / fs);
        const double ng2 = std::tan(kPi * nf2 / fs);
        const double nk = 1.0 / nq;
        const double decSec = std::max(0.001, burstMs * 0.001);
        const double burstDecay = std::exp(-5.0 / (decSec * fs));
        return {pitchHz, skirt, burstDecay, TptSvf::coefficients(ng1, nk), TptSvf::coefficients(ng2, nk * 0.85)};
    }

    // Returns impulsive/tonal exciter signal and populates continuousDrive (for bow/blow/lip/reed waveguides).
    double tick(ExciterModel model, double sr, double pitchHz, double force01, double hardness01, double noiseAmt01,
                const Coefs& coefs, double velocity, double ampGate, double rubbing, double& outContinuousDrive,
                double& outTransient) noexcept HBA_NONBLOCKING {
        const double fs = std::max(8000.0, sr);
        const double force = std::clamp(force01, 0.0, 1.0);
        const double hard = std::clamp(hardness01, 0.0, 1.0);
        const double vel = std::clamp(velocity, 0.05, 1.0);
        const double noise = rng.nextBipolar() * hba::dsp::noiseRateScale(fs);

        // Smooth 0.4 ms physical contact rise so sample-0 impulses never click harshly while keeping crisp transient
        // snap.
        const double contactRise = contactPace(
            [](double rate) noexcept HBA_NONBLOCKING { return 1.0 - std::exp(-1.0 / (0.0004 * rate)); }, fs);
        if (model == ExciterModel::mallet || model == ExciterModel::pick || model == ExciterModel::click)
            attackRise += (1.0 - attackRise) * contactRise;

        // Decay impulsive burst envelope smoothly over burstMs.
        burstEnv *= coefs.burstDecay;
        if (burstEnv < 1.0e-5)
            burstEnv = 0.0;
        const double shapedBurst = burstEnv * attackRise;

        const double air = noise * kFormedNoise;
        const auto no1 = noiseFormant1.process(air, coefs.first);
        const auto no2 = noiseFormant2.process(air, coefs.second);
        const double skirt = coefs.skirt;
        // Low skirt blends warm broadband air; high skirt focuses into a razor-sharp resonant formant scrape!
        const double formedNoise =
            air * (0.28 * (1.0 - skirt)) + (no1.bp * 0.72 + no2.bp * 0.45) * (0.65 + 0.85 * skirt);

        double exc = 0.0;
        double cont = 0.0;

        switch (model) {
        case ExciterModel::mallet: {
            // Physical mallet impact: smooth contact pulse + tuned wooden/rubber knock + hardness harmonics.
            const double f1 = std::min(pitchHz * (1.5 + 2.5 * hard), 0.40 * fs);
            const double f2 = std::min(pitchHz * (3.2 + 4.5 * hard), 0.42 * fs);
            phase1 = wrapPhase01(phase1 + f1 / fs);
            phase2 = wrapPhase01(phase2 + f2 / fs);
            const double impact = (0.62 * std::sin(kTwoPi * phase1) + 0.38 * hard * std::sin(kTwoPi * phase2));
            const double lpPole = malletPole(
                [](double h, double rate) noexcept HBA_NONBLOCKING {
                    return std::exp(-kTwoPi * (600.0 + 14000.0 * h * h) / rate);
                },
                hard, fs);
            lpState = (1.0 - lpPole) * (impact + formedNoise * (0.35 + 0.70 * noiseAmt01)) + lpPole * lpState;
            exc = lpState * shapedBurst * (0.85 + 1.25 * force) * vel;
            cont = 0.0;
            outTransient = exc;
            break;
        }
        case ExciterModel::pick: {
            // Asymmetric plectrum pluck: sharp up-down edge + bright transient burst into string position comb.
            const double lpPole = pickPole(
                [](double h, double rate) noexcept HBA_NONBLOCKING {
                    return std::exp(-kTwoPi * (900.0 + 17000.0 * h * h) / rate);
                },
                hard, fs);
            const double raw = noise * kPickNoise * (0.65 + 0.55 * hard) + formedNoise * noiseAmt01 * 0.80;
            lpState = (1.0 - lpPole) * raw + lpPole * lpState;
            const double edge = (raw - lpState) * hard * 0.85;
            const double pulse = (lpState + edge) * shapedBurst;
            exc = pulse * (1.05 + 1.45 * force) * vel;
            cont = 0.0;
            outTransient = exc;
            break;
        }
        case ExciterModel::bow: {
            // Continuous stick-slip bow velocity + rosin micro-texture noise while note is held!
            const double riseAlpha = bowRise(
                [](double h, double rate) noexcept HBA_NONBLOCKING {
                    return 1.0 - std::exp(-1.0 / ((0.008 + 0.055 * (1.0 - h)) * rate));
                },
                hard, fs);
            attackRise += (ampGate - attackRise) * riseAlpha;
            const double rosin = formedNoise * (0.18 + 0.62 * noiseAmt01) * (0.5 + 0.5 * hard);
            cont = (0.48 + 0.92 * force) * vel * attackRise * (1.0 + 0.35 * rosin);
            exc = (rosin * attackRise * 0.55 + formedNoise * burstEnv * 0.68) * force * vel;
            outTransient = formedNoise * burstEnv * force * vel * 0.75;
            break;
        }
        case ExciterModel::breath: {
            // Continuous turbulent air-jet breath pressure driving bore / lip / reed waveguides & formant cavity.
            const double riseAlpha = breathRise(
                [](double h, double rate) noexcept HBA_NONBLOCKING {
                    return 1.0 - std::exp(-1.0 / ((0.006 + 0.045 * (1.0 - h)) * rate));
                },
                hard, fs);
            attackRise += (ampGate - attackRise) * riseAlpha;
            const double puff = burstEnv * (0.55 + 0.65 * hard);
            const double jetNoise = formedNoise * (0.36 + 0.88 * noiseAmt01);
            cont = (0.52 + 0.95 * force) * vel * attackRise;
            exc = (jetNoise * (0.50 * attackRise + 0.95 * puff)) * force * vel;
            outTransient = jetNoise * puff * force * vel * 0.85;
            break;
        }
        case ExciterModel::scrape: {
            // Granular metallic/glass bow-scrape: high-Q formant friction + crisp continuous texture.
            const double riseAlpha = scrapeRise(
                [](double rate) noexcept HBA_NONBLOCKING { return 1.0 - std::exp(-1.0 / (0.012 * rate)); }, fs);
            attackRise += (ampGate - attackRise) * riseAlpha;
            const double scrapeMod = 0.5 + 0.5 * std::sin(kTwoPi * phase1);
            phase1 = wrapPhase01(phase1 + (18.0 + 95.0 * hard) / fs);
            const double grain = formedNoise * (0.72 + 0.78 * noiseAmt01) * (0.45 + 0.55 * scrapeMod);
            cont = grain * force * vel * attackRise * 0.95;
            exc = grain * (0.65 * attackRise + 1.15 * burstEnv) * force * vel;
            outTransient = grain * burstEnv * force * vel * 1.15;
            break;
        }
        case ExciterModel::click: {
            // Hyper-snappy micro-percussive transient (rubber/latex/chrome club click!).
            const double fastEnv = burstEnv * burstEnv;
            const double f1 = std::min(pitchHz * (3.0 + 6.0 * hard), 0.44 * fs);
            phase1 = wrapPhase01(phase1 + f1 / fs);
            const double snap =
                std::sin(kTwoPi * phase1) * (0.72 + 0.40 * hard) + formedNoise * (0.55 + 0.75 * noiseAmt01);
            exc = snap * fastEnv * (1.25 + 1.45 * force) * vel;
            cont = 0.0;
            outTransient = exc;
            break;
        }
        case ExciterModel::count:
        default:
            outTransient = 0.0;
            break;
        }

        // Always blend explicit unvoiced formant noise boost on burst/sustain when excNoiseAmt > 0.
        if (model == ExciterModel::mallet || model == ExciterModel::pick || model == ExciterModel::click) {
            exc += formedNoise * noiseAmt01 * (0.45 * burstEnv + 0.06 * ampGate) * force * vel;
            // Friction excites the ringing modes between strikes. Feed the resonators, never the dry attack.
            exc += formedNoise * rubbing * (0.12 + 0.20 * hard) * force * vel;
        }

        outContinuousDrive = cont;
        return exc;
    }
};

// Exciter B: Pitch-Stable Variable Phase Modulation (VPM) + Carrier Waveshaper + Feedback Osc / Ring-Sync.
struct VpmExciterB {
    std::array<double, kMaxUnison> carPhase{};
    std::array<double, kMaxUnison> modPhase{};
    std::array<double, kMaxUnison> fbPrev1{};
    std::array<double, kMaxUnison> fbPrev2{};
    std::array<hba::dsp::LastExp2, kMaxUnison> detuneRatio{};

    void reset(int voiceIdx) noexcept HBA_NONBLOCKING {
        for (int u = 0; u < kMaxUnison; ++u) {
            const auto uu = static_cast<std::size_t>(u);
            const double seed = static_cast<double>(voiceIdx * 7 + u * 13) * 0.6180339887498949;
            carPhase[uu] = wrapPhase01(seed);
            modPhase[uu] = 0.0;
            fbPrev1[uu] = 0.0;
            fbPrev2[uu] = 0.0;
        }
    }

    void trigger() noexcept HBA_NONBLOCKING {
        for (int u = 0; u < kMaxUnison; ++u) {
            const auto uu = static_cast<std::size_t>(u);
            fbPrev1[uu] = 0.0;
            fbPrev2[uu] = 0.0;
        }
    }

    void tickStereo(VpmMode mode, double osSr, double baseHz, double ratioMult, double index01, double fb01,
                    double shape01, int uniIdx, int uniCount, double uniDetuneCents,
                    const std::array<double, kMaxUnison>& uniPanL, const std::array<double, kMaxUnison>& uniPanR,
                    double& outL, double& outR, double& outMono) noexcept HBA_NONBLOCKING {
        const double fs = std::max(8000.0, osSr);
        const double idx = std::clamp(index01, 0.0, 1.0);
        const double fb = std::clamp(fb01, 0.0, 1.0);
        const double shp = std::clamp(shape01, 0.0, 1.0);
        const double uniNorm = 1.0 / std::sqrt(static_cast<double>(std::max(1, uniCount)));

        double sumL = 0.0;
        double sumR = 0.0;
        double sumM = 0.0;

        for (int u = 0; u < uniCount; ++u) {
            const auto uu = static_cast<std::size_t>(u);
            const double det = kUnisonDetuneTable[static_cast<std::size_t>(uniIdx)][uu] * uniDetuneCents;
            const double fCar = std::clamp(baseHz * detuneRatio[uu](det / 1200.0), 16.0, 0.44 * fs);
            const double fMod = std::clamp(fCar * ratioMult, 8.0, 0.44 * fs);

            const double prevCar = carPhase[uu];
            carPhase[uu] = wrapPhase01(carPhase[uu] + fCar / fs);
            modPhase[uu] = wrapPhase01(modPhase[uu] + fMod / fs);
            if (mode == VpmMode::ringSync && carPhase[uu] < prevCar)
                modPhase[uu] = wrapPhase01(carPhase[uu] * ratioMult);

            // Two-sample averaged feedback keeps self-PM strictly free of Nyquist bifurcation at max feedback!
            const double fbAvg = 0.5 * (fbPrev1[uu] + fbPrev2[uu]);
            const double sample = evalVpmSample(mode, carPhase[uu], modPhase[uu], idx, fb, shp, fbAvg);

            fbPrev2[uu] = fbPrev1[uu];
            fbPrev1[uu] = sample;

            sumL += sample * uniPanL[uu];
            sumR += sample * uniPanR[uu];
            sumM += sample;
        }

        outL = sumL * uniNorm;
        outR = sumR * uniNorm;
        outMono = sumM * uniNorm;
    }
};

// Per-voice smoothed hot parameters (1.5 ms time constant, seeded on noteOn for zero attack lag).
struct VoiceSmooth {
    bool init = false;
    double excForce = 0.72;
    double excPos = 0.28;
    double excHardness = 0.58;
    double excNoiseAmt = 0.24;
    double excLevel = 0.85;
    double vpmIndex = 0.30;
    double vpmFeedback = 0.16;
    double vpmShape = 0.22;
    double vpmToRes = 0.65;
    double vpmDirect = 0.22;
    double subLevel = 0.0;
    double wgDamp = 0.34;
    double wgDispersion = 0.22;
    double wgNonlin = 0.24;
    double wgCoupling = 0.0;
    double wgLevel = 0.82;
    double bodyLevel = 0.58;
    double formantMix = 0.28;
    double formantVowel = 0.35;
    double formantShiftSt = 0.0;
    double formantSkirt = 0.48;
    double logFiltCut = 13.05;
    double filtRes = 0.20;
    double filtDrive = 0.16;
    // The velocity the voice's level and its exciter play: a fresh note's own, and a new strike's in the exciter,
    // which starts again from nothing; a note that carries them on is eased to.
    double levelVelocity = 0.8;
    double excVelocity = 0.8;
};

struct Voice {
    bool active = false;
    bool held = false;
    bool sustained = false;
    bool ringingOut = false;
    double fade = 1.0;
    int midiNote = 60;
    int memberChannel = 1;
    std::uint64_t age = 0;
    float velocity = 0.8f;
    float voiceRnd = 0.0f;
    float notePressure = 0.0f;

    double targetPitch = 60.0;
    double currentPitch = 60.0;
    double subPhase = 0.0;
    double contact = 0.0;
    double contactTravel = 0.0;
    double bodyScatterPrev = 0.0;
    double freeEgPhase = 0.0;

    AdsrEnv ampEnv;
    AdsrEnv modEnv;
    HybridExciterA exciterA;
    VpmExciterB exciterB;
    DispersiveWaveguide waveguide;
    ModalBody body;
    FormantCavity formantL;
    FormantCavity formantR;
    PostFilter filterL;
    PostFilter filterR;
    VoiceSmooth sm;

    // The coefficients the voice plays with, kept until a control or its pitch moves.
    hba::dsp::LastValue<6, WaveguideTuning> waveguideTuning{};
    hba::dsp::LastValue<9, ModalBankCoefs> modalBank{};
    hba::dsp::LastValue<5, FormantCavity::Bank> formantBank{};
    hba::dsp::LastValue<6, HybridExciterA::Coefs> exciterCoefs{};
    hba::dsp::LastValue<5, PostFilter::Coefs> filterCoefs{};
    hba::dsp::LastExp2 noteRatio{}, chunkNoteRatio{}, cutoffHz{};

    void reset(int idx) noexcept HBA_NONBLOCKING {
        active = false;
        held = false;
        sustained = false;
        ringingOut = false;
        fade = 1.0;
        midiNote = 60;
        memberChannel = 1;
        age = 0;
        velocity = 0.8f;
        notePressure = 0.0f;
        const double g = std::fmod(static_cast<double>(idx + 1) * 0.6180339887498949, 1.0);
        voiceRnd = static_cast<float>(2.0 * g - 1.0);
        targetPitch = 60.0;
        currentPitch = 60.0;
        subPhase = 0.0;
        contact = contactTravel = 0.0;
        bodyScatterPrev = 0.0;
        freeEgPhase = 0.0;
        ampEnv.reset();
        modEnv.reset();
        exciterA.reset(0x13579Bu + static_cast<std::uint32_t>(idx) * 0x2468Au);
        exciterB.reset(idx);
        waveguide.clearAll();
        body.reset();
        formantL.reset();
        formantR.reset();
        filterL.reset();
        filterR.reset();
        sm = {};
    }

    void strike() noexcept HBA_NONBLOCKING {
        ampEnv.trigger();
        modEnv.trigger();
        exciterA.trigger();
        exciterB.trigger();
        sm.excVelocity = static_cast<double>(velocity);
    }
};

// Lightweight log-spaced 48-bin DFT spectrum analyzer (24 Hz .. 18 kHz) updated every 256 samples.
struct LogSpectrum {
    std::array<float, kSpecFftSize> ring{};
    std::array<float, kTelemetrySpecBins> smoothed{};
    std::array<double, kTelemetrySpecBins> cosStep{};
    std::array<double, kTelemetrySpecBins> sinStep{};
    std::array<float, kSpecFftSize> hann{};
    int writePos = 0;
    int sinceUpdate = 0;
    float curHopPeak = 0.0f;

    void prepare(double sr) {
        const double fs = std::max(8000.0, sr);
        for (int n = 0; n < kSpecFftSize; ++n) {
            hann[static_cast<std::size_t>(n)] =
                static_cast<float>(0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(n) / (kSpecFftSize - 1)));
        }
        for (int b = 0; b < kTelemetrySpecBins; ++b) {
            const double hz = spectrumBandHz(static_cast<double>(b));
            const double w = kTwoPi * std::min(hz, 0.46 * fs) / fs;
            cosStep[static_cast<std::size_t>(b)] = std::cos(w);
            sinStep[static_cast<std::size_t>(b)] = std::sin(w);
        }
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < kSpecFftSize; ++i)
            ring[static_cast<std::size_t>(i)] = 0.0f;
        for (int b = 0; b < kTelemetrySpecBins; ++b)
            smoothed[static_cast<std::size_t>(b)] = 0.0f;
        writePos = 0;
        sinceUpdate = 0;
        curHopPeak = 0.0f;
    }

    void push(float mono) noexcept HBA_NONBLOCKING {
        ring[static_cast<std::size_t>(writePos)] = mono;
        writePos = (writePos + 1) & (kSpecFftSize - 1);
        curHopPeak = std::max(curHopPeak, std::abs(mono));
        if (++sinceUpdate >= kSpecFftSize) {
            sinceUpdate = 0;
            if (curHopPeak < 1.0e-5f) {
                for (int b = 0; b < kTelemetrySpecBins; ++b)
                    smoothed[static_cast<std::size_t>(b)] *= 0.78f;
            } else {
                compute();
            }
            curHopPeak = 0.0f;
        }
    }

    void compute() noexcept HBA_NONBLOCKING {
        constexpr double kNorm = 4.0 / static_cast<double>(kSpecFftSize);
        for (int b = 0; b < kTelemetrySpecBins; ++b) {
            const double cs = cosStep[static_cast<std::size_t>(b)];
            const double sn = sinStep[static_cast<std::size_t>(b)];
            double c = 1.0;
            double s = 0.0;
            double re = 0.0;
            double im = 0.0;
            for (int n = 0; n < kSpecFftSize; ++n) {
                const int idx = (writePos + n) & (kSpecFftSize - 1);
                const double x =
                    static_cast<double>(ring[static_cast<std::size_t>(idx)] * hann[static_cast<std::size_t>(n)]);
                re += x * c;
                im -= x * s;
                const double nc = c * cs - s * sn;
                const double ns = s * cs + c * sn;
                c = nc;
                s = ns;
            }
            const double mag = std::hypot(re, im) * kNorm;
            const double db = 20.0 * std::log10(std::max(1.0e-5, mag));
            const float level01 = static_cast<float>(std::clamp((db + 64.0) / 64.0, 0.0, 1.0));
            auto& sm = smoothed[static_cast<std::size_t>(b)];
            sm = (level01 > sm) ? (sm + 0.45f * (level01 - sm)) : (sm * 0.84f + 0.16f * level01);
        }
    }
};

// Map raw Free EG lane phase into [0, 1] according to Off / One-Shot / Loop / Ping-Pong mode.
inline double mapFreeEgPhase(double phaseRaw, FreeEgMode mode) noexcept HBA_NONBLOCKING {
    switch (mode) {
    case FreeEgMode::oneShot:
        return std::clamp(phaseRaw, 0.0, 1.0);
    case FreeEgMode::loop:
        return phaseRaw - std::floor(phaseRaw);
    case FreeEgMode::pingPong: {
        const double cyc = phaseRaw - 2.0 * std::floor(0.5 * phaseRaw); // in [0, 2)
        return (cyc <= 1.0) ? cyc : (2.0 - cyc);
    }
    case FreeEgMode::off:
    case FreeEgMode::count:
    default:
        return 0.0;
    }
}

// Evaluate Free EG lane phase cleanly: oneShot & pingPong hold endpoints via evaluateOneShot (no periodic wrap jump!).
inline float evalFreeEgLane(const hba::dsp::Curve& curve, double phaseRaw, FreeEgMode mode) noexcept HBA_NONBLOCKING {
    if (mode == FreeEgMode::off || curve.count <= 0)
        return 0.0f;
    const double p = mapFreeEgPhase(phaseRaw, mode);
    const double v = (mode == FreeEgMode::loop) ? static_cast<double>(hba::dsp::evaluate(curve, p))
                                                : static_cast<double>(hba::dsp::evaluateOneShot(curve, p));
    return static_cast<float>(std::clamp(v, -1.0, 1.0));
}

} // namespace

struct Engine::Impl {
    double sampleRate = 48000.0;
    int maxBlockSize = 512;
    int activeOs = 2;
    std::atomic<int> osOverride{0};

    // Flat prepare()-allocated delay pools for every voice slot (zero audio-thread allocations!).
    int wgRingSize = 16384;
    std::vector<float> wgPool;
    std::vector<float> combPool;

    std::array<Voice, kVoiceSlots> slots{};
    const std::span<Voice, kMaxVoices> voices{slots.data(), static_cast<std::size_t>(kMaxVoices)};
    const std::span<Voice, kMaxVoices> ringing{slots.data() + kMaxVoices, static_cast<std::size_t>(kMaxVoices)};
    hba::dsp::MemberNotes monoStack;
    std::uint64_t noteCounter = 0;
    int lastMidiNote = 60;
    bool hasLastNote = false;
    hba::dsp::MemberPedals pedals{};
    VoiceMode lastVoiceMode = VoiceMode::poly;
    GlideMode lastGlideMode = GlideMode::legato;
    hba::dsp::TuningTable tuning = hba::dsp::TuningTable::equal12();

    // MPE per-member-channel expression (channels 1..16)
    float memberBendRangeSt = 48.0f;
    std::array<float, 17> chBendSt{};
    std::array<float, 17> chPress{};
    std::array<float, 17> chSlide{};

    // Lock-free atomic Touch Play state from the 3D Acoustic Chamber (bit0=active, bits1..3=chordMode 0..5,
    // bits4..10=midiNote)
    std::atomic<std::uint64_t> touchPacked{0u};
    bool touchWasActive = false;
    int lastTouchChordMode = -1;
    int touchNoteCount = 0;
    std::array<int, 4> touchNotes{-1, -1, -1, -1};

    ModRoutes routes{};
    ModCurves modCurves = defaultModCurves();
    FreeCurves freeCurves = defaultFreeCurves();
    ModSourceValues modSources{};
    hba::dsp::LaneClock laneClock{};
    hba::core::ModPlayback<MotionTraits> modPlayback{};
    double internalPpq = 0.0;
    double freeClockSec = 0.0;

    hba::dsp::Decimator decim2L, decim2R;
    hba::dsp::Decimator decim4L, decim4R;

    AcousticChamber chamber;
    double dcPrevInL = 0.0, dcPrevOutL = 0.0;
    double dcPrevInR = 0.0, dcPrevOutR = 0.0;
    double smoothOutGain = 1.0;

    LogSpectrum spectrum;
    std::array<float, kTelemetryWavePts> waveRingL{};
    std::array<float, kTelemetryWavePts> waveRingR{};
    int waveWrite = 0;
    int waveDecim = 0;
    TelemetrySnapshot telemetry{};

    static constexpr std::uint64_t packTouch(bool active, int note, int chordMode) noexcept {
        return (active ? 1ull : 0ull) | (static_cast<std::uint64_t>(std::clamp(chordMode, 0, 5)) << 1) |
               (static_cast<std::uint64_t>(std::clamp(note, 24, 96)) << 4);
    }

    void prepare(double sr, int blockSize) {
        sampleRate = std::max(8000.0, sr);
        maxBlockSize = std::max(16, blockSize);

        // Allocate per-voice waveguide & strike-comb delay pools sized for C0 (15.5 Hz) at 4x oversampling!
        wgRingSize = nextPow2(static_cast<int>(std::ceil(sampleRate * 4.0 / 15.5)) + 64);
        wgPool.assign(static_cast<std::size_t>(wgRingSize) * static_cast<std::size_t>(kVoiceSlots), 0.0f);
        combPool.assign(static_cast<std::size_t>(wgRingSize) * static_cast<std::size_t>(kVoiceSlots), 0.0f);
        for (int i = 0; i < kVoiceSlots; ++i) {
            float* wPtr = wgPool.data() + static_cast<std::size_t>(i) * static_cast<std::size_t>(wgRingSize);
            float* cPtr = combPool.data() + static_cast<std::size_t>(i) * static_cast<std::size_t>(wgRingSize);
            slots[static_cast<std::size_t>(i)].waveguide.attachPool(wPtr, wgRingSize, cPtr, wgRingSize);
        }

        decim2L.prepare(2);
        decim2R.prepare(2);
        decim4L.prepare(4);
        decim4R.prepare(4);
        chamber.prepare(sampleRate);
        spectrum.prepare(sampleRate);
        const int ov = osOverride.load(std::memory_order_relaxed);
        if (ov == 1 || ov == 2 || ov == 4)
            activeOs = ov;
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < kMaxVoices; ++i)
            voices[static_cast<std::size_t>(i)].reset(i);
        for (auto& v : ringing)
            v.active = false;
        monoStack.clear();
        noteCounter = 0;
        hasLastNote = false;
        pedals = {};
        for (std::size_t i = 0; i < chBendSt.size(); ++i) {
            chBendSt[i] = 0.0f;
            chPress[i] = 0.0f;
            chSlide[i] = 0.0f;
        }
        // What the editor holds is its own to let go of, so touchPacked stays and the chord starts again.
        touchWasActive = false;
        lastTouchChordMode = -1;
        touchNoteCount = 0;
        for (std::size_t i = 0; i < touchNotes.size(); ++i)
            touchNotes[i] = -1;
        for (std::size_t i = 0; i < modSources.size(); ++i)
            modSources[i] = 0.0;
        laneClock = {};
        modPlayback = {};
        internalPpq = 0.0;
        freeClockSec = 0.0;
        decim2L.reset();
        decim2R.reset();
        decim4L.reset();
        decim4R.reset();
        chamber.reset();
        dcPrevInL = dcPrevOutL = dcPrevInR = dcPrevOutR = 0.0;
        smoothOutGain = 1.0;
        spectrum.reset();
        for (std::size_t i = 0; i < waveRingL.size(); ++i) {
            waveRingL[i] = 0.0f;
            waveRingR[i] = 0.0f;
        }
        waveWrite = 0;
        waveDecim = 0;
        telemetry = {};
        telemetry.sampleRate = static_cast<float>(sampleRate);
    }

    int allocateVoice(int midiNote, int memberChannel) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < kMaxVoices; ++i) {
            const auto& v = voices[static_cast<std::size_t>(i)];
            if (v.active && v.midiNote == midiNote && v.memberChannel == memberChannel)
                return i;
        }
        for (int i = 0; i < kMaxVoices; ++i) {
            if (!voices[static_cast<std::size_t>(i)].active)
                return i;
        }
        int bestIdx = 0;
        double bestScore = 1.0e18;
        for (int i = 0; i < kMaxVoices; ++i) {
            const auto& v = voices[static_cast<std::size_t>(i)];
            const double releasingBias = v.held ? 1000.0 : 0.0;
            const double score = releasingBias + v.ampEnv.value * 100.0 + static_cast<double>(v.age) * 1.0e-6;
            if (score < bestScore) {
                bestScore = score;
                bestIdx = i;
            }
        }
        return bestIdx;
    }

    // Moves what a voice is sounding to a slot that fades it out, so the voice can be struck afresh.
    void ringOut(Voice& v) noexcept HBA_NONBLOCKING {
        Voice* slot = &ringing[0];
        for (auto& r : ringing) {
            if (!r.active) {
                slot = &r;
                break;
            }
            if (r.fade < slot->fade)
                slot = &r;
        }
        const DispersiveWaveguide spare = slot->waveguide;
        *slot = v;
        slot->ringingOut = true;
        v.waveguide = spare;
        v.fade = 0.0;
    }

    void triggerVoice(int idx, int midiNote, float velocity, int memberChannel, bool legatoSlide, bool shouldGlide,
                      double glideFromPitch) noexcept HBA_NONBLOCKING {
        auto& v = voices[static_cast<std::size_t>(idx)];
        const bool wasActive = v.active;
        const bool strikes = !wasActive || !legatoSlide;
        // A Mono glide bends the string that is ringing. A Poly note is a string of its own, even one that takes the
        // place of another.
        const bool startsAfresh = strikes && (!wasActive || !shouldGlide || lastVoiceMode == VoiceMode::poly);
        if (startsAfresh && wasActive)
            ringOut(v);
        else if (startsAfresh)
            v.fade = 1.0;
        v.active = true;
        v.held = true;
        v.sustained = false;
        v.midiNote = midiNote;
        v.memberChannel = std::clamp(memberChannel, kAudition, 16);
        v.velocity = std::clamp(velocity, 0.01f, 1.0f);
        v.notePressure = 0.0f;
        v.age = ++noteCounter;
        v.targetPitch = tuning.keyMidi(midiNote);
        v.currentPitch = shouldGlide ? glideFromPitch : v.targetPitch;
        if (strikes) {
            v.contact = v.contactTravel = 0.0;
            if (startsAfresh) {
                v.waveguide.clearFast();
                v.body.reset();
                v.formantL.reset();
                v.formantR.reset();
                v.filterL.reset();
                v.filterR.reset();
                v.subPhase = 0.0;
                v.bodyScatterPrev = 0.0;
                v.sm.levelVelocity = static_cast<double>(v.velocity);
                if (!wasActive)
                    v.sm.init = false;
            }
            v.freeEgPhase = 0.0;
            v.strike();
            laneClock.noteSec = 0.0;
            laneClock.notePpq = 0.0;
            laneClock.releasePpq = -1.0;
            ++laneClock.seed;
        }
        lastMidiNote = midiNote;
        hasLastNote = true;
    }

    void noteOn(int midiNote, float velocity, int memberChannel, VoiceMode vMode,
                GlideMode gMode) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        if (!tuning.isMapped(note))
            return;
        const int ch = std::clamp(memberChannel, kAudition, 16);
        if (vMode == VoiceMode::poly) {
            const int idx = allocateVoice(note, ch);
            const bool shouldGlide = (gMode == GlideMode::always) && hasLastNote;
            triggerVoice(idx, note, velocity, ch, /*legatoSlide=*/false, shouldGlide, tuning.keyMidi(lastMidiNote));
            return;
        }

        const bool hadHeld = monoStack.top().note >= 0;
        monoStack.push(note, ch, std::clamp(velocity, 0.01f, 1.0f));
        auto& v0 = voices[0];
        const bool legatoNoRetrig = (vMode == VoiceMode::legato) && hadHeld && v0.active;
        const bool shouldGlide = ((gMode == GlideMode::always) && hasLastNote) || (hadHeld && v0.active);
        const double glideFrom = v0.active ? v0.currentPitch : tuning.keyMidi(lastMidiNote);
        triggerVoice(0, note, velocity, ch, legatoNoRetrig, shouldGlide, glideFrom);
        for (int i = 1; i < kMaxVoices; ++i) {
            auto& vi = voices[static_cast<std::size_t>(i)];
            vi.held = false;
            vi.sustained = false;
            vi.ampEnv.release();
            vi.modEnv.release();
        }
    }

    // Sends the Envelope lanes past their sustain point once the last note played is let go.
    void releaseLanesIfIdle() noexcept HBA_NONBLOCKING {
        if (!hasLastNote || laneClock.releasePpq >= 0.0)
            return;
        for (const auto& v : voices)
            if (v.active && (v.held || v.sustained))
                return;
        laneClock.releasePpq = laneClock.notePpq;
    }

    void setVoiceMode(VoiceMode vMode) noexcept HBA_NONBLOCKING {
        if (vMode == lastVoiceMode)
            return;
        const bool wasPoly = (lastVoiceMode == VoiceMode::poly);
        const bool nowPoly = (vMode == VoiceMode::poly);
        if (wasPoly && !nowPoly) {
            // Poly -> Mono/Legato: release all voices (including voice 0) so no unstacked keys can ever stick!
            monoStack.clear();
            for (auto& v : voices) {
                v.held = false;
                v.sustained = false;
                v.ampEnv.release();
                v.modEnv.release();
            }
            releaseLanesIfIdle();
        } else if (!wasPoly && nowPoly) {
            monoStack.clear();
            for (auto& v : voices) {
                if (v.memberChannel != kAudition)
                    continue;
                v.held = false;
                v.ampEnv.release();
                v.modEnv.release();
            }
        }
        // A latched Touch Play chord starts again in the new mode.
        if (wasPoly != nowPoly) {
            touchWasActive = false;
            touchNoteCount = 0;
            for (auto& note : touchNotes)
                note = -1;
        }
        // Mono <-> Legato keeps monoStack intact so held keys continue releasing cleanly!
        lastVoiceMode = vMode;
    }

    void applySustain(bool down, int member = 0) noexcept HBA_NONBLOCKING {
        if (pedals.set(down, member)) {
            bool releasedAny = false;
            bool anyHeld = false;
            for (auto& v : voices) {
                if (v.active && v.sustained && !pedals.holds(v.memberChannel)) {
                    v.sustained = false;
                    if (!v.held) {
                        v.ampEnv.release();
                        v.modEnv.release();
                        releasedAny = true;
                    }
                }
                if (v.active && (v.held || v.sustained))
                    anyHeld = true;
            }
            if (releasedAny && !anyHeld && laneClock.releasePpq < 0.0)
                laneClock.releasePpq = laneClock.notePpq;
        }
    }

    // MIDI lets go of the keyboard's notes, or of one member's. The Touch Play chord is the editor's, and plays on.
    void releaseMidi(int member = 0) noexcept HBA_NONBLOCKING {
        monoStack.clearMidi(member);
        for (auto& v : voices) {
            if (v.memberChannel == kAudition || (member && v.memberChannel != member))
                continue;
            if (v.active && lastVoiceMode != VoiceMode::poly && &v == &voices[0] && returnToHeld(lastVoiceMode))
                continue;
            v.held = false;
            v.sustained = false;
            v.ampEnv.release();
            v.modEnv.release();
        }
        releaseLanesIfIdle();
    }

    bool returnToHeld(VoiceMode mode) noexcept HBA_NONBLOCKING {
        const auto key = monoStack.top();
        if (key.note < 0)
            return false;
        auto& v = voices[0];
        v.midiNote = key.note;
        v.targetPitch = tuning.keyMidi(key.note);
        v.held = true;
        v.sustained = false;
        if (key.channel != 1 || v.memberChannel != 1)
            v.velocity = key.velocity;
        v.memberChannel = key.channel;
        v.notePressure = key.channel > 1 ? key.pressure : 0.0f;
        if (mode == VoiceMode::mono)
            v.strike();
        return true;
    }

    void noteOff(int midiNote, int memberChannel, VoiceMode vMode) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const int ch = std::clamp(memberChannel, kAudition, 16);
        if (vMode != VoiceMode::poly) {
            monoStack.release(note, ch);
            auto& v0 = voices[0];
            if (!v0.held || note != v0.midiNote || ch != v0.memberChannel || returnToHeld(vMode))
                return;

            if (pedals.holds(ch)) {
                voices[0].held = false;
                voices[0].sustained = true;
            } else {
                voices[0].held = false;
                voices[0].ampEnv.release();
                voices[0].modEnv.release();
                if (laneClock.releasePpq < 0.0)
                    laneClock.releasePpq = laneClock.notePpq;
            }
            return;
        }

        bool anyHeld = false;
        for (auto& v : voices) {
            if (v.active && v.midiNote == note && v.memberChannel == ch) {
                v.held = false;
                if (pedals.holds(ch)) {
                    v.sustained = true;
                } else {
                    v.ampEnv.release();
                    v.modEnv.release();
                }
            }
            if (v.active && (v.held || v.sustained))
                anyHeld = true;
        }
        if (!anyHeld && laneClock.releasePpq < 0.0)
            laneClock.releasePpq = laneClock.notePpq;
    }

    void syncTouchPlay(VoiceMode vMode, GlideMode gMode) noexcept HBA_NONBLOCKING {
        const std::uint64_t packed = touchPacked.load(std::memory_order_acquire);
        const bool touchActive = (packed & 1u) != 0u;
        const int touchChordMode = static_cast<int>((packed >> 1) & 7u);
        const int touchMidiNote = static_cast<int>((packed >> 4) & 0x7fu);

        auto releaseTouch = [&]() noexcept {
            for (int i = 0; i < touchNoteCount; ++i) {
                if (touchNotes[static_cast<std::size_t>(i)] >= 0)
                    noteOff(touchNotes[static_cast<std::size_t>(i)], kAudition, vMode);
            }
            touchNoteCount = 0;
            for (std::size_t i = 0; i < touchNotes.size(); ++i)
                touchNotes[i] = -1;
        };

        if (touchActive && (!touchWasActive || touchChordMode != lastTouchChordMode)) {
            if (touchWasActive)
                releaseTouch();
            // 6 musical stage chord modes: Single, Min7, Min9, Sus2, Fifth, Techno Triad
            constexpr std::array<std::array<int, 4>, 6> kChords{{
                {0, -1, -1, -1}, // Single
                {0, 3, 7, 10},   // Min7
                {0, 3, 7, 14},   // Min9
                {0, 2, 7, 12},   // Sus2
                {0, 7, 12, -1},  // Fifth
                {0, 3, 7, -1},   // Techno Triad
            }};
            const auto& intervals = kChords[static_cast<std::size_t>(std::clamp(touchChordMode, 0, 5))];
            touchNoteCount = 0;
            for (int off : intervals) {
                if (off < 0)
                    break;
                const int n = std::clamp(touchMidiNote + off, 24, 96);
                touchNotes[static_cast<std::size_t>(touchNoteCount++)] = n;
                noteOn(n, 0.82f, kAudition, vMode, gMode);
                if (vMode != VoiceMode::poly)
                    break;
            }
            touchWasActive = true;
            lastTouchChordMode = touchChordMode;
        } else if (!touchActive && touchWasActive) {
            releaseTouch();
            touchWasActive = false;
            lastTouchChordMode = -1;
        }
    }

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flushDenormals;
        if (numSamples <= 0 || outL == nullptr || outR == nullptr)
            return;
        if (wgPool.empty()) {
            for (int i = 0; i < numSamples; ++i) {
                outL[i] = 0.0f;
                outR[i] = 0.0f;
            }
            return;
        }

        applySustain(expression.sustain);

        const auto vMode = static_cast<VoiceMode>(params.choice(ParamId::voiceMode));
        const auto gMode = static_cast<GlideMode>(params.choice(ParamId::glideMode));
        setVoiceMode(vMode);
        lastGlideMode = gMode;
        tuning.setRefPitch(static_cast<double>(params[ParamId::refPitch]));
        syncTouchPlay(vMode, gMode);

        // Select oversampling factor (1x, 2x, 4x)
        const int qChoice = params.choice(ParamId::quality);
        const int ov = osOverride.load(std::memory_order_relaxed);
        const int desiredOs = (ov > 0) ? ov : kQualityFactors[static_cast<std::size_t>(qChoice)];
        const int os = (desiredOs == 4) ? 4 : (desiredOs == 2 ? 2 : 1);
        if (os != activeOs) {
            decim2L.reset();
            decim2R.reset();
            decim4L.reset();
            decim4R.reset();
            for (auto& v : voices) {
                if (v.active)
                    v.waveguide.clearFast();
            }
            for (auto& v : ringing)
                v.active = false;
            activeOs = os;
        }

        const double osSr = sampleRate * static_cast<double>(os);
        const double bpm =
            (transport.bpm >= 20.0 && transport.bpm <= 400.0 && std::isfinite(transport.bpm)) ? transport.bpm : 120.0;
        const double beatsPerSample = bpm / (60.0 * sampleRate);

        // Pre-populate block-constant modulation sources
        for (int m = 0; m < kMacroCount; ++m)
            modSources[static_cast<std::size_t>(macroSource(m))] = params[macroParam(m)];
        modSources[static_cast<std::size_t>(ModSource::morph)] = std::clamp(params[ParamId::morph], 0.0f, 1.0f);
        modSources[static_cast<std::size_t>(ModSource::wheel)] = expression.modWheel;
        modSources[static_cast<std::size_t>(ModSource::bend)] = expression.pitchBend;
        modSources[static_cast<std::size_t>(ModSource::pressure)] = expression.pressure;
        modSources[static_cast<std::size_t>(ModSource::slide)] = expression.slide;

        auto isPerVoiceSrc = [](ModSource s) noexcept -> bool {
            return s == ModSource::modEnv || s == ModSource::ampEnv || s == ModSource::vel || s == ModSource::key ||
                   s == ModSource::voiceRnd || s == ModSource::bend || s == ModSource::pressure ||
                   s == ModSource::slide || s == ModSource::free1 || s == ModSource::free2 || s == ModSource::free3 ||
                   s == ModSource::free4;
        };
        bool hasVoiceRoutes = false;
        for (const auto& r : routes) {
            if (r.active() && (isPerVoiceSrc(r.source) || (r.scaled() && isPerVoiceSrc(r.via)))) {
                hasVoiceRoutes = true;
                break;
            }
        }

        const auto excModel = static_cast<ExciterModel>(params.choice(ParamId::excModel));
        const auto vpmMode = static_cast<VpmMode>(params.choice(ParamId::vpmMode));
        const bool vpmRatioLock = params.on(ParamId::vpmRatioLock);
        const int subOctIdx = params.choice(ParamId::subOctave);
        const double subMult = (subOctIdx == 1) ? 0.25 : 0.5;
        const auto wgModel = static_cast<WaveguideModel>(params.choice(ParamId::wgModel));
        const auto resRouting = static_cast<ResRouting>(params.choice(ParamId::resRouting));
        const auto bodyMaterial = static_cast<BodyMaterial>(params.choice(ParamId::bodyMaterial));
        const auto filtModel = static_cast<FilterModel>(params.choice(ParamId::filtModel));
        const int uniIdx = params.choice(ParamId::unisonVoices);
        const int uniCount = kUnisonCounts[static_cast<std::size_t>(uniIdx)];
        const auto freeEgMode = static_cast<FreeEgMode>(params.choice(ParamId::freeEgMode));
        const double freeEgBars = kFreeEgBars[static_cast<std::size_t>(params.choice(ParamId::freeEgLength))];
        const bool limitOn = params.on(ParamId::limit);
        const double ceilingLin = hba::dsp::dbToGain(static_cast<double>(params[ParamId::ceiling]));
        const double bendRangeSt =
            static_cast<double>(kBendSemitones[static_cast<std::size_t>(params.choice(ParamId::bendRange))]);
        const double octShiftSt = 12.0 * std::round(static_cast<double>(params[ParamId::octave]));

        std::array<double, kMaxUnison> uniPanL{};
        std::array<double, kMaxUnison> uniPanR{};
        for (int u = 0; u < uniCount; ++u) {
            const double upan = kUnisonPanTable[static_cast<std::size_t>(uniIdx)][static_cast<std::size_t>(u)];
            const double uAng = (0.5 + 0.42 * upan) * (0.5 * kPi);
            uniPanL[static_cast<std::size_t>(u)] = 1.4142135623730951 * std::cos(uAng);
            uniPanR[static_cast<std::size_t>(u)] = 1.4142135623730951 * std::sin(uAng);
        }

        const double gainAlpha = 1.0 - std::exp(-1.0 / (0.005 * sampleRate));
        const double paramAlpha = 1.0 - std::exp(-1.0 / (0.0015 * sampleRate));
        const double dcCoeff = 1.0 - (kTwoPi * 10.0 / sampleRate);

        float blockPeakL = 0.0f;
        float blockPeakR = 0.0f;
        double sumSqL = 0.0, sumSqR = 0.0, sumProdLR = 0.0;
        double worstGr = 1.0;
        double peakAmpEnv = 0.0;
        double peakModEnv = 0.0;
        double peakWgEnergy = 0.0;
        double peakBodyEnergy = 0.0;

        ModConfigs lastLiveMods{};
        ModSums lastSums{};
        Params modParams = params;
        std::array<float, kFreeEgCount> leadFreeVals{};
        float leadFreePhase = 0.0f;
        int leadVoiceFinal = -1;
        double lastLeadFiltHz = std::clamp(static_cast<double>(params[ParamId::filtCutoff]), 20.0, 20000.0);

        struct VoiceChunkParams {
            double excForce = 0.72;
            double excPos = 0.28;
            double excHardness = 0.58;
            double excBurstMs = 14.0;
            double excNoiseAmt = 0.24;
            double excNoiseFreq = 3200.0;
            double excNoiseSkirt = 0.45;
            double excNoiseKeyTrk = 0.55;
            double excLevel = 0.85;
            double vpmMult = 2.0;
            double vpmIndex = 0.30;
            double vpmFeedback = 0.16;
            double vpmShape = 0.22;
            double vpmToRes = 0.65;
            double vpmDirect = 0.22;
            double subLevel = 0.0;
            double subWarmth = 0.20;
            double uniDetuneCents = 6.0;
            double wgDecay = 2.4;
            double wgDamp = 0.34;
            double wgDispersion = 0.22;
            double wgNonlin = 0.24;
            double wgCoupling = 0.0;
            double wgLevel = 0.82;
            double bodyMorph = 0.25;
            double bodyInharm = 0.0;
            double bodyDecay = 1.6;
            double bodyTilt = 0.10;
            double bodyTuneSt = 0.0;
            double bodyLevel = 0.58;
            double morph = 0.0;
            double formantMix = 0.28;
            double formantVowel = 0.35;
            double formantShiftSt = 0.0;
            double formantSkirt = 0.48;
            double filtCutoffBase = 8500.0;
            double logFiltCut = 13.05;
            double filtRes = 0.20;
            double filtDrive = 0.16;
            double filtEnvAmt = 0.18;
            double filtKeyTrack = 0.50;
            double velToExc = 0.70;
            double velToAmp = 0.60;
            double stereoWidth = 1.15;
            double freeEgRate = 1.0;
        };

        auto fillVoiceChunk = [&](const ModSums& sums) noexcept HBA_NONBLOCKING -> VoiceChunkParams {
            auto vm = [&](ParamId id) noexcept HBA_NONBLOCKING -> double { return Matrix::moved(params, sums, id); };
            VoiceChunkParams vp{};
            const double morphVal = std::clamp(vm(ParamId::morph), 0.0, 1.0);
            const double morphDepth = std::clamp(vm(ParamId::morphDepth), 0.0, 1.0);
            const double mSweep = morphVal * morphDepth; // Exact 0.0 when morph == 0!
            vp.morph = morphVal;

            vp.excForce = std::clamp(vm(ParamId::excForce) + 0.14 * mSweep, 0.0, 1.0);
            vp.excPos = std::clamp(vm(ParamId::excPos) + 0.18 * mSweep, 0.05, 0.95);
            vp.excHardness = std::clamp(vm(ParamId::excHardness) + 0.22 * mSweep, 0.0, 1.0);
            vp.excBurstMs = std::clamp(vm(ParamId::excBurstMs), 1.0, 180.0);
            vp.excNoiseAmt = std::clamp(vm(ParamId::excNoiseAmt), 0.0, 1.0);
            vp.excNoiseFreq = std::clamp(vm(ParamId::excNoiseFreq), 200.0, 14000.0);
            vp.excNoiseSkirt = std::clamp(vm(ParamId::excNoiseSkirt) + 0.16 * mSweep, 0.0, 1.0);
            vp.excNoiseKeyTrk = std::clamp(vm(ParamId::excNoiseKeyTrk), 0.0, 1.0);
            vp.excLevel = std::clamp(vm(ParamId::excLevel), 0.0, 1.0);

            vp.vpmMult = vpmFreqMultiplier(vm(ParamId::vpmRatio), vm(ParamId::vpmFine), vpmRatioLock);
            vp.vpmIndex = std::clamp(vm(ParamId::vpmIndex) + 0.24 * mSweep, 0.0, 1.0);
            vp.vpmFeedback = std::clamp(vm(ParamId::vpmFeedback) + 0.16 * mSweep, 0.0, 1.0);
            vp.vpmShape = std::clamp(vm(ParamId::vpmShape) + 0.20 * mSweep, 0.0, 1.0);
            vp.vpmToRes = std::clamp(vm(ParamId::vpmToRes), 0.0, 1.0);
            vp.vpmDirect = std::clamp(vm(ParamId::vpmDirect), 0.0, 1.0);
            vp.subLevel = std::clamp(vm(ParamId::subLevel), 0.0, 1.0);
            vp.subWarmth = std::clamp(vm(ParamId::subWarmth), 0.0, 1.0);
            vp.uniDetuneCents = 32.0 * std::clamp(vm(ParamId::unisonDetune), 0.0, 1.0);

            vp.wgDecay = std::clamp(vm(ParamId::wgDecay) * 0.001, 0.04, 16.0);
            vp.wgDamp = std::clamp(vm(ParamId::wgDamp) - 0.12 * mSweep, 0.0, 1.0);
            vp.wgDispersion = std::clamp(vm(ParamId::wgDispersion) + 0.28 * mSweep, 0.0, 1.0);
            vp.wgNonlin = std::clamp(vm(ParamId::wgNonlin) + 0.18 * mSweep, 0.0, 1.0);
            vp.wgCoupling = std::clamp(vm(ParamId::wgCoupling), -1.0, 1.0);
            vp.wgLevel = std::clamp(vm(ParamId::wgLevel), 0.0, 1.0);

            vp.bodyMorph = std::clamp(vm(ParamId::bodyMorph) + 0.55 * mSweep, 0.0, 1.0);
            vp.bodyInharm = std::clamp(vm(ParamId::bodyInharm) + 0.22 * mSweep, -1.0, 1.0);
            vp.bodyDecay = std::clamp(vm(ParamId::bodyDecay) * 0.001, 0.04, 12.0);
            vp.bodyTilt = std::clamp(vm(ParamId::bodyTilt) + 0.18 * mSweep, -1.0, 1.0);
            vp.bodyTuneSt = std::clamp(vm(ParamId::bodyTune), -24.0, 24.0);
            vp.bodyLevel = std::clamp(vm(ParamId::bodyLevel), 0.0, 1.0);

            vp.formantMix = std::clamp(vm(ParamId::formantMix), 0.0, 1.0);
            vp.formantVowel = std::clamp(vm(ParamId::formantVowel) + 0.34 * mSweep, 0.0, 1.0);
            vp.formantShiftSt = std::clamp(vm(ParamId::formantShift), -24.0, 24.0);
            vp.formantSkirt = std::clamp(vm(ParamId::formantSkirt) + 0.16 * mSweep, 0.0, 1.0);

            vp.filtCutoffBase = std::clamp(vm(ParamId::filtCutoff), 20.0, 20000.0);
            vp.logFiltCut = std::log2(vp.filtCutoffBase);
            vp.filtRes = std::clamp(vm(ParamId::filtRes), 0.0, 1.0);
            vp.filtDrive = std::clamp(vm(ParamId::filtDrive), 0.0, 1.0);
            vp.filtEnvAmt = std::clamp(vm(ParamId::filtEnvAmt), -1.0, 1.0);
            vp.filtKeyTrack = std::clamp(vm(ParamId::filtKeyTrack), 0.0, 1.0);

            vp.velToExc = std::clamp(vm(ParamId::velToExc), 0.0, 1.0);
            vp.velToAmp = std::clamp(vm(ParamId::velToAmp), 0.0, 1.0);
            vp.stereoWidth = std::clamp(vm(ParamId::stereoWidth), 0.0, 2.0);
            vp.freeEgRate = hba::dsp::laneSpeedStep(std::clamp(vm(ParamId::freeEgRate), 0.25, 4.0));
            return vp;
        };

        int pos = 0;
        while (pos < numSamples) {
            const int chunk = std::min(kControlBlock, numSamples - pos);

            // Identify lead (newest active) voice for shared destinations and telemetry.
            int leadVoice = -1;
            std::uint64_t newestAge = 0;
            for (int i = 0; i < kMaxVoices; ++i) {
                const auto& v = voices[static_cast<std::size_t>(i)];
                if (v.active && v.age >= newestAge) {
                    newestAge = v.age;
                    leadVoice = i;
                }
            }
            leadVoiceFinal = leadVoice;

            double motionScale = std::clamp(static_cast<double>(params[ParamId::motion]), 0.0, 1.0);
            if (leadVoice >= 0) {
                const auto& lv = voices[static_cast<std::size_t>(leadVoice)];
                modSources[static_cast<std::size_t>(ModSource::modEnv)] = lv.modEnv.value;
                modSources[static_cast<std::size_t>(ModSource::ampEnv)] = lv.ampEnv.value;
                modSources[static_cast<std::size_t>(ModSource::key)] =
                    std::clamp((lv.currentPitch - 60.0) / 48.0, -1.0, 1.0);
                modSources[static_cast<std::size_t>(ModSource::vel)] = lv.velocity;
                modSources[static_cast<std::size_t>(ModSource::voiceRnd)] = lv.voiceRnd;
                const float chP = (lv.memberChannel > 1) ? chPress[static_cast<std::size_t>(lv.memberChannel)] : 0.0f;
                modSources[static_cast<std::size_t>(ModSource::pressure)] =
                    std::max(expression.pressure, std::max(chP, lv.notePressure));
                modSources[static_cast<std::size_t>(ModSource::slide)] =
                    (lv.memberChannel > 1)
                        ? std::clamp(expression.slide + chSlide[static_cast<std::size_t>(lv.memberChannel)], -1.0f,
                                     1.0f)
                        : expression.slide;
                modSources[static_cast<std::size_t>(ModSource::bend)] =
                    (lv.memberChannel > 1)
                        ? std::clamp(static_cast<double>(expression.pitchBend) +
                                         static_cast<double>(chBendSt[static_cast<std::size_t>(lv.memberChannel)]) /
                                             std::max(1.0, static_cast<double>(memberBendRangeSt)),
                                     -1.0, 1.0)
                        : static_cast<double>(expression.pitchBend);
                for (int fl = 0; fl < kFreeEgCount; ++fl) {
                    const float fv =
                        evalFreeEgLane(freeCurves[static_cast<std::size_t>(fl)], lv.freeEgPhase, freeEgMode) *
                        static_cast<float>(motionScale);
                    modSources[static_cast<std::size_t>(freeEgSource(fl))] = fv;
                    leadFreeVals[static_cast<std::size_t>(fl)] = fv;
                }
                leadFreePhase = static_cast<float>(mapFreeEgPhase(lv.freeEgPhase, freeEgMode));
            } else {
                modSources[static_cast<std::size_t>(ModSource::modEnv)] = 0.0;
                modSources[static_cast<std::size_t>(ModSource::ampEnv)] = 0.0;
                modSources[static_cast<std::size_t>(ModSource::pressure)] = expression.pressure;
                modSources[static_cast<std::size_t>(ModSource::slide)] = expression.slide;
                modSources[static_cast<std::size_t>(ModSource::bend)] = expression.pitchBend;
                for (int fl = 0; fl < kFreeEgCount; ++fl) {
                    modSources[static_cast<std::size_t>(freeEgSource(fl))] = 0.0;
                    leadFreeVals[static_cast<std::size_t>(fl)] = 0.0f;
                }
                leadFreePhase = 0.0f;
            }

            // Evaluate 4 shared Motion modulators & 48-slot via-scaled Matrix!
            if (transport.playing)
                internalPpq = transport.ppq + beatsPerSample * static_cast<double>(pos);
            laneClock.hostPpq = internalPpq;
            laneClock.freeSec = freeClockSec;
            lastLiveMods = hba::core::runModulators<MotionTraits>(params, routes, modCurves, laneClock, modSources,
                                                                  motionScale, &modPlayback);
            lastSums = Matrix::sums(routes, modSources);

            auto mv = [&](ParamId id) noexcept HBA_NONBLOCKING -> double {
                return Matrix::moved(params, lastSums, id);
            };

            const VoiceChunkParams leadChunk = fillVoiceChunk(lastSums);
            std::array<VoiceChunkParams, kVoiceSlots> voiceChunk{};
            for (int vi = 0; vi < kVoiceSlots; ++vi) {
                const auto& v = slots[static_cast<std::size_t>(vi)];
                if (!v.active)
                    continue;
                if (!hasVoiceRoutes || vi == leadVoice) {
                    voiceChunk[static_cast<std::size_t>(vi)] = leadChunk;
                } else {
                    ModSourceValues vSrc = modSources;
                    vSrc[static_cast<std::size_t>(ModSource::modEnv)] = v.modEnv.value;
                    vSrc[static_cast<std::size_t>(ModSource::ampEnv)] = v.ampEnv.value;
                    vSrc[static_cast<std::size_t>(ModSource::key)] =
                        std::clamp((v.currentPitch - 60.0) / 48.0, -1.0, 1.0);
                    vSrc[static_cast<std::size_t>(ModSource::vel)] = v.velocity;
                    vSrc[static_cast<std::size_t>(ModSource::voiceRnd)] = v.voiceRnd;
                    const float chP = (v.memberChannel > 1) ? chPress[static_cast<std::size_t>(v.memberChannel)] : 0.0f;
                    vSrc[static_cast<std::size_t>(ModSource::pressure)] =
                        std::max(expression.pressure, std::max(chP, v.notePressure));
                    vSrc[static_cast<std::size_t>(ModSource::slide)] =
                        (v.memberChannel > 1)
                            ? std::clamp(expression.slide + chSlide[static_cast<std::size_t>(v.memberChannel)], -1.0f,
                                         1.0f)
                            : expression.slide;
                    vSrc[static_cast<std::size_t>(ModSource::bend)] =
                        (v.memberChannel > 1)
                            ? std::clamp(static_cast<double>(expression.pitchBend) +
                                             static_cast<double>(chBendSt[static_cast<std::size_t>(v.memberChannel)]) /
                                                 std::max(1.0, static_cast<double>(memberBendRangeSt)),
                                         -1.0, 1.0)
                            : static_cast<double>(expression.pitchBend);
                    for (int fl = 0; fl < kFreeEgCount; ++fl) {
                        vSrc[static_cast<std::size_t>(freeEgSource(fl))] =
                            evalFreeEgLane(freeCurves[static_cast<std::size_t>(fl)], v.freeEgPhase, freeEgMode) *
                            static_cast<float>(motionScale);
                    }
                    const ModSums vSums = Matrix::sums(routes, vSrc);
                    voiceChunk[static_cast<std::size_t>(vi)] = fillVoiceChunk(vSums);
                }
            }

            // Member fingers touch the physical model directly, including patches with no matrix routes.
            // At rest the preset owns the strike. Moving towards an end progressively shortens the contact arm.
            const double touchAlpha = 1.0 - std::exp(-static_cast<double>(chunk) / (0.009 * sampleRate));
            for (std::size_t i = 0; i < slots.size(); ++i) {
                auto& v = slots[i];
                if (!v.active || v.memberChannel <= 1)
                    continue;
                auto& vp = voiceChunk[i];
                const auto ch = static_cast<std::size_t>(v.memberChannel);
                const double press = v.held ? std::max(chPress[ch], v.notePressure) : 0.0;
                if (v.held)
                    v.contactTravel += (chSlide[ch] - v.contactTravel) * touchAlpha;
                const double slide = v.contactTravel;
                vp.excPos += 0.82 * slide * (slide > 0 ? 0.95 - vp.excPos : vp.excPos - 0.05);
                vp.excForce += (1.0 - vp.excForce) * (0.72 * press);
                vp.excHardness = std::clamp(vp.excHardness + 0.22 * press + 0.18 * slide, 0.0, 1.0);
                vp.wgNonlin += (1.0 - vp.wgNonlin) * (0.24 * press);
                vp.wgDamp =
                    std::clamp(vp.wgDamp - 0.12 * slide +
                                   (v.ampEnv.stage == AdsrEnv::Stage::release ? 0.15 * (v.ampEnv.lift - 1.0) : 0.0),
                               0.0, 1.0);
            }

            // Envelopes & shared chamber/output settings for this control chunk
            const AdsrCoefs ampCoefs = makeAdsrCoefs(sampleRate, mv(ParamId::ampAttack), mv(ParamId::ampDecay),
                                                     mv(ParamId::ampSustain), mv(ParamId::ampRelease));
            const AdsrCoefs modCoefs = makeAdsrCoefs(sampleRate, mv(ParamId::modEnvAttack), mv(ParamId::modEnvDecay),
                                                     mv(ParamId::modEnvSustain), mv(ParamId::modEnvRelease));

            const double strikeInMs = std::clamp(mv(ParamId::ampAttack), 0.5, kRingOutMaxMs);
            const double strikeInStep = 1000.0 / (strikeInMs * sampleRate);
            const double ringOutStep = 1000.0 / (std::max(strikeInMs, kRingOutMinMs) * sampleRate);

            // Glide reaches 90% in glideMs (-ln(0.1) = 2.302585), matching voicing().glideProgress exactly!
            const double glideMs = std::clamp(mv(ParamId::glideMs), 0.0, 500.0);
            const double glideAlpha =
                (glideMs <= 0.1) ? 1.0 : (1.0 - std::exp(-2.302585092994046 / (glideMs * 0.001 * sampleRate)));

            const double roomMix = std::clamp(mv(ParamId::roomMix), 0.0, 1.0);
            const double tankMix = std::clamp(mv(ParamId::tankMix), 0.0, 1.0);
            const double tankSize = std::clamp(mv(ParamId::tankSize), 0.0, 1.0);
            const double tankDecay = std::clamp(mv(ParamId::tankDecay), 0.0, 0.96);
            const double tankGlide = std::clamp(mv(ParamId::tankGlide), -12.0, 12.0);
            const double tankDamp = std::clamp(mv(ParamId::tankDamp), 0.0, 1.0);
            const double tankSpin = std::clamp(mv(ParamId::tankSpin), 0.0, 1.0);
            const double masterWidth = std::clamp(mv(ParamId::stereoWidth), 0.0, 2.0);
            const double targetOutGain = hba::dsp::dbToGain(std::clamp(mv(ParamId::outputGain), -24.0, 12.0));

            // Precompute per-voice modal bank & formant band coefficients once per 32-sample chunk;
            // waveguide tuning & note pitch update smoothly from smoothed voice state so glides never staircase!
            std::array<double, kVoiceSlots> voiceBendOffset{};
            std::array<bool, kVoiceSlots> voiceGliding{};

            const double chunkFormAlpha = 1.0 - std::exp(-static_cast<double>(chunk) / (0.002 * sampleRate));

            for (int vi = 0; vi < kVoiceSlots; ++vi) {
                const auto vu = static_cast<std::size_t>(vi);
                auto& v = slots[vu];
                if (!v.active)
                    continue;
                const auto& vp = voiceChunk[vu];

                const double masterBend = expression.hasMasterBendSt
                                              ? static_cast<double>(expression.masterBendSt)
                                              : static_cast<double>(expression.pitchBend) * bendRangeSt;
                const double chBend = (v.memberChannel > 1)
                                          ? static_cast<double>(chBendSt[static_cast<std::size_t>(v.memberChannel)])
                                          : 0.0;
                v.targetPitch = tuning.keyMidi(v.midiNote);
                voiceBendOffset[vu] = octShiftSt + masterBend + chBend;
                voiceGliding[vu] = std::abs(v.targetPitch - v.currentPitch) > 1.0e-4;

                const double glideDelta = v.currentPitch - v.targetPitch;
                const double hz =
                    std::clamp(tuning.noteToHz(v.midiNote, glideDelta + voiceBendOffset[vu], v.chunkNoteRatio), 16.35,
                               0.22 * osSr);

                const double effDamp = v.sm.init ? v.sm.wgDamp : vp.wgDamp;
                const double effDisp = v.sm.init ? v.sm.wgDispersion : vp.wgDispersion;
                v.waveguideTuning(computeWaveguideTuning, hz, osSr, vp.wgDecay, effDamp, effDisp, wgModel);
                v.modalBank(
                    [](BodyMaterial material, double morph, double inharm, double decay, double tilt, double tuneSt,
                       double baseHz, double strikePos, double rate) noexcept HBA_NONBLOCKING {
                        return resolveModalBank({material, morph, inharm, decay, tilt, tuneSt, baseHz, strikePos},
                                                rate);
                    },
                    bodyMaterial, vp.bodyMorph, vp.bodyInharm, vp.bodyDecay, vp.bodyTilt, vp.bodyTuneSt, hz, vp.excPos,
                    osSr);

                if (!v.sm.init) {
                    v.sm.formantVowel = vp.formantVowel;
                    v.sm.formantShiftSt = vp.formantShiftSt;
                    v.sm.formantSkirt = vp.formantSkirt;
                } else {
                    v.sm.formantVowel += (vp.formantVowel - v.sm.formantVowel) * chunkFormAlpha;
                    v.sm.formantShiftSt += (vp.formantShiftSt - v.sm.formantShiftSt) * chunkFormAlpha;
                    v.sm.formantSkirt += (vp.formantSkirt - v.sm.formantSkirt) * chunkFormAlpha;
                }
                const double effFormMix = v.sm.init ? v.sm.formantMix : vp.formantMix;
                v.formantBank(
                    [](double mix, double vowel, double shiftSt, double skirt, double rate) noexcept HBA_NONBLOCKING {
                        return FormantCavity::coefficients(resolveFormants({mix, vowel, shiftSt, skirt}, rate), rate);
                    },
                    effFormMix, v.sm.formantVowel, v.sm.formantShiftSt, v.sm.formantSkirt, osSr);
            }

            double leadEffectiveFiltHz = leadChunk.filtCutoffBase;

            // Inner sample loop for this 32-sample control chunk
            for (int s = 0; s < chunk; ++s) {
                std::array<float, 4> osL{0.0f, 0.0f, 0.0f, 0.0f};
                std::array<float, 4> osR{0.0f, 0.0f, 0.0f, 0.0f};

                for (int vi = 0; vi < kVoiceSlots; ++vi) {
                    const auto vu = static_cast<std::size_t>(vi);
                    auto& v = slots[vu];
                    if (!v.active)
                        continue;

                    const auto& vp = voiceChunk[vu];
                    v.currentPitch += (v.targetPitch - v.currentPitch) * glideAlpha;

                    // Advance per-voice Free EG gesture phase (synced to host BPM and Free EG Bars!).
                    if (freeEgMode != FreeEgMode::off) {
                        const double barsPerSec = (bpm / 240.0) * vp.freeEgRate / std::max(0.25, freeEgBars);
                        v.freeEgPhase += barsPerSec / sampleRate;
                    }

                    const double amp = v.ampEnv.tick(ampCoefs);
                    const double menv = v.modEnv.tick(modCoefs);
                    v.fade = v.ringingOut ? v.fade - ringOutStep : std::min(1.0, v.fade + strikeInStep);
                    if (!v.ampEnv.active() || v.fade <= 0.0) {
                        v.active = false;
                        v.held = false;
                        v.sustained = false;
                        continue;
                    }

                    peakAmpEnv = std::max(peakAmpEnv, amp);
                    peakModEnv = std::max(peakModEnv, menv);

                    // Seed or smooth hot per-voice parameters (1.5 ms smoothing eliminates automation zipper noise!).
                    if (!v.sm.init) {
                        v.sm.excForce = vp.excForce;
                        v.sm.excPos = vp.excPos;
                        v.sm.excHardness = vp.excHardness;
                        v.sm.excNoiseAmt = vp.excNoiseAmt;
                        v.sm.excLevel = vp.excLevel;
                        v.sm.vpmIndex = vp.vpmIndex;
                        v.sm.vpmFeedback = vp.vpmFeedback;
                        v.sm.vpmShape = vp.vpmShape;
                        v.sm.vpmToRes = vp.vpmToRes;
                        v.sm.vpmDirect = vp.vpmDirect;
                        v.sm.subLevel = vp.subLevel;
                        v.sm.wgDamp = vp.wgDamp;
                        v.sm.wgDispersion = vp.wgDispersion;
                        v.sm.wgNonlin = vp.wgNonlin;
                        v.sm.wgCoupling = vp.wgCoupling;
                        v.sm.wgLevel = vp.wgLevel;
                        v.sm.bodyLevel = vp.bodyLevel;
                        v.sm.formantMix = vp.formantMix;
                        v.sm.logFiltCut = vp.logFiltCut;
                        v.sm.filtRes = vp.filtRes;
                        v.sm.filtDrive = vp.filtDrive;
                        v.sm.init = true;
                    } else {
                        v.sm.excForce += (vp.excForce - v.sm.excForce) * paramAlpha;
                        v.sm.excPos += (vp.excPos - v.sm.excPos) * paramAlpha;
                        v.sm.excHardness += (vp.excHardness - v.sm.excHardness) * paramAlpha;
                        v.sm.excNoiseAmt += (vp.excNoiseAmt - v.sm.excNoiseAmt) * paramAlpha;
                        v.sm.excLevel += (vp.excLevel - v.sm.excLevel) * paramAlpha;
                        v.sm.vpmIndex += (vp.vpmIndex - v.sm.vpmIndex) * paramAlpha;
                        v.sm.vpmFeedback += (vp.vpmFeedback - v.sm.vpmFeedback) * paramAlpha;
                        v.sm.vpmShape += (vp.vpmShape - v.sm.vpmShape) * paramAlpha;
                        v.sm.vpmToRes += (vp.vpmToRes - v.sm.vpmToRes) * paramAlpha;
                        v.sm.vpmDirect += (vp.vpmDirect - v.sm.vpmDirect) * paramAlpha;
                        v.sm.subLevel += (vp.subLevel - v.sm.subLevel) * paramAlpha;
                        v.sm.wgDamp += (vp.wgDamp - v.sm.wgDamp) * paramAlpha;
                        v.sm.wgDispersion += (vp.wgDispersion - v.sm.wgDispersion) * paramAlpha;
                        v.sm.wgNonlin += (vp.wgNonlin - v.sm.wgNonlin) * paramAlpha;
                        v.sm.wgCoupling += (vp.wgCoupling - v.sm.wgCoupling) * paramAlpha;
                        v.sm.wgLevel += (vp.wgLevel - v.sm.wgLevel) * paramAlpha;
                        v.sm.bodyLevel += (vp.bodyLevel - v.sm.bodyLevel) * paramAlpha;
                        v.sm.formantMix += (vp.formantMix - v.sm.formantMix) * paramAlpha;
                        v.sm.logFiltCut += (vp.logFiltCut - v.sm.logFiltCut) * paramAlpha;
                        v.sm.filtRes += (vp.filtRes - v.sm.filtRes) * paramAlpha;
                        v.sm.filtDrive += (vp.filtDrive - v.sm.filtDrive) * paramAlpha;
                    }

                    v.sm.levelVelocity += (static_cast<double>(v.velocity) - v.sm.levelVelocity) * paramAlpha;
                    v.sm.excVelocity += (static_cast<double>(v.velocity) - v.sm.excVelocity) * paramAlpha;
                    const double velExcScale = 1.0 - vp.velToExc + vp.velToExc * v.sm.excVelocity;
                    const double velAmpScale = 1.0 - vp.velToAmp + vp.velToAmp * v.sm.levelVelocity;
                    const double glideDeltaNow = v.currentPitch - v.targetPitch;
                    const double noteHz =
                        std::clamp(tuning.noteToHz(v.midiNote, glideDeltaNow + voiceBendOffset[vu], v.noteRatio), 16.35,
                                   0.22 * osSr);
                    if (voiceGliding[vu]) {
                        v.waveguideTuning(computeWaveguideTuning, noteHz, osSr, vp.wgDecay, v.sm.wgDamp,
                                          v.sm.wgDispersion, wgModel);
                    }
                    const double ampGate = v.held || v.sustained ? 1.0 : 0.0;
                    const double contactTarget =
                        v.held && v.memberChannel > 1
                            ? std::max(chPress[static_cast<std::size_t>(v.memberChannel)], v.notePressure)
                            : 0.0;
                    v.contact += (contactTarget - v.contact) * paramAlpha;
                    const double rubbing = v.contact * v.contact;

                    // Compute keytracked + envelope-modulated post-filter spec
                    const double keyOct = (v.currentPitch - 60.0) / 12.0;
                    const double filtCutHz =
                        std::clamp(v.cutoffHz(v.sm.logFiltCut + keyOct * vp.filtKeyTrack + menv * vp.filtEnvAmt * 5.0),
                                   20.0, std::min(20000.0, 0.44 * osSr));
                    if (vi == leadVoice)
                        leadEffectiveFiltHz = filtCutHz;
                    const auto& filter = v.filterCoefs(
                        [](FilterModel model, double hz, double res, double drive,
                           double rate) noexcept HBA_NONBLOCKING {
                            return PostFilter::coefficients({model, hz, res, drive}, rate);
                        },
                        filtModel, filtCutHz, v.sm.filtRes, v.sm.filtDrive, osSr);
                    const auto& exciter = v.exciterCoefs(HybridExciterA::coefficients, osSr, noteHz, vp.excNoiseFreq,
                                                         vp.excNoiseSkirt, vp.excNoiseKeyTrk, vp.excBurstMs);
                    const auto& wgT = v.waveguideTuning.value();
                    const auto& mBank = v.modalBank.value();
                    // Apply per-sample smoothed formant mix cleanly so fast automation never zippers!
                    const auto& formants = v.formantBank.value();
                    const double smMix = std::clamp(v.sm.formantMix, 0.0, 1.0);
                    const double dryGain = 1.0 - smMix * (0.66 + 0.30 * v.sm.formantSkirt);
                    const double wetGain = smMix * (0.82 + 0.28 * v.sm.formantSkirt);

                    // Subtle per-voice stereo voice-spread pan
                    const double voicePan = static_cast<double>(v.voiceRnd) * 0.14 * std::min(1.0, vp.stereoWidth);
                    const double vPanL = 1.0 - voicePan;
                    const double vPanR = 1.0 + voicePan;

                    const double fade = v.fade * v.fade * (3.0 - 2.0 * v.fade);
                    const double voiceGain = amp * velAmpScale * 0.40 * fade;

                    for (int k = 0; k < os; ++k) {
                        // 1. Exciter A: Physical Impulse/Bow/Blow + Unvoiced Formant Spectral Noise
                        double contDrive = 0.0;
                        double transExc = 0.0;
                        const double excA =
                            v.exciterA.tick(excModel, osSr, noteHz, v.sm.excForce, v.sm.excHardness, v.sm.excNoiseAmt,
                                            exciter, velExcScale, ampGate, rubbing, contDrive, transExc);

                        // 2. Exciter B: VPM + Self-Feedback + Ring/Sync
                        double vpmL = 0.0, vpmR = 0.0, vpmM = 0.0;
                        v.exciterB.tickStereo(vpmMode, osSr, noteHz, vp.vpmMult, v.sm.vpmIndex, v.sm.vpmFeedback,
                                              v.sm.vpmShape, uniIdx, uniCount, vp.uniDetuneCents, uniPanL, uniPanR,
                                              vpmL, vpmR, vpmM);

                        // Scale continuous VPM resonator drive by loop absorption (1 - loopGain) so resonant Q stays
                        // pure, while letting the initial strike burst inject crisp impulsive VPM transient harmonics!
                        const double loopAbsorb = std::clamp(1.0 - wgT.loopGain, 0.002, 0.5);
                        const double vpmBurst = v.exciterA.burstEnv * 0.44;
                        const double vpmSustain = (0.014 + 0.42 * loopAbsorb) * (0.34 + 0.66 * menv);
                        const double totalExc = excA * v.sm.excLevel + vpmM * v.sm.vpmToRes * (vpmBurst + vpmSustain);
                        const double totalCont =
                            contDrive * (1.0 + 0.23 * v.contact) * v.sm.excLevel + vpmM * v.sm.vpmToRes * 0.08;

                        // 3. Dual-Coupled Nonlinear Resonators (Waveguide + 16-Mode Modal Body)
                        double bodyIn = 0.0;
                        double wgOut = 0.0;
                        double bodyL = 0.0;
                        double bodyR = 0.0;
                        double bodyMono = 0.0;

                        // Strictly passive bidirectional coupling gain bounded to |k| <= 0.11!
                        const double cpl =
                            (resRouting == ResRouting::coupled) ? std::clamp(v.sm.wgCoupling * 0.11, -0.11, 0.11) : 0.0;
                        const double scatterBack = std::tanh(v.bodyScatterPrev * 1.1) * cpl;

                        // Bridge admittance keeps Series/Coupled matched to Parallel/Split without double-resonating
                        // f0!
                        const double bridgeAdm = 0.095 / std::sqrt(std::max(0.14, vp.bodyDecay));

                        switch (resRouting) {
                        case ResRouting::series: {
                            wgOut = v.waveguide.processSample(totalExc, totalCont, 0.0, wgT, wgModel, v.sm.wgNonlin,
                                                              v.sm.excPos, osSr);
                            bodyIn = wgOut * bridgeAdm + totalExc * 1.15;
                            v.body.processStereo(bodyIn, mBank, vp.stereoWidth, bodyL, bodyR, bodyMono);
                            break;
                        }
                        case ResRouting::parallel: {
                            wgOut = v.waveguide.processSample(totalExc, totalCont, 0.0, wgT, wgModel, v.sm.wgNonlin,
                                                              v.sm.excPos, osSr);
                            bodyIn = totalExc * 1.95;
                            v.body.processStereo(bodyIn, mBank, vp.stereoWidth, bodyL, bodyR, bodyMono);
                            break;
                        }
                        case ResRouting::coupled: {
                            wgOut = v.waveguide.processSample(totalExc, totalCont, scatterBack, wgT, wgModel,
                                                              v.sm.wgNonlin, v.sm.excPos, osSr);
                            bodyIn = totalExc * 1.25 + wgOut * bridgeAdm * (0.90 + 0.40 * std::abs(v.sm.wgCoupling));
                            v.body.processStereo(bodyIn, mBank, vp.stereoWidth, bodyL, bodyR, bodyMono);
                            break;
                        }
                        case ResRouting::split: {
                            // Split: sharp transient excites 16-mode body, sustained body/VPM excites waveguide!
                            const double sustainExc = totalExc - transExc * v.sm.excLevel * 0.55;
                            wgOut = v.waveguide.processSample(sustainExc, totalCont, 0.0, wgT, wgModel, v.sm.wgNonlin,
                                                              v.sm.excPos, osSr);
                            bodyIn = transExc * v.sm.excLevel * 2.25 + vpmM * v.sm.vpmToRes * 0.14;
                            v.body.processStereo(bodyIn, mBank, vp.stereoWidth, bodyL, bodyR, bodyMono);
                            break;
                        }
                        case ResRouting::count:
                        default:
                            break;
                        }
                        v.bodyScatterPrev = bodyMono;

                        // Mix Waveguide + 16-Mode Modal Body + Direct VPM layer (calibrated to match within ~3 dB!)
                        const double wgSoft = 2.4 * std::tanh(wgOut * 0.92);
                        double sigL =
                            wgSoft * v.sm.wgLevel * vPanL + bodyL * v.sm.bodyLevel + vpmL * v.sm.vpmDirect * 0.85;
                        double sigR =
                            wgSoft * v.sm.wgLevel * vPanR + bodyR * v.sm.bodyLevel + vpmR * v.sm.vpmDirect * 0.85;

                        // 4. 3-Band Parallel Formant Skirt Cavity
                        sigL = v.formantL.process(sigL, formants, dryGain, wetGain);
                        sigR = v.formantR.process(sigR, formants, dryGain, wetGain);

                        // 5. Nonlinear Sculpt Post-Filter + ADAA2 Stage Warmth
                        sigL = v.filterL.process(sigL, filter);
                        sigR = v.filterR.process(sigR, filter);

                        // 6. Clean Pitch-Locked Sub Anchor (bypasses inharmonicity & dispersion for rock-solid club low
                        // end!)
                        if (v.sm.subLevel > 1.0e-5) {
                            const double subHz = std::clamp(noteHz * subMult, 16.0, 0.42 * osSr);
                            v.subPhase = wrapPhase01(v.subPhase + subHz / osSr);
                            const double pureSine = std::sin(kTwoPi * v.subPhase);
                            const double warmTri = std::tanh(pureSine * 1.85) / std::tanh(1.85);
                            const double subSig =
                                (pureSine * (1.0 - vp.subWarmth) + warmTri * vp.subWarmth) * v.sm.subLevel * 0.56;
                            sigL += subSig;
                            sigR += subSig;
                        }

                        osL[static_cast<std::size_t>(k)] += static_cast<float>(sigL * voiceGain);
                        osR[static_cast<std::size_t>(k)] += static_cast<float>(sigR * voiceGain);
                    }

                    peakWgEnergy = std::max(peakWgEnergy, v.waveguide.energyEnv);
                    peakBodyEnergy = std::max(peakBodyEnergy, v.body.energyEnv);
                }

                // Decimate oversampled stereo voice bus back to base sample rate via HIIR polyphase halfband!
                double yL = 0.0;
                double yR = 0.0;
                if (os == 1) {
                    yL = static_cast<double>(osL[0]);
                    yR = static_cast<double>(osR[0]);
                } else if (os == 2) {
                    yL = static_cast<double>(decim2L.process(osL.data()));
                    yR = static_cast<double>(decim2R.process(osR.data()));
                } else {
                    yL = static_cast<double>(decim4L.process(osL.data()));
                    yR = static_cast<double>(decim4R.process(osR.data()));
                }

                // Master 10 Hz DC blocker before Spatial Chamber
                const double dcL = yL - dcPrevInL + dcCoeff * dcPrevOutL;
                dcPrevInL = yL;
                dcPrevOutL = dcL;
                const double dcR = yR - dcPrevInR + dcCoeff * dcPrevOutR;
                dcPrevInR = yR;
                dcPrevOutR = dcR;
                yL = dcL;
                yR = dcR;

                // Spatial Acoustic Chamber (Early-Reflection Micro-Room + Glide Diffusion Tank)
                chamber.process(yL, yR, roomMix, tankMix, tankSize, tankDecay, tankGlide, tankDamp, tankSpin);

                // Mid/Side Stereo Width
                const double mid = 0.5 * (yL + yR);
                const double side = 0.5 * (yL - yR) * masterWidth;
                yL = mid + side;
                yR = mid - side;

                // Master output gain (smoothed) + protective sample-peak Limiter
                smoothOutGain += (targetOutGain - smoothOutGain) * gainAlpha;
                yL *= smoothOutGain;
                yR *= smoothOutGain;

                if (limitOn) {
                    const double gr = hba::dsp::softClipLinked(yL, yR, 0.82 * ceilingLin, ceilingLin);
                    worstGr = std::min(worstGr, gr);
                }

                if (!std::isfinite(yL))
                    yL = 0.0;
                if (!std::isfinite(yR))
                    yR = 0.0;

                const float fL = static_cast<float>(yL);
                const float fR = static_cast<float>(yR);
                outL[pos + s] = fL;
                outR[pos + s] = fR;

                blockPeakL = std::max(blockPeakL, std::abs(fL));
                blockPeakR = std::max(blockPeakR, std::abs(fR));
                sumSqL += yL * yL;
                sumSqR += yR * yR;
                sumProdLR += yL * yR;

                spectrum.push(0.5f * (fL + fR));
                if (++waveDecim >= 2) {
                    waveDecim = 0;
                    waveRingL[static_cast<std::size_t>(waveWrite)] = fL;
                    waveRingR[static_cast<std::size_t>(waveWrite)] = fR;
                    waveWrite = (waveWrite + 1) & (kTelemetryWavePts - 1);
                }
            }

            // Advance Motion & transport clocks
            const double chunkSec = static_cast<double>(chunk) / sampleRate;
            const double chunkPpq = beatsPerSample * static_cast<double>(chunk);
            freeClockSec += chunkSec;
            internalPpq += chunkPpq;
            laneClock.noteSec += chunkSec;
            laneClock.notePpq += chunkPpq;

            lastLeadFiltHz = leadEffectiveFiltHz;
            pos += chunk;
        }

        // Publish rich lock-free TelemetrySnapshot for UI 3D Chamber, Formant Spectrum, Vectorscope, and Meters!
        int activeCount = 0;
        for (int i = 0; i < kMaxVoices; ++i) {
            const auto iu = static_cast<std::size_t>(i);
            const auto& v = voices[iu];
            telemetry.voices[iu] = {v.active, v.midiNote, static_cast<float>(v.ampEnv.value)};
            if (v.active)
                ++activeCount;
        }
        telemetry.activeVoices = activeCount;
        telemetry.active = (activeCount > 0) || (blockPeakL > 1.0e-5f) || (blockPeakR > 1.0e-5f);
        telemetry.sampleRate = static_cast<float>(sampleRate);
        telemetry.oversampling = os;
        telemetry.peakL = blockPeakL;
        telemetry.peakR = blockPeakR;
        telemetry.limiterGrDb = limitOn ? static_cast<float>(20.0 * std::log10(std::max(1.0e-4, worstGr))) : 0.0f;
        const double denom = std::sqrt(sumSqL * sumSqR);
        telemetry.stereoCorr = (denom > 1.0e-12) ? static_cast<float>(std::clamp(sumProdLR / denom, -1.0, 1.0)) : 1.0f;
        telemetry.ampEnvPeak = static_cast<float>(peakAmpEnv);
        telemetry.modEnvPeak = static_cast<float>(peakModEnv);
        telemetry.wgEnergy = static_cast<float>(std::clamp(peakWgEnergy, 0.0, 1.5));
        telemetry.bodyEnergy = static_cast<float>(std::clamp(peakBodyEnergy, 0.0, 1.5));

        telemetry.freeEgPhase = leadFreePhase;
        telemetry.freeEgValues = leadFreeVals;

        // Publish live modulated values (wrapping degrees cleanly via Matrix::shown) & lead-voice telemetry!
        modParams = Matrix::shown(params, lastSums);
        telemetry.modulated = modParams;

        const double mSweepTel = static_cast<double>(std::clamp(modParams[ParamId::morph], 0.0f, 1.0f)) *
                                 static_cast<double>(std::clamp(modParams[ParamId::morphDepth], 0.0f, 1.0f));
        telemetry.effectivePos =
            static_cast<float>(std::clamp(modParams[ParamId::excPos] + 0.18 * mSweepTel, 0.05, 0.95));
        telemetry.effectiveForce =
            static_cast<float>(std::clamp(modParams[ParamId::excForce] + 0.14 * mSweepTel, 0.0, 1.0));
        telemetry.effectiveDispersion =
            static_cast<float>(std::clamp(modParams[ParamId::wgDispersion] + 0.28 * mSweepTel, 0.0, 1.0));
        telemetry.effectiveVowel =
            static_cast<float>(std::clamp(modParams[ParamId::formantVowel] + 0.34 * mSweepTel, 0.0, 1.0));
        telemetry.effectiveSkirt =
            static_cast<float>(std::clamp(modParams[ParamId::formantSkirt] + 0.16 * mSweepTel, 0.0, 1.0));
        telemetry.effectiveFiltHz = static_cast<float>(std::clamp(lastLeadFiltHz, 20.0, 20000.0));
        telemetry.effectiveBodyMorph =
            static_cast<float>(std::clamp(modParams[ParamId::bodyMorph] + 0.55 * mSweepTel, 0.0, 1.0));
        telemetry.effectiveBodyInharm =
            static_cast<float>(std::clamp(modParams[ParamId::bodyInharm] + 0.22 * mSweepTel, -1.0, 1.0));

        if (leadVoiceFinal >= 0) {
            const auto& lv = voices[static_cast<std::size_t>(leadVoiceFinal)];
            const double fHz =
                std::clamp(tuning.noteToHz(lv.midiNote, (lv.currentPitch - lv.targetPitch) + octShiftSt), 20.0, 8000.0);
            telemetry.effectiveNoteHz = static_cast<float>(fHz);
            const int period = static_cast<int>(std::ceil(osSr / fHz));
            lv.waveguide.sampleStandingWave(telemetry.stringWave, period);
            for (int k = 0; k < kModalCount; ++k) {
                const auto ku = static_cast<std::size_t>(k);
                telemetry.modalEnergies[ku] = static_cast<float>(std::clamp(lv.body.modeEnv[ku] * 2.4, 0.0, 1.0));
            }
        } else {
            for (int i = 0; i < kTelemetryStringPts; ++i)
                telemetry.stringWave[static_cast<std::size_t>(i)] *= 0.85f;
            for (int k = 0; k < kModalCount; ++k)
                telemetry.modalEnergies[static_cast<std::size_t>(k)] *= 0.85f;
        }

        for (int i = 0; i < kTelemetryWavePts; ++i) {
            const int idx = (waveWrite + i) & (kTelemetryWavePts - 1);
            telemetry.outWaveL[static_cast<std::size_t>(i)] = waveRingL[static_cast<std::size_t>(idx)];
            telemetry.outWaveR[static_cast<std::size_t>(i)] = waveRingR[static_cast<std::size_t>(idx)];
        }
        telemetry.spectrum = spectrum.smoothed;
        for (int s = 0; s < kModSourceCount; ++s)
            telemetry.source[static_cast<std::size_t>(s)] = static_cast<float>(modSources[static_cast<std::size_t>(s)]);

        for (int m = 0; m < kModCount; ++m) {
            const auto mu = static_cast<std::size_t>(m);
            const auto time = hba::dsp::resolveLaneTime(lastLiveMods, m);
            telemetry.modTime[mu] = time;
            const double ph = hba::dsp::resolveLanePhase(lastLiveMods, m, laneClock);
            telemetry.modPhases[mu] = static_cast<float>(ph);
            telemetry.modClock[mu] = time.mode == hba::dsp::LaneMode::freeRun      ? laneClock.freeSec
                                     : time.mode == hba::dsp::LaneMode::freeRetrig ? laneClock.noteSec
                                     : time.mode == hba::dsp::LaneMode::sync       ? laneClock.hostPpq
                                                                                   : laneClock.notePpq;
            telemetry.modValues[mu] = static_cast<float>(modSources[static_cast<std::size_t>(modulatorSource(m))]);
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int maxBlockSize) { impl_->prepare(sampleRate, maxBlockSize); }
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }

void Engine::setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING {
    impl_->osOverride.store(factor, std::memory_order_relaxed);
}

int Engine::latencyForOversampling(int factor) noexcept HBA_NONBLOCKING {
    if (factor == 4)
        return 3;
    if (factor == 2)
        return 2;
    return 0;
}

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->modCurves = curves; }
void Engine::setFreeCurves(const FreeCurves& curves) noexcept HBA_NONBLOCKING { impl_->freeCurves = curves; }

void Engine::setVoicing(VoiceMode voiceMode, GlideMode glideMode) noexcept HBA_NONBLOCKING {
    impl_->setVoiceMode(voiceMode);
    impl_->lastGlideMode = glideMode;
}

void Engine::setTuning(const hba::dsp::TuningTable& table) noexcept HBA_NONBLOCKING { impl_->tuning = table; }

const hba::dsp::TuningTable& Engine::tuning() const noexcept HBA_NONBLOCKING { return impl_->tuning; }

void Engine::noteOn(int midiNote, float velocity, int memberChannel) noexcept HBA_NONBLOCKING {
    impl_->noteOn(midiNote, velocity, std::clamp(memberChannel, 1, 16), impl_->lastVoiceMode, impl_->lastGlideMode);
}

void Engine::noteOff(int midiNote, int memberChannel, float releaseVelocity) noexcept HBA_NONBLOCKING {
    if (memberChannel >= 2) {
        for (auto& v : impl_->voices)
            if (v.held && v.midiNote == midiNote && v.memberChannel == memberChannel)
                v.ampEnv.setReleaseVelocity(releaseVelocity);
    }
    impl_->noteOff(midiNote, std::clamp(memberChannel, 1, 16), impl_->lastVoiceMode);
}

void Engine::allNotesOff(int member) noexcept HBA_NONBLOCKING { impl_->releaseMidi(member); }
void Engine::setSustain(bool down, int member) noexcept HBA_NONBLOCKING { impl_->applySustain(down, member); }

void Engine::setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING {
    impl_->memberBendRangeSt = std::clamp(semitones, 1.0f, 96.0f);
}

void Engine::setChannelPitchBend(int channel, float semitones) noexcept HBA_NONBLOCKING {
    if (channel >= 1 && channel <= 16)
        impl_->chBendSt[static_cast<std::size_t>(channel)] = std::clamp(semitones, -96.0f, 96.0f);
}

void Engine::setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING {
    if (channel >= 1 && channel <= 16)
        impl_->chPress[static_cast<std::size_t>(channel)] = std::clamp(norm01, 0.0f, 1.0f);
}

void Engine::setChannelSlide(int channel, float normMinus1To1) noexcept HBA_NONBLOCKING {
    if (channel >= 1 && channel <= 16)
        impl_->chSlide[static_cast<std::size_t>(channel)] = std::clamp(normMinus1To1, -1.0f, 1.0f);
}

void Engine::setNotePressure(int midiNote, float norm01, int member) noexcept HBA_NONBLOCKING {
    const float pressure = std::clamp(norm01, 0.f, 1.f);
    impl_->monoStack.setPressure(midiNote, pressure, member);
    for (auto& v : impl_->voices)
        if (v.active && v.midiNote == midiNote && v.memberChannel != kAudition &&
            (!member || member == v.memberChannel))
            v.notePressure = pressure;
}

void Engine::clearNotePressures(int member) noexcept HBA_NONBLOCKING {
    impl_->monoStack.clearPressures(member);
    for (auto& v : impl_->voices)
        if (!member || member == v.memberChannel)
            v.notePressure = 0.f;
}

void Engine::clearMemberExpression() noexcept HBA_NONBLOCKING {
    impl_->chBendSt = {};
    impl_->chPress = {};
    impl_->chSlide = {};
    impl_->pedals = {};
    clearNotePressures();
}

void Engine::setTouchPlayState(bool active, int midiNote, int chordMode) noexcept HBA_NONBLOCKING {
    impl_->touchPacked.store(Impl::packTouch(active, midiNote, chordMode), std::memory_order_release);
}

void Engine::process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                     float* outR, int numSamples) noexcept HBA_NONBLOCKING {
    impl_->process(params, transport, expression, outL, outR, numSamples);
}

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept HBA_NONBLOCKING {
    // Each control at the end of its routes' travel that rings longest: a Motion lane or a macro may lengthen the
    // release or raise the tank after the host has asked.
    const auto [low, high] = Matrix::ends(params, routes);
    const auto most = [&](ParamId id) noexcept {
        return std::max(static_cast<double>(low[id]), static_cast<double>(high[id]));
    };
    // AdsrEnv reaches idle at 1e-4 (-80 dB) = 1.333 * T60 release time.
    const double relSec = std::clamp(most(ParamId::ampRelease), 10.0, 10000.0) * 0.001 * 1.333;
    const double tankTail = most(ParamId::tankMix) > 1.0e-5
                                ? AcousticChamber::decaySeconds(most(ParamId::tankSize), most(ParamId::tankDecay))
                                : 0.0;
    const double roomTail = most(ParamId::roomMix) > 1.0e-5 ? 0.12 : 0.0;
    return relSec + tankTail + roomTail;
}

const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

// --- Direct Offline Truth-Test Measurement Hooks ---

double Engine::measureFormantFilterBlock(const FormantSpec& form, const PostFilterSpec& filt, double sampleRate,
                                         const double* in, double* out, int numSamples) {
    FormantCavity fc;
    PostFilter pf;
    fc.reset();
    pf.reset();
    const auto rf = resolveFormants(form, sampleRate);
    const auto bank = FormantCavity::coefficients(rf, sampleRate);
    const auto filter = PostFilter::coefficients(filt, sampleRate);
    double peak = 0.0;
    for (int i = 0; i < numSamples; ++i) {
        const double fOut = fc.process(in[i], bank, rf.dryGain, rf.wetGain);
        const double y = pf.process(fOut, filter);
        out[i] = y;
        peak = std::max(peak, std::abs(y));
    }
    return peak;
}

double Engine::measureModalBlock(const ModalSpec& spec, double sampleRate, const double* in, double* out,
                                 int numSamples) {
    ModalBody mb;
    mb.reset();
    const auto bank = resolveModalBank(spec, sampleRate);
    double peak = 0.0;
    for (int i = 0; i < numSamples; ++i) {
        const double y = mb.processMono(in[i], bank);
        out[i] = y;
        peak = std::max(peak, std::abs(y));
    }
    return peak;
}

double Engine::measureStageShaperBlock(double drive01, const double* in, double* out,
                                       int numSamples) noexcept HBA_NONBLOCKING {
    Adaa2StageShaper sh;
    sh.reset();
    const auto drive = Adaa2StageShaper::coefficients(drive01);
    double peak = 0.0;
    for (int i = 0; i < numSamples; ++i) {
        const double y = sh.process(in[i], drive);
        out[i] = y;
        peak = std::max(peak, std::abs(y));
    }
    return peak;
}

double Engine::measureWaveguideFundamentalHz(WaveguideModel model, double targetHz, double sampleRate, double decaySec,
                                             double damp01, double disp01) {
    const int ringSize = nextPow2(static_cast<int>(std::ceil(sampleRate / 15.0)) + 128);
    std::vector<float> mainBuf(static_cast<std::size_t>(ringSize), 0.0f);
    std::vector<float> combBuf(static_cast<std::size_t>(ringSize), 0.0f);

    DispersiveWaveguide wg;
    wg.attachPool(mainBuf.data(), ringSize, combBuf.data(), ringSize);
    const auto t = computeWaveguideTuning(targetHz, sampleRate, decaySec, damp01, disp01, model);

    // Excite with a clean 1-period cosine-windowed impulse (linear regime, nonlin=0) and measure exact spectral peak!
    const int len = static_cast<int>(std::max(16384.0, std::ceil(sampleRate * 0.65)));
    std::vector<double> sig(static_cast<std::size_t>(len), 0.0);
    for (int i = 0; i < len; ++i) {
        const double exc = (i == 0) ? 0.25 : 0.0;
        sig[static_cast<std::size_t>(i)] = wg.processSample(exc, 0.0, 0.0, t, model, 0.0, 0.5, sampleRate);
    }

    // Coarse-to-fine Hann-windowed DTFT peak search around targetHz (+/- 5% = +/- 85 cents, down to 0.01 cent!).
    const int start = std::min(len / 6, static_cast<int>(sampleRate * 0.04));
    const int nWin = len - start;
    auto magAt = [&](double hz) {
        double re = 0.0;
        double im = 0.0;
        const double w = kTwoPi * hz / sampleRate;
        const double invN = 1.0 / static_cast<double>(nWin - 1);
        for (int i = 0; i < nWin; ++i) {
            const double win = 0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(i) * invN);
            const double x = sig[static_cast<std::size_t>(start + i)] * win;
            re += x * std::cos(w * static_cast<double>(i));
            im -= x * std::sin(w * static_cast<double>(i));
        }
        return std::hypot(re, im);
    };

    double bestHz = targetHz;
    double bestMag = -1.0;
    double span = targetHz * 0.04;
    for (int stage = 0; stage < 4; ++stage) {
        const double lo = std::max(10.0, bestHz - span);
        const double hi = bestHz + span;
        constexpr int kSteps = 40;
        for (int k = 0; k <= kSteps; ++k) {
            const double f = lo + (hi - lo) * (static_cast<double>(k) / static_cast<double>(kSteps));
            const double m = magAt(f);
            if (m > bestMag) {
                bestMag = m;
                bestHz = f;
            }
        }
        span *= 0.12;
    }
    return bestHz;
}

} // namespace vt
