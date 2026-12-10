// SPDX-License-Identifier: AGPL-3.0-or-later
// Vernier's voices and effects. A voice reads its source at the converter's clock (held between ticks, each step
// band-limited so the hold itself never folds back), rounds to the bit depth, smooths the steps with the output
// filter, drives the preamp, and runs its own z-plane filter; a clean sine sub sits under it.
#include "vn/engine.h"
#include "vn/loop_law.h"

#include "space.h"
#include "vn/biquad.h"
#include "vn/preset.h"

#include <hba/core/motion.h>
#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/note_stack.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace vn {

namespace {

using hba::dsp::kPi;
using hba::dsp::kTwoPi;

constexpr int kControlBlock = 32;
constexpr int kSpecFftSize = 256;
constexpr int kSincTaps = 8;
constexpr int kSincHalf = kSincTaps / 2;
constexpr int kSincPhases = 256;
constexpr double kDeclickSeconds = 0.003;
constexpr double kOneShotFadeSeconds = 0.002;
using loop::kMinLoop;

struct AdsrCoefs {
    double atk = 0.01;
    double dec = 0.001;
    double sus = 0.7;
    double susSmooth = 0.001;
    double rel = 0.001;
};

inline AdsrCoefs makeAdsrCoefs(double sr, double atkMs, double decMs, double sus,
                               double relMs) noexcept VN_NONBLOCKING {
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

    void reset() noexcept VN_NONBLOCKING {
        stage = Stage::idle;
        value = 0.0;
    }
    void trigger() noexcept VN_NONBLOCKING { stage = Stage::attack; }
    void release() noexcept VN_NONBLOCKING {
        if (stage != Stage::idle)
            stage = Stage::release;
    }
    bool active() const noexcept VN_NONBLOCKING { return stage != Stage::idle; }

    double tick(const AdsrCoefs& c) noexcept VN_NONBLOCKING {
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
            value += (0.0 - value) * c.rel;
            if (value <= 1.0e-4) {
                value = 0.0;
                stage = Stage::idle;
            }
            return value;
        }
        return 0.0;
    }
};

// A log-spaced 48-bin spectrum (24 Hz .. 18 kHz) of the output, refreshed every 128 samples.
struct LogSpectrum {
    std::array<float, kSpecFftSize> ring{};
    std::array<float, kTelemetrySpecBins> smoothed{};
    std::array<double, kTelemetrySpecBins> cosStep{};
    std::array<double, kTelemetrySpecBins> sinStep{};
    std::array<float, kSpecFftSize> hann{};
    int writePos = 0;
    int sinceUpdate = 0;
    float curHopPeak = 0.0f;
    float prevHopPeak = 0.0f;
    bool settled = true;

    void prepare(double sr) noexcept VN_NONBLOCKING {
        const double fs = std::max(8000.0, sr);
        for (int n = 0; n < kSpecFftSize; ++n)
            hann[static_cast<std::size_t>(n)] = static_cast<float>(
                0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(n) / static_cast<double>(kSpecFftSize - 1)));
        for (int b = 0; b < kTelemetrySpecBins; ++b) {
            const double t = static_cast<double>(b) / static_cast<double>(kTelemetrySpecBins - 1);
            const double hz = 24.0 * std::pow(18000.0 / 24.0, t);
            const double w = kTwoPi * std::min(hz, 0.48 * fs) / fs;
            cosStep[static_cast<std::size_t>(b)] = std::cos(w);
            sinStep[static_cast<std::size_t>(b)] = std::sin(w);
        }
        reset();
    }

    void reset() noexcept VN_NONBLOCKING {
        ring.fill(0.0f);
        smoothed.fill(0.0f);
        writePos = 0;
        sinceUpdate = 0;
        curHopPeak = 0.0f;
        prevHopPeak = 0.0f;
        settled = true;
    }

    void push(float mono) noexcept VN_NONBLOCKING {
        ring[static_cast<std::size_t>(writePos)] = mono;
        writePos = (writePos + 1) & (kSpecFftSize - 1);
        curHopPeak = std::max(curHopPeak, std::abs(mono));
        if (++sinceUpdate < 128)
            return;
        sinceUpdate = 0;
        const float windowPeak = std::max(prevHopPeak, curHopPeak);
        prevHopPeak = curHopPeak;
        curHopPeak = 0.0f;
        if (windowPeak > 1.0e-5f) {
            settled = false;
            compute();
        } else if (!settled) {
            float maxBin = 0.0f;
            for (float& cur : smoothed) {
                cur *= 0.84f;
                maxBin = std::max(maxBin, cur);
            }
            if (maxBin < 1.0e-4f) {
                smoothed.fill(0.0f);
                settled = true;
            }
        }
    }

    void compute() noexcept VN_NONBLOCKING {
        for (int b = 0; b < kTelemetrySpecBins; ++b) {
            const double c = cosStep[static_cast<std::size_t>(b)];
            const double s = sinStep[static_cast<std::size_t>(b)];
            double wr = 1.0, wi = 0.0, re = 0.0, im = 0.0;
            for (int n = 0; n < kSpecFftSize; ++n) {
                const int idx = (writePos + n) & (kSpecFftSize - 1);
                const double x = static_cast<double>(ring[static_cast<std::size_t>(idx)]) *
                                 static_cast<double>(hann[static_cast<std::size_t>(n)]);
                re += x * wr;
                im -= x * wi;
                const double nextWr = wr * c - wi * s;
                wi = wr * s + wi * c;
                wr = nextWr;
            }
            const double mag = std::sqrt(re * re + im * im) * (2.0 / static_cast<double>(kSpecFftSize));
            const double db = 20.0 * std::log10(std::max(1.0e-5, mag));
            const float norm = static_cast<float>(std::clamp((db + 66.0) / 60.0, 0.0, 1.0));
            auto& cur = smoothed[static_cast<std::size_t>(b)];
            cur = norm > cur ? (cur + 0.55f * (norm - cur)) : (cur + 0.16f * (norm - cur));
        }
    }
};

// Eight taps of a Blackman-windowed sinc at 256 fractional positions (one extra row to interpolate into).
struct SincTable {
    std::array<float, static_cast<std::size_t>((kSincPhases + 1) * kSincTaps)> taps{};
};

const SincTable& sincTable() {
    static const SincTable table = [] {
        SincTable t;
        for (int p = 0; p <= kSincPhases; ++p) {
            const double frac = static_cast<double>(p) / static_cast<double>(kSincPhases);
            std::array<double, kSincTaps> w{};
            double sum = 0.0;
            for (int k = 0; k < kSincTaps; ++k) {
                const double x = static_cast<double>(k - (kSincHalf - 1)) - frac;
                constexpr double kCut = 0.92;
                const double sinc = std::abs(x) < 1.0e-9 ? kCut : std::sin(kPi * kCut * x) / (kPi * x);
                const double u = (x + static_cast<double>(kSincHalf)) / static_cast<double>(kSincTaps);
                const double win = 0.42 - 0.5 * std::cos(kTwoPi * u) + 0.08 * std::cos(2.0 * kTwoPi * u);
                w[static_cast<std::size_t>(k)] = sinc * win;
                sum += w[static_cast<std::size_t>(k)];
            }
            for (int k = 0; k < kSincTaps; ++k)
                t.taps[static_cast<std::size_t>(p * kSincTaps + k)] =
                    static_cast<float>(w[static_cast<std::size_t>(k)] / sum);
        }
        return t;
    }();
    return table;
}

inline int clampIndex(int i, int n) noexcept VN_NONBLOCKING { return i < 0 ? 0 : (i >= n ? n - 1 : i); }
inline int wrapIndex(int i, int n) noexcept VN_NONBLOCKING {
    const int r = i % n;
    return r < 0 ? r + n : r;
}

// Reads `d` (length n) at position p with the converter's interpolation; Wrap reads a cycle, otherwise the ends hold.
template <bool Wrap>
inline double readAt(const float* d, int n, double p, Interp interp, const SincTable& sinc) noexcept VN_NONBLOCKING {
    if (n <= 0)
        return 0.0;
    const double fl = std::floor(p);
    const int i0 = static_cast<int>(fl);
    const double f = p - fl;
    const auto at = [d, n](int i) noexcept VN_NONBLOCKING -> double {
        return static_cast<double>(d[static_cast<std::size_t>(Wrap ? wrapIndex(i, n) : clampIndex(i, n))]);
    };
    switch (interp) {
    case Interp::hold:
        return at(i0);
    case Interp::linear: {
        const double a = at(i0);
        return a + (at(i0 + 1) - a) * f;
    }
    case Interp::cubic: {
        const double xm1 = at(i0 - 1), x0 = at(i0), x1 = at(i0 + 1), x2 = at(i0 + 2);
        const double c1 = 0.5 * (x1 - xm1);
        const double c2 = xm1 - 2.5 * x0 + 2.0 * x1 - 0.5 * x2;
        const double c3 = 0.5 * (x2 - xm1) + 1.5 * (x0 - x1);
        return ((c3 * f + c2) * f + c1) * f + x0;
    }
    case Interp::sinc: {
        const double pf = f * static_cast<double>(kSincPhases);
        const int row = std::min(static_cast<int>(pf), kSincPhases - 1);
        const double rf = pf - static_cast<double>(row);
        const float* r0 = sinc.taps.data() + static_cast<std::size_t>(row * kSincTaps);
        const float* r1 = r0 + kSincTaps;
        double acc = 0.0;
        for (int k = 0; k < kSincTaps; ++k) {
            const double w = static_cast<double>(r0[k]) + static_cast<double>(r1[k] - r0[k]) * rf;
            acc += w * at(i0 - (kSincHalf - 1) + k);
        }
        return acc;
    }
    case Interp::count:
        break;
    }
    return 0.0;
}

// Sections whose coefficients glide linearly to each new target over a control tick. The stability region of a
// second-order section's denominator is convex, so every coefficient set on the way is as stable as its ends.
template <int N> struct SectionRamp {
    std::array<BiquadState, static_cast<std::size_t>(N)> state{};
    std::array<Biquad, static_cast<std::size_t>(N)> cur{};
    std::array<Biquad, static_cast<std::size_t>(N)> inc{};
    int count = 0;
    int rampLeft = 0;
    bool primed = false;

    void reset() noexcept VN_NONBLOCKING {
        for (auto& s : state)
            s.reset();
        rampLeft = 0;
        primed = false;
    }

    void setTarget(const Biquad* target, int targetCount, int samples) noexcept VN_NONBLOCKING {
        const int n = std::clamp(targetCount, 0, N);
        if (!primed || samples <= 0) {
            for (int i = 0; i < n; ++i)
                cur[static_cast<std::size_t>(i)] = target[i];
            count = n;
            rampLeft = 0;
            primed = true;
            return;
        }
        for (int i = count; i < n; ++i) {
            cur[static_cast<std::size_t>(i)] = target[i];
            state[static_cast<std::size_t>(i)].reset();
        }
        count = n;
        const double k = 1.0 / static_cast<double>(samples);
        for (int i = 0; i < n; ++i) {
            const auto& c = cur[static_cast<std::size_t>(i)];
            const auto& t = target[i];
            inc[static_cast<std::size_t>(i)] = {(t.b0 - c.b0) * k, (t.b1 - c.b1) * k, (t.b2 - c.b2) * k,
                                                (t.a1 - c.a1) * k, (t.a2 - c.a2) * k};
        }
        rampLeft = samples;
    }

    double process(double x, double stageCeiling) noexcept VN_NONBLOCKING {
        if (rampLeft > 0) {
            --rampLeft;
            for (int i = 0; i < count; ++i) {
                auto& c = cur[static_cast<std::size_t>(i)];
                const auto& d = inc[static_cast<std::size_t>(i)];
                c.b0 += d.b0;
                c.b1 += d.b1;
                c.b2 += d.b2;
                c.a1 += d.a1;
                c.a2 += d.a2;
            }
        }
        double y = x;
        for (int i = 0; i < count; ++i) {
            y = state[static_cast<std::size_t>(i)].process(cur[static_cast<std::size_t>(i)], y);
            if (stageCeiling > 0.0 && i + 1 < count)
                y = hba::dsp::softS1Limit(y, stageCeiling);
        }
        return y;
    }
};

using ZPlaneRamp = SectionRamp<zplane::kMaxSections>;
using ReconRamp = SectionRamp<2>;
using PreampAdaa = hba::dsp::Adaa2<dac::PreampShaper>;

// The pre-drive into the z-plane: a blend into tanh at up to 24 dB, and the small-signal gain to take back out.
struct Drive {
    double gain = 1.0;
    double blend = 0.0;
    double post = 1.0;
};

inline Drive makeDrive(double amount) noexcept VN_NONBLOCKING {
    Drive d;
    d.gain = zplane::driveGain(amount);
    d.blend = std::clamp(4.0 * amount, 0.0, 1.0);
    d.post = 1.0 / ((1.0 - d.blend) + d.blend * d.gain);
    return d;
}

inline double applyDrive(const Drive& d, double x) noexcept VN_NONBLOCKING {
    return d.blend > 0.0 ? (1.0 - d.blend) * x + d.blend * std::tanh(d.gain * x) : x;
}

struct VoiceSmooth {
    bool init = false;
    double scanFrame = 0.0;
    double clockLog = 15.0;
    double bits = 16.0;
    double sub = 0.0;
};

struct Voice {
    bool active = false;
    bool held = false;
    bool sustained = false;
    int midiNote = 60;
    int memberChannel = 1;
    std::uint64_t age = 0;
    float velocity = 0.8f;
    float voiceRnd = 0.0f;
    float startRnd01 = 0.0f;
    float notePressure = 0.0f;
    double targetPitch = 60.0;
    double currentPitch = 60.0;

    AdsrEnv ampEnv;
    AdsrEnv fltEnv;

    // Each voice's own Motion clock, for its function generators.
    double notePpq = 0.0;
    double noteSec = 0.0;
    double releasePpq = -1.0;
    std::uint32_t seed = 0;

    int srcIndex = 0;
    int slice = 0;
    bool sourcePending = true; // takes the block's source when it first renders
    double pos = 0.0;          // the playhead, in the source's own samples
    int dir = 1;
    double stepOffset = 0.0;
    double scanPhase = 0.0;
    bool fresh = true;
    bool oneShotDone = false;
    double gate = 1.0;
    bool restartPending = false;

    double winA = 0.0;
    double winB = 1.0;
    double xfade = 0.0;
    double period = 1.0;
    double rawA = -1.0, rawB = -1.0, snapA = 0.0, snapB = 0.0;

    double dacPhase = 1.0;
    double dacHeld = 0.0;
    double blepPrev = 0.0;
    double blepPrevCorr = 0.0;
    ReconRamp recon;
    PreampAdaa preamp;
    ZPlaneRamp zplane;
    double subPhase = 0.0;

    std::uint32_t driftRng = 1;
    double driftA = 0.0, driftB = 0.0, driftTargetA = 0.0, driftTargetB = 0.0;
    int driftCountdown = 0;

    bool zInit = false;
    double zMorph = 0.0, zFreq = 0.5, zTransform = 0.5, zScaleLog = 0.0, zDrive = 0.0, preampAmt = 0.0;

    VoiceSmooth sm;

    void reset(int idx) noexcept VN_NONBLOCKING {
        const int keepIdx = idx;
        *this = Voice{};
        driftRng = 0x9E3779B9u ^ static_cast<std::uint32_t>(keepIdx * 7919 + 17);
    }

    double nextRandom() noexcept VN_NONBLOCKING {
        driftRng ^= driftRng << 13;
        driftRng ^= driftRng >> 17;
        driftRng ^= driftRng << 5;
        return static_cast<double>(driftRng) / 2147483647.5 - 1.0;
    }
};

using loop::smoothstep;

// What a voice plays this control tick, worked out once from its settings.
struct VoiceRun {
    const SampleData* src = nullptr;
    bool scanMode = false; // Wavescan reading a scan table's frames
    PlayMode mode = PlayMode::chromatic;
    Direction direction = Direction::forward;
    Interp interp = Interp::cubic;
    bool muLaw = false;
    int mip = 0;
    double mipScale = 1.0;
    const float* mipData = nullptr;
    int mipLen = 0;
    int frameLen = kScanFrameLength;
    double transposeRatio = 1.0; // Slice: the pitch without the key
    dac::Preamp pre{};
    double preampBiasOut = 0.0;
    Drive drive{};
    double velGain = 1.0;
    double panL = 1.0, panR = 1.0;
    double subRatio = 0.5;
    double startEff = 0.0;
};

} // namespace

struct Engine::Impl {
    std::array<const SampleData*, kVaultCount> vaultPtrs{};
    const SincTable* sinc = nullptr;
    double sampleRate = 48000.0;
    std::atomic<double> lastBpm{120.0};
    std::atomic<int> osOverride{0};
    int activeOs = 2;

    std::atomic<const SampleData*> pendingUser{nullptr};
    std::atomic<std::uint32_t> pendingUserGen{0};
    std::atomic<std::uint32_t> userAck{0};
    const SampleData* user = nullptr;
    std::uint32_t userGen = 0;
    int currentSource = 12;

    std::array<Voice, kMaxVoices> voices{};
    hba::dsp::NoteStack monoStack{};
    std::uint64_t noteCounter = 0;
    std::uint32_t seedCounter = 0;
    int lastMidiNote = 60;
    bool hasLastNote = false;
    bool sustainDown = false;
    VoiceMode lastVoiceMode = VoiceMode::poly;
    GlideMode lastGlideMode = GlideMode::legato;

    float memberBendRangeSt = 48.0f;
    std::array<float, 17> chBendSt{};
    std::array<float, 17> chPress{};
    std::array<float, 17> chSlide{};

    static std::uint64_t packTouch(bool active, int midiNote, int chordMode) noexcept VN_NONBLOCKING {
        const auto a = static_cast<std::uint64_t>(active ? 1u : 0u);
        const auto c = static_cast<std::uint64_t>(std::clamp(chordMode, 0, 3));
        const auto n = static_cast<std::uint64_t>(std::clamp(midiNote, 24, 96));
        return a | (c << 1) | (n << 3);
    }

    std::atomic<std::uint64_t> touchPacked{packTouch(false, 60, 0)};
    bool touchWasActive = false;
    int lastTouchChordMode = -1;
    int lastTouchNote = -1;
    std::array<int, 4> touchNotes{-1, -1, -1, -1};
    int touchNoteCount = 0;

    ModRoutes routes = defaultRoutes();
    ModCurves modCurves = defaultModCurves();
    ModSourceValues modSources{};
    hba::dsp::LaneClock laneClock{};
    double internalPpq = 0.0;
    double freeClockSec = 0.0;
    double motionScale = 1.0;

    hba::dsp::Decimator decim2L, decim2R;
    hba::dsp::Decimator decim4L, decim4R;

    SymphonicEnsemble ensemble;
    DubDelay delay;
    ShimmerRoom room;

    double dcPrevInL = 0.0, dcPrevOutL = 0.0;
    double dcPrevInR = 0.0, dcPrevOutR = 0.0;
    double smoothOutGain = 1.0;
    double smoothChorusMix = 0.0;
    double smoothDelayMix = 0.0;
    double smoothRoomMix = 0.0;
    double smoothBusDrive = 0.0;
    bool fxSmoothInit = false;

    LogSpectrum spectrum;
    TelemetrySnapshot telemetry{};
    std::array<float, kTelemetryWavePts> waveRingL{};
    std::array<float, kTelemetryWavePts> waveRingR{};
    int waveWrite = 0;
    int waveDecim = 0;
    std::array<float, kTelemetryDacPts> dacStepRing{};
    std::array<float, kTelemetryDacPts> dacSmoothRing{};
    int dacWrite = 0;

    Impl() {
        const auto& bank = vault();
        for (int i = 0; i < kVaultCount; ++i)
            vaultPtrs[static_cast<std::size_t>(i)] = bank[static_cast<std::size_t>(i)].get();
        sinc = &sincTable();
    }

    void prepare(double sr) {
        sampleRate = std::clamp(std::isfinite(sr) ? sr : 48000.0, 8000.0, 768000.0);
        ensemble.prepare(sampleRate);
        delay.prepare(sampleRate);
        room.prepare(sampleRate);
        decim2L.prepare(2);
        decim2R.prepare(2);
        decim4L.prepare(4);
        decim4R.prepare(4);
        spectrum.prepare(sampleRate);
        reset();
    }

    void reset() noexcept VN_NONBLOCKING {
        for (int i = 0; i < kMaxVoices; ++i)
            voices[static_cast<std::size_t>(i)].reset(i);
        monoStack.clear();
        noteCounter = 0;
        hasLastNote = false;
        sustainDown = false;
        chBendSt.fill(0.0f);
        chPress.fill(0.0f);
        chSlide.fill(0.0f);
        touchPacked.store(packTouch(false, 60, 0), std::memory_order_release);
        touchWasActive = false;
        lastTouchChordMode = -1;
        touchNoteCount = 0;
        touchNotes.fill(-1);
        modSources.fill(0.0);
        laneClock = {};
        internalPpq = 0.0;
        freeClockSec = 0.0;
        decim2L.reset();
        decim2R.reset();
        decim4L.reset();
        decim4R.reset();
        ensemble.reset();
        delay.reset();
        room.reset();
        dcPrevInL = dcPrevOutL = dcPrevInR = dcPrevOutR = 0.0;
        fxSmoothInit = false;
        spectrum.reset();
        waveRingL.fill(0.0f);
        waveRingR.fill(0.0f);
        waveWrite = 0;
        waveDecim = 0;
        dacStepRing.fill(0.0f);
        dacSmoothRing.fill(0.0f);
        dacWrite = 0;
        telemetry = {};
        telemetry.sampleRate = static_cast<float>(sampleRate);
    }

    const SampleData* sourceAt(int index) const noexcept VN_NONBLOCKING {
        if (index >= 0 && index < kVaultCount)
            return vaultPtrs[static_cast<std::size_t>(index)];
        return index == kUserSource ? user : nullptr;
    }

    int allocateVoice(int midiNote, int memberChannel) noexcept VN_NONBLOCKING {
        for (int i = 0; i < kMaxVoices; ++i) {
            const auto& v = voices[static_cast<std::size_t>(i)];
            if (v.active && v.midiNote == midiNote && v.memberChannel == memberChannel)
                return i;
        }
        for (int i = 0; i < kMaxVoices; ++i)
            if (!voices[static_cast<std::size_t>(i)].active)
                return i;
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

    // Starts the voice's sound from the top: playhead, converter, filters and envelopes.
    void restartVoice(Voice& v) noexcept VN_NONBLOCKING {
        v.restartPending = false;
        v.sourcePending = true;
        v.fresh = true;
        v.oneShotDone = false;
        v.gate = 1.0;
        v.stepOffset = 0.0;
        v.scanPhase = 0.0;
        v.dacPhase = 1.0;
        v.dacHeld = 0.0;
        v.blepPrev = 0.0;
        v.blepPrevCorr = 0.0;
        v.rawA = v.rawB = -1.0;
        v.recon.reset();
        v.preamp.reset();
        v.zplane.reset();
        v.zInit = false;
        v.sm.init = false;
        v.subPhase = 0.0;
        v.ampEnv.reset();
        v.fltEnv.reset();
        v.ampEnv.trigger();
        v.fltEnv.trigger();
        v.notePpq = 0.0;
        v.noteSec = 0.0;
        v.releasePpq = -1.0;
        v.seed = ++seedCounter;
        v.startRnd01 = static_cast<float>(0.5 + 0.5 * v.nextRandom());
        v.voiceRnd = static_cast<float>(v.nextRandom());
        if (!v.held && !v.sustained)
            releaseVoice(v);
    }

    void releaseVoice(Voice& v) noexcept VN_NONBLOCKING {
        v.ampEnv.release();
        v.fltEnv.release();
        if (v.releasePpq < 0.0)
            v.releasePpq = v.notePpq;
    }

    void triggerVoice(int idx, int midiNote, float velocity, int memberChannel, bool legatoSlide, bool shouldGlide,
                      double glideFromPitch) noexcept VN_NONBLOCKING {
        auto& v = voices[static_cast<std::size_t>(idx)];
        const bool wasActive = v.active;
        const bool sounding = wasActive && v.ampEnv.value > 1.0e-3 && !v.oneShotDone;
        v.active = true;
        v.held = true;
        v.sustained = false;
        v.midiNote = midiNote;
        v.memberChannel = std::clamp(memberChannel, 1, 16);
        // A legato note continues the one sounding, so its level does too: a new velocity would step the gain.
        if (!(legatoSlide && wasActive))
            v.velocity = std::clamp(velocity, 0.01f, 1.0f);
        v.notePressure = 0.0f;
        v.age = ++noteCounter;
        v.targetPitch = static_cast<double>(midiNote);
        if (shouldGlide) {
            if (!wasActive)
                v.currentPitch = glideFromPitch;
        } else {
            v.currentPitch = static_cast<double>(midiNote);
        }
        if (!legatoSlide) {
            if (sounding) {
                // Fade what is playing for 3 ms, then start the new note from the top.
                v.restartPending = true;
            } else {
                restartVoice(v);
            }
        }
        lastMidiNote = midiNote;
        hasLastNote = true;
        laneClock.noteSec = 0.0;
        laneClock.notePpq = 0.0;
        laneClock.releasePpq = -1.0;
        ++laneClock.seed;
    }

    void noteOn(int midiNote, float velocity, int memberChannel, VoiceMode vMode,
                GlideMode gMode) noexcept VN_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const int ch = std::clamp(memberChannel, 1, 16);
        if (vMode == VoiceMode::poly) {
            const int idx = allocateVoice(note, ch);
            const bool shouldGlide = (gMode == GlideMode::always) && hasLastNote;
            triggerVoice(idx, note, velocity, ch, false, shouldGlide, static_cast<double>(lastMidiNote));
            return;
        }
        const bool hadHeld = !monoStack.empty();
        monoStack.push(note);
        auto& v0 = voices[0];
        const bool legatoNoRetrig = (vMode == VoiceMode::legato) && hadHeld && v0.active && !v0.oneShotDone;
        const bool shouldGlide = ((gMode == GlideMode::always) && hasLastNote) || (hadHeld && v0.active);
        const double glideFrom = v0.active ? v0.currentPitch : static_cast<double>(lastMidiNote);
        triggerVoice(0, note, velocity, ch, legatoNoRetrig, shouldGlide, glideFrom);
        for (int i = 1; i < kMaxVoices; ++i)
            voices[static_cast<std::size_t>(i)].ampEnv.release();
    }

    void noteOff(int midiNote, int memberChannel, VoiceMode vMode) noexcept VN_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        const int ch = std::clamp(memberChannel, 1, 16);
        if (vMode != VoiceMode::poly) {
            monoStack.remove(note);
            auto& v0 = voices[0];
            if (!monoStack.empty()) {
                if (note != v0.midiNote)
                    return;
                const int top = monoStack.top();
                v0.midiNote = top;
                v0.targetPitch = static_cast<double>(top);
                v0.held = true;
                v0.notePressure = 0.0f;
                if (vMode == VoiceMode::mono && v0.active)
                    v0.restartPending = true;
                return;
            }
            v0.held = false;
            if (sustainDown) {
                v0.sustained = true;
            } else {
                releaseVoice(v0);
                if (laneClock.releasePpq < 0.0)
                    laneClock.releasePpq = laneClock.notePpq;
            }
            return;
        }
        bool anyHeld = false;
        for (auto& v : voices) {
            if (v.active && v.held && v.midiNote == note && (v.memberChannel == ch || ch == 1)) {
                v.held = false;
                if (sustainDown)
                    v.sustained = true;
                else
                    releaseVoice(v);
            }
            if (v.active && (v.held || v.sustained))
                anyHeld = true;
        }
        if (!anyHeld && laneClock.releasePpq < 0.0)
            laneClock.releasePpq = laneClock.notePpq;
    }

    void releaseAllNotes() noexcept VN_NONBLOCKING {
        monoStack.clear();
        for (auto& v : voices) {
            v.held = false;
            v.sustained = false;
            v.restartPending = false;
            releaseVoice(v);
        }
        laneClock.releasePpq = laneClock.notePpq;
    }

    // Poly keeps a voice per key and mono one voice over a stack of keys, so notes held under one cannot be
    // released by the other: a change of mode lets go of every note.
    void changeVoiceMode(VoiceMode mode) noexcept VN_NONBLOCKING {
        if (mode != lastVoiceMode)
            releaseAllNotes();
        lastVoiceMode = mode;
    }

    void applySustain(bool down) noexcept VN_NONBLOCKING {
        if (down == sustainDown)
            return;
        sustainDown = down;
        if (down)
            return;
        bool releasedAny = false;
        bool anyHeld = false;
        for (auto& v : voices) {
            if (v.active && v.sustained) {
                v.sustained = false;
                if (!v.held) {
                    releaseVoice(v);
                    releasedAny = true;
                }
            }
            if (v.active && (v.held || v.sustained))
                anyHeld = true;
        }
        if (releasedAny && !anyHeld && laneClock.releasePpq < 0.0)
            laneClock.releasePpq = laneClock.notePpq;
    }

    void syncTouchPlay(VoiceMode vMode, GlideMode gMode) noexcept VN_NONBLOCKING {
        const std::uint64_t packed = touchPacked.load(std::memory_order_acquire);
        const bool touchActive = (packed & 1u) != 0u;
        const int touchChordMode = static_cast<int>((packed >> 1) & 3u);
        const int touchMidiNote = static_cast<int>((packed >> 3) & 0x7fu);
        const auto releaseTouch = [&]() noexcept VN_NONBLOCKING {
            for (int i = 0; i < touchNoteCount; ++i)
                if (touchNotes[static_cast<std::size_t>(i)] >= 0)
                    noteOff(touchNotes[static_cast<std::size_t>(i)], 1, vMode);
            touchNoteCount = 0;
            touchNotes.fill(-1);
        };
        if (touchActive &&
            (!touchWasActive || touchChordMode != lastTouchChordMode || touchMidiNote != lastTouchNote)) {
            if (touchWasActive)
                releaseTouch();
            constexpr std::array<std::array<int, 4>, 4> kChords{{
                {0, -1, -1, -1},
                {0, 3, 7, 10},
                {0, 4, 7, 11},
                {0, 7, 12, 14},
            }};
            const auto& intervals = kChords[static_cast<std::size_t>(std::clamp(touchChordMode, 0, 3))];
            touchNoteCount = 0;
            for (int off : intervals) {
                if (off < 0)
                    break;
                const int n = std::clamp(touchMidiNote + off, 24, 96);
                touchNotes[static_cast<std::size_t>(touchNoteCount++)] = n;
                noteOn(n, 0.80f, 1, vMode, gMode);
                if (vMode != VoiceMode::poly)
                    break;
            }
            touchWasActive = true;
            lastTouchChordMode = touchChordMode;
            lastTouchNote = touchMidiNote;
        } else if (!touchActive && touchWasActive) {
            releaseTouch();
            touchWasActive = false;
            lastTouchChordMode = -1;
            lastTouchNote = -1;
        }
    }

    void takeUserSample() noexcept VN_NONBLOCKING {
        const std::uint32_t gen = pendingUserGen.load(std::memory_order_acquire);
        if (gen == userGen)
            return;
        user = pendingUser.load(std::memory_order_acquire);
        userGen = gen;
        for (auto& v : voices)
            if (v.active && v.srcIndex == kUserSource) {
                v.rawA = v.rawB = -1.0;
                v.fresh = true;
            }
        userAck.store(gen, std::memory_order_release);
    }

    // The window the playhead loops in this tick (source samples), with its crossfade and period.
    void computeWindow(Voice& v, const SampleData& s, const VoiceRun& run, bool freeze, bool zeroLock,
                       double loopLength, double xfadeAmt) noexcept VN_NONBLOCKING {
        const loop::Window r = loop::region(s, run.mode, v.slice);
        const double lo = r.a, hi = r.b;
        double a = loop::startOf(r, run.startEff);
        const double wLen = loop::width(s, r, loopLength, freeze);
        if (run.direction == Direction::step) {
            if (a + v.stepOffset + kMinLoop > hi)
                v.stepOffset = 0.0;
            a += v.stepOffset;
        }
        double b = std::min(hi, a + wLen);
        if (b - a < kMinLoop)
            a = std::max(lo, b - kMinLoop);
        if (zeroLock && b - a > loop::kZeroLockMinWindow && !s.mips[0].empty()) {
            if (std::abs(a - v.rawA) >= 0.5 || std::abs(b - v.rawB) >= 0.5) {
                v.rawA = a;
                v.rawB = b;
                const loop::Window snapped = loop::zeroLocked(s, {a, b});
                v.snapA = snapped.a;
                v.snapB = snapped.b;
            }
            a = v.snapA;
            b = v.snapB;
        }
        v.winA = a;
        v.winB = b;
        v.xfade = loop::crossfade({a, b}, run.direction, xfadeAmt);
        v.period = run.direction == Direction::pingPong ? 2.0 * (b - a) : std::max(1.0, (b - a) - v.xfade);
        if (v.fresh) {
            v.fresh = false;
            const bool reverse = run.direction == Direction::reverse;
            v.pos = reverse ? b - 1.0 : a;
            v.dir = reverse ? -1 : 1;
        }
    }

    // Moves the playhead one converter tick (`step` source samples) and reads the source there.
    double tickRead(Voice& v, const VoiceRun& run, double step, bool loopSynth) noexcept VN_NONBLOCKING {
        if (run.scanMode) {
            v.scanPhase += step / static_cast<double>(kScanFrameLength);
            v.scanPhase -= std::floor(v.scanPhase);
            const double framePos = std::clamp(v.sm.scanFrame, 0.0, static_cast<double>(kScanFrames - 1));
            const int f0 = static_cast<int>(framePos);
            const int f1 = std::min(f0 + 1, kScanFrames - 1);
            const double xf = framePos - static_cast<double>(f0);
            const double p = (run.direction == Direction::reverse ? 1.0 - v.scanPhase : v.scanPhase) *
                             static_cast<double>(run.frameLen);
            const float* d0 = run.mipData + static_cast<std::size_t>(f0) * static_cast<std::size_t>(run.frameLen);
            const double y0 = readAt<true>(d0, run.frameLen, p, run.interp, *sinc);
            if (xf < 1.0e-6 || f1 == f0)
                return y0;
            const float* d1 = run.mipData + static_cast<std::size_t>(f1) * static_cast<std::size_t>(run.frameLen);
            return y0 + (readAt<true>(d1, run.frameLen, p, run.interp, *sinc) - y0) * xf;
        }

        const double a = v.winA, b = v.winB, X = v.xfade, period = v.period;
        switch (run.direction) {
        case Direction::forward:
        case Direction::step:
        case Direction::oneShot: {
            v.pos += step;
            if (run.direction == Direction::oneShot) {
                if (v.pos >= b) {
                    v.pos = b;
                    v.oneShotDone = true;
                }
                break;
            }
            if (v.pos >= b) {
                v.pos -= period;
                if (run.direction == Direction::step) {
                    const double walk = 0.25 * (b - a);
                    v.stepOffset += walk;
                    v.pos += walk;
                }
                if (v.pos >= b || v.pos < a - period)
                    v.pos = a + X;
            } else if (loopSynth && v.pos < a - period) {
                v.pos = a;
            }
            break;
        }
        case Direction::reverse:
            v.pos -= step;
            if (v.pos < a) {
                v.pos += period;
                if (v.pos < a || v.pos >= b + period)
                    v.pos = b - X - 1.0;
            } else if (loopSynth && v.pos >= b + period) {
                v.pos = b - 1.0;
            }
            break;
        case Direction::pingPong:
            v.pos += static_cast<double>(v.dir) * step;
            if (v.pos >= b) {
                v.pos = std::max(a, b - (v.pos - b));
                v.dir = -1;
            } else if (v.pos < a) {
                v.pos = std::min(b, a + (a - v.pos));
                v.dir = 1;
            }
            break;
        case Direction::count:
            break;
        }

        const auto read = [&](double p) noexcept VN_NONBLOCKING -> double {
            return readAt<false>(run.mipData, run.mipLen, p * run.mipScale, run.interp, *sinc);
        };
        double y = read(v.pos);
        if (X > 1.0) {
            if (run.direction == Direction::reverse) {
                if (v.pos < a + X && v.pos >= a) {
                    const double g = smoothstep((a + X - v.pos) / X);
                    y = (1.0 - g) * y + g * read(v.pos + period);
                }
            } else if (run.direction != Direction::oneShot && v.pos >= b - X && v.pos < b) {
                const double g = smoothstep((v.pos - (b - X)) / X);
                y = (1.0 - g) * y + g * read(v.pos - period);
            }
        }
        return y;
    }

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples) noexcept VN_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flushDenormals;
        if (numSamples <= 0 || outL == nullptr || outR == nullptr || sinc == nullptr)
            return;

        takeUserSample();

        applySustain(expression.sustain);

        currentSource = std::clamp(params.choice(ParamId::source), 0, kSourceCount - 1);
        const auto vMode = static_cast<VoiceMode>(params.choice(ParamId::voiceMode));
        const auto gMode = static_cast<GlideMode>(params.choice(ParamId::glideMode));
        changeVoiceMode(vMode);
        lastGlideMode = gMode;
        syncTouchPlay(vMode, gMode);

        const int qChoice = params.choice(ParamId::quality);
        const int ov = osOverride.load(std::memory_order_relaxed);
        const int desiredOs = (ov > 0) ? ov : kQualityFactors[static_cast<std::size_t>(std::clamp(qChoice, 0, 2))];
        const int os = (desiredOs >= 4) ? 4 : (desiredOs == 2 ? 2 : 1);
        if (os != activeOs) {
            decim2L.reset();
            decim2R.reset();
            decim4L.reset();
            decim4R.reset();
            for (auto& v : voices) {
                v.recon.reset();
                v.zplane.reset();
            }
            activeOs = os;
        }

        const double osSr = sampleRate * static_cast<double>(os);
        const double bpm =
            (transport.bpm > 20.0 && transport.bpm < 400.0 && std::isfinite(transport.bpm)) ? transport.bpm : 120.0;
        lastBpm.store(bpm, std::memory_order_relaxed);
        const double beatsPerSample = bpm / (60.0 * sampleRate);

        for (int m = 0; m < kMacroCount; ++m)
            modSources[static_cast<std::size_t>(macroSource(m))] = params[macroParam(m)];
        modSources[static_cast<std::size_t>(ModSource::wheel)] = expression.modWheel;

        bool hasVoiceRoutes = false;
        for (const auto& r : routes) {
            if (r.active() && (isPerVoiceSource(r.source) || (r.scaled() && isPerVoiceSource(r.via)))) {
                hasVoiceRoutes = true;
                break;
            }
        }

        const auto playMode = static_cast<PlayMode>(params.choice(ParamId::playMode));
        const auto direction = static_cast<Direction>(params.choice(ParamId::direction));
        const auto interp = static_cast<Interp>(params.choice(ParamId::interp));
        const auto recon = static_cast<Recon>(params.choice(ParamId::recon));
        const bool muLaw = params.on(ParamId::muLaw);
        const bool freeze = params.on(ParamId::freeze);
        const bool zeroLock = params.on(ParamId::zeroLock);
        const bool stepped = params.choice(ParamId::scanMode) == 1;
        const int zModel = params.choice(ParamId::zModel);
        const bool twelvePoles = params.choice(ParamId::zPoles) == 1;
        const double subRatio = params.choice(ParamId::subOctave) == 1 ? 0.5 : 1.0;
        const bool pingPong = params.on(ParamId::delayPingPong);
        const int delayDiv = params.choice(ParamId::delayDiv);
        const bool limitOn = params.on(ParamId::limit);
        const double ceilingLin = hba::dsp::dbToGain(static_cast<double>(params[ParamId::ceiling]));
        const double bendRangeSt = static_cast<double>(
            kBendSemitones[static_cast<std::size_t>(std::clamp(params.choice(ParamId::bendRange), 0, 4))]);
        const double octShiftSt = 12.0 * std::round(static_cast<double>(params[ParamId::octave]));

        float blockPeakL = 0.0f, blockPeakR = 0.0f;
        double sumSqL = 0.0, sumSqR = 0.0, sumProdLR = 0.0;
        double worstGr = 1.0;
        double peakAmpEnv = 0.0, peakFltEnv = 0.0;

        ModConfigs lastLiveMods{};
        ModSums lastSums{};
        ModSends lastSends{};
        Params modParams = params;
        const double gainAlpha = 1.0 - std::exp(-1.0 / (0.005 * sampleRate));
        const double paramAlpha = 1.0 - std::exp(-1.0 / (0.0015 * sampleRate));
        const double dcCoeff = 1.0 - (kTwoPi * 12.0 / sampleRate);
        const double declickStep = 1.0 / (kDeclickSeconds * sampleRate);
        const double oneShotStep = 1.0 / (kOneShotFadeSeconds * sampleRate);

        struct VoiceChunk {
            double start = 0.0, loopLength = 1.0, xfade = 0.1, tune = 0.0, fine = 0.0;
            double clockHz = 32000.0, bits = 16.0, preamp = 0.1, sub = 0.0;
            double zMorph = 0.0, zFreq = 0.75, zTransform = 0.5, zDrive = 0.0, zKeytrack = 0.5, zEnvAmt = 0.0;
            double drift = 0.1, spread = 0.3, velToFilt = 0.25, velToStart = 0.0, startRnd = 0.0, velToAmp = 0.6;
        };
        const auto fillVoiceChunk = [&](const ModSums& sums) noexcept VN_NONBLOCKING -> VoiceChunk {
            const auto vm = [&](ParamId id) noexcept VN_NONBLOCKING -> double {
                return Matrix::moved(params, sums, id);
            };
            VoiceChunk c;
            c.start = std::clamp(vm(ParamId::start), 0.0, 1.0);
            c.loopLength = std::clamp(vm(ParamId::loopLength), static_cast<double>(kMinLoopFraction), 1.0);
            c.xfade = std::clamp(vm(ParamId::loopXfade), 0.0, 1.0);
            c.tune = std::clamp(vm(ParamId::tune), -24.0, 24.0);
            c.fine = std::clamp(vm(ParamId::fine), -100.0, 100.0);
            c.clockHz = std::clamp(vm(ParamId::dacClock), dac::kMinClockHz, dac::kMaxClockHz);
            c.bits = std::clamp(vm(ParamId::bits), 6.0, 24.0);
            c.preamp = std::clamp(vm(ParamId::preamp), 0.0, 1.0);
            c.sub = std::clamp(vm(ParamId::subLevel), 0.0, 1.0);
            c.zMorph = std::clamp(vm(ParamId::zMorph), 0.0, 1.0);
            c.zFreq = std::clamp(vm(ParamId::zFreq), 0.0, 1.0);
            c.zTransform = std::clamp(vm(ParamId::zTransform), 0.0, 1.0);
            c.zDrive = std::clamp(vm(ParamId::zDrive), 0.0, 1.0);
            c.zKeytrack = std::clamp(vm(ParamId::zKeytrack), 0.0, 1.0);
            c.zEnvAmt = std::clamp(vm(ParamId::zEnvAmt), -1.0, 1.0);
            c.drift = std::clamp(vm(ParamId::drift), 0.0, 1.0);
            c.spread = std::clamp(vm(ParamId::spread), 0.0, 1.0);
            c.velToFilt = std::clamp(vm(ParamId::velToFilt), 0.0, 1.0);
            c.velToStart = std::clamp(vm(ParamId::velToStart), 0.0, 1.0);
            c.startRnd = std::clamp(vm(ParamId::startRnd), 0.0, 1.0);
            c.velToAmp = std::clamp(vm(ParamId::velToAmp), 0.0, 1.0);
            return c;
        };

        const auto voiceSources = [&](const Voice& v, ModSourceValues& vs) noexcept VN_NONBLOCKING {
            vs[static_cast<std::size_t>(ModSource::ampEnv)] = v.ampEnv.value;
            vs[static_cast<std::size_t>(ModSource::fltEnv)] = v.fltEnv.value;
            vs[static_cast<std::size_t>(ModSource::key)] = std::clamp((v.currentPitch - 60.0) / 48.0, -1.0, 1.0);
            vs[static_cast<std::size_t>(ModSource::vel)] = v.velocity;
            vs[static_cast<std::size_t>(ModSource::voiceRnd)] = v.voiceRnd;
            const auto ch = static_cast<std::size_t>(v.memberChannel);
            const float chP = (v.memberChannel > 1) ? chPress[ch] : 0.0f;
            vs[static_cast<std::size_t>(ModSource::pressure)] =
                std::max(expression.pressure, std::max(chP, v.notePressure));
            vs[static_cast<std::size_t>(ModSource::slide)] =
                (v.memberChannel > 1) ? std::clamp(expression.slide + chSlide[ch], -1.0f, 1.0f) : expression.slide;
            vs[static_cast<std::size_t>(ModSource::bend)] =
                (v.memberChannel > 1) ? std::clamp(static_cast<double>(expression.pitchBend) +
                                                       static_cast<double>(chBendSt[ch]) /
                                                           std::max(1.0, static_cast<double>(memberBendRangeSt)),
                                                   -1.0, 1.0)
                                      : static_cast<double>(expression.pitchBend);
        };

        int pos = 0;
        while (pos < numSamples) {
            const int chunk = std::min(kControlBlock, numSamples - pos);
            const int osChunk = chunk * os;

            int leadVoice = -1;
            std::uint64_t newestAge = 0;
            for (int i = 0; i < kMaxVoices; ++i) {
                const auto& v = voices[static_cast<std::size_t>(i)];
                if (v.active && v.age >= newestAge) {
                    newestAge = v.age;
                    leadVoice = i;
                }
            }
            if (leadVoice >= 0) {
                voiceSources(voices[static_cast<std::size_t>(leadVoice)], modSources);
            } else {
                modSources[static_cast<std::size_t>(ModSource::ampEnv)] = 0.0;
                modSources[static_cast<std::size_t>(ModSource::fltEnv)] = 0.0;
                modSources[static_cast<std::size_t>(ModSource::pressure)] = expression.pressure;
                modSources[static_cast<std::size_t>(ModSource::slide)] = expression.slide;
                modSources[static_cast<std::size_t>(ModSource::bend)] = expression.pitchBend;
            }

            laneClock.hostPpq =
                transport.playing ? (transport.ppq + beatsPerSample * static_cast<double>(pos)) : internalPpq;
            laneClock.freeSec = freeClockSec;
            lastLiveMods =
                hba::core::runModulators<MotionTraits>(params, routes, modCurves, laneClock, modSources, motionScale);
            lastSums = Matrix::sums(routes, modSources, lastSends);

            const auto mv = [&](ParamId id) noexcept VN_NONBLOCKING -> double {
                return Matrix::moved(params, lastSums, id);
            };

            const VoiceChunk leadChunk = fillVoiceChunk(lastSums);
            std::array<VoiceChunk, kMaxVoices> voiceChunk{};
            for (int vi = 0; vi < kMaxVoices; ++vi) {
                auto& v = voices[static_cast<std::size_t>(vi)];
                if (!v.active)
                    continue;
                if (!hasVoiceRoutes || vi == leadVoice) {
                    voiceChunk[static_cast<std::size_t>(vi)] = leadChunk;
                    continue;
                }
                ModSourceValues vs = modSources;
                voiceSources(v, vs);
                hba::dsp::LaneClock vc = laneClock;
                vc.notePpq = v.notePpq;
                vc.noteSec = v.noteSec;
                vc.releasePpq = v.releasePpq;
                vc.seed = v.seed;
                for (int m = kLfoCount; m < kModCount; ++m) {
                    const auto& cfg = lastLiveMods[static_cast<std::size_t>(m)];
                    vs[static_cast<std::size_t>(modulatorSource(m))] =
                        cfg.on ? hba::dsp::evaluateLaneSend(lastLiveMods, modCurves, m, vc, motionScale) : 0.0;
                }
                ModSends voiceSends{};
                voiceChunk[static_cast<std::size_t>(vi)] = fillVoiceChunk(Matrix::sums(routes, vs, voiceSends));
            }

            const AdsrCoefs ampCoefs = makeAdsrCoefs(sampleRate, mv(ParamId::ampAttack), mv(ParamId::ampDecay),
                                                     mv(ParamId::ampSustain), mv(ParamId::ampRelease));
            const AdsrCoefs fltCoefs = makeAdsrCoefs(sampleRate, mv(ParamId::fltAttack), mv(ParamId::fltDecay),
                                                     mv(ParamId::fltSustain), mv(ParamId::fltRelease));
            const double glideMs = std::max(0.0, mv(ParamId::glideMs));
            const double glideCoef =
                (glideMs < 0.25) ? 1.0 : (1.0 - std::exp(-2.3025850929940459 / (glideMs * 0.001 * sampleRate)));
            const double chunkAlpha = 1.0 - std::exp(-static_cast<double>(chunk) / (0.0015 * sampleRate));
            const double masterBendSt = expression.hasMasterBendSt
                                            ? static_cast<double>(expression.masterBendSt)
                                            : static_cast<double>(expression.pitchBend) * bendRangeSt;

            // Each voice's run for this tick: its source, window, converter, preamp and filter targets.
            std::array<VoiceRun, kMaxVoices> runs{};
            for (int vi = 0; vi < kMaxVoices; ++vi) {
                auto& v = voices[static_cast<std::size_t>(vi)];
                if (!v.active)
                    continue;
                if (v.restartPending && v.gate <= 0.0)
                    restartVoice(v);
                if (v.sourcePending) {
                    v.sourcePending = false;
                    v.srcIndex = currentSource;
                    const SampleData* s0 = sourceAt(v.srcIndex);
                    const int slices = s0 ? std::max(1, s0->sliceCount) : 1;
                    v.slice = ((v.midiNote - kSliceBaseNote) % slices + slices) % slices;
                }
                const auto& vp = voiceChunk[static_cast<std::size_t>(vi)];
                auto& run = runs[static_cast<std::size_t>(vi)];
                run.src = sourceAt(v.srcIndex);
                run.mode = playMode;
                run.direction = direction;
                run.interp = interp;
                run.muLaw = muLaw;
                run.subRatio = subRatio;
                run.startEff = std::clamp(vp.start + vp.startRnd * static_cast<double>(v.startRnd01) +
                                              vp.velToStart * static_cast<double>(v.velocity) * 0.5,
                                          0.0, 1.0);
                run.velGain = (1.0 - vp.velToAmp) + vp.velToAmp * static_cast<double>(v.velocity);
                const double pan = std::clamp(vp.spread * static_cast<double>(v.voiceRnd), -1.0, 1.0);
                const double panAngle = (pan + 1.0) * 0.25 * kPi;
                run.panL = std::cos(panAngle) * 1.4142135623730951;
                run.panR = std::sin(panAngle) * 1.4142135623730951;
                run.pre = dac::preamp(vp.preamp);
                run.preampBiasOut = dac::PreampShaper::eval(run.pre.bias);
                run.drive = makeDrive(vp.zDrive);

                // Timed in samples, so the drift wanders at one pace whatever the host's block or MIDI splits it into.
                v.driftCountdown -= chunk;
                if (v.driftCountdown <= 0) {
                    v.driftCountdown = std::max(1, static_cast<int>(0.18 * sampleRate));
                    v.driftTargetA = v.nextRandom();
                    v.driftTargetB = v.nextRandom();
                }
                const double driftStep =
                    1.0 - std::exp2(-0.058893689053568565 * static_cast<double>(chunk) / kControlBlock); // 0.04 per 32
                v.driftA += driftStep * (v.driftTargetA - v.driftA);
                v.driftB += driftStep * (v.driftTargetB - v.driftB);

                const SampleData* s = run.src;
                if (s == nullptr || s->mips[0].empty())
                    continue;
                const double clockHz = vp.clockHz * (1.0 + 0.015 * vp.drift * v.driftB);
                const bool scanTable = s->scan() && playMode == PlayMode::wavescan;
                run.scanMode = scanTable;
                const bool loopSynth =
                    playMode == PlayMode::loopSynth || (playMode == PlayMode::wavescan && !scanTable);
                if (!scanTable) {
                    const PlayMode windowMode = loopSynth ? PlayMode::loopSynth : playMode;
                    VoiceRun tmp = run;
                    tmp.mode = windowMode;
                    computeWindow(v, *s, tmp, freeze, zeroLock, vp.loopLength, vp.xfade);
                }
                // The source's own samples per second at this note, to choose a mip ahead of the ticks.
                const double noteSt = v.targetPitch + octShiftSt + vp.tune + vp.fine * 0.01;
                const double hz = 440.0 * std::exp2((noteSt - 69.0) / 12.0);
                double perSecond = 0.0;
                if (scanTable)
                    perSecond = static_cast<double>(kScanFrameLength) * hz;
                else if (loopSynth)
                    perSecond = v.period * hz;
                else if (playMode == PlayMode::slice)
                    perSecond = s->rate * std::exp2((vp.tune + vp.fine * 0.01 + octShiftSt) / 12.0);
                else
                    perSecond = s->rate * hz / std::max(1.0, s->rootHz);
                if (freeze && !scanTable && !loopSynth)
                    perSecond = s->rate * hz / std::max(1.0, s->rootHz);
                const double perTick = perSecond / clockHz;
                const bool clean = interp == Interp::cubic || interp == Interp::sinc;
                int mip = 0;
                if (perTick > 1.0)
                    mip = static_cast<int>(std::ceil(std::log2(perTick) - 1.0e-9)) - (clean ? 0 : 1);
                mip = std::clamp(mip, 0, s->mipCount - 1);
                if (scanTable)
                    mip = std::clamp(mip, 0, kScanMips - 1);
                run.mip = mip;
                run.mipScale = 1.0 / static_cast<double>(1 << mip);
                run.mipData = s->mips[static_cast<std::size_t>(mip)].data();
                run.mipLen = static_cast<int>(s->mips[static_cast<std::size_t>(mip)].size());
                run.frameLen = s->frameLength(mip);

                // Converter output filter at the voices' rate, gliding to the new clock over this tick.
                const auto rd = dac::reconDesign(recon, clockHz, osSr);
                v.recon.setTarget(rd.sections, rd.count, osChunk);

                // Filter: the setting glides with a 1.5 ms lag, its coefficients linearly across the tick.
                const double keyOct = (v.currentPitch - 60.0) / 12.0;
                const double scaleLog = vp.zKeytrack * keyOct + 5.0 * vp.zEnvAmt * v.fltEnv.value +
                                        vp.velToFilt * (static_cast<double>(v.velocity) - 0.5) * 3.0;
                if (!v.zInit) {
                    v.zMorph = vp.zMorph;
                    v.zFreq = vp.zFreq;
                    v.zTransform = vp.zTransform;
                    v.zScaleLog = scaleLog;
                    v.zInit = true;
                } else {
                    v.zMorph += chunkAlpha * (vp.zMorph - v.zMorph);
                    v.zFreq += chunkAlpha * (vp.zFreq - v.zFreq);
                    v.zTransform += chunkAlpha * (vp.zTransform - v.zTransform);
                    v.zScaleLog += chunkAlpha * (scaleLog - v.zScaleLog);
                }
                zplane::Setting zs;
                zs.model = zModel;
                zs.morph = v.zMorph;
                zs.freq = v.zFreq;
                zs.transform = v.zTransform;
                zs.scale = std::exp2(std::clamp(v.zScaleLog, -8.0, 8.0));
                zs.twelve = twelvePoles;
                const auto zd = zplane::design(zs, osSr);
                v.zplane.setTarget(zd.sections.data(), zd.count, osChunk);
            }

            if (pos + chunk >= numSamples) {
                for (std::size_t pi = 0; pi < kParamCount; ++pi)
                    modParams.values[pi] =
                        static_cast<float>(Matrix::moved(params, lastSums, static_cast<ParamId>(pi)));
                telemetry.start = static_cast<float>(leadChunk.start);
                telemetry.loopLength = static_cast<float>(leadChunk.loopLength);
                telemetry.dacClock = static_cast<float>(leadChunk.clockHz);
                telemetry.bits = static_cast<float>(leadChunk.bits);
                if (leadVoice >= 0) {
                    const auto& lv = voices[static_cast<std::size_t>(leadVoice)];
                    telemetry.zMorph = static_cast<float>(lv.zMorph);
                    telemetry.zFreq = static_cast<float>(lv.zFreq);
                    telemetry.zTransform = static_cast<float>(lv.zTransform);
                    telemetry.zScale = static_cast<float>(std::exp2(std::clamp(lv.zScaleLog, -8.0, 8.0)));
                } else {
                    telemetry.zMorph = static_cast<float>(leadChunk.zMorph);
                    telemetry.zFreq = static_cast<float>(leadChunk.zFreq);
                    telemetry.zTransform = static_cast<float>(leadChunk.zTransform);
                    telemetry.zScale = 1.0f;
                }
            }

            const double chorusMix = std::clamp(mv(ParamId::chorusMix), 0.0, 1.0);
            const double chorusDepth = std::clamp(mv(ParamId::chorusDepth), 0.0, 1.0);
            const double chorusRate = std::clamp(mv(ParamId::chorusRate), 0.05, 5.0);
            const double delayMix = std::clamp(mv(ParamId::delayMix), 0.0, 1.0);
            const double delayFb = std::clamp(mv(ParamId::delayFeedback), 0.0, 0.95);
            const double delayTone = std::clamp(mv(ParamId::delayTone), 0.0, 1.0);
            const double delaySec =
                kDelayDivQuarters[static_cast<std::size_t>(std::clamp(delayDiv, 0, 8))] * (60.0 / bpm);
            const double roomMix = std::clamp(mv(ParamId::roomMix), 0.0, 1.0);
            const double roomSize = std::clamp(mv(ParamId::roomSize), 0.0, 1.0);
            const double roomShimmer = std::clamp(mv(ParamId::roomShimmer), 0.0, 1.0);
            const double roomDamp = std::clamp(mv(ParamId::roomDamp), 0.0, 1.0);
            const double busDrive = std::clamp(mv(ParamId::busDrive), 0.0, 1.0);
            const double targetOutGain = hba::dsp::dbToGain(mv(ParamId::outputGain));
            if (!fxSmoothInit) {
                smoothChorusMix = chorusMix;
                smoothDelayMix = delayMix;
                smoothRoomMix = roomMix;
                smoothBusDrive = busDrive;
                smoothOutGain = targetOutGain;
                fxSmoothInit = true;
            }

            const double voiceTrim = (vMode == VoiceMode::poly) ? 0.42 : 0.55;
            for (int n = 0; n < chunk; ++n) {
                std::array<float, 4> osBufL{};
                std::array<float, 4> osBufR{};

                std::array<double, kMaxVoices> vAmp{};
                std::array<double, kMaxVoices> vHz{};
                std::array<double, kMaxVoices> vPerSecond{};
                std::array<double, kMaxVoices> vTickInc{};
                std::array<double, kMaxVoices> vLevels{};
                int activeNow = 0;
                for (int vi = 0; vi < kMaxVoices; ++vi) {
                    auto& v = voices[static_cast<std::size_t>(vi)];
                    if (!v.active)
                        continue;
                    const double ae = v.ampEnv.tick(ampCoefs);
                    const double fe = v.fltEnv.tick(fltCoefs);
                    if (!v.ampEnv.active() && !v.restartPending) {
                        v.active = false;
                        continue;
                    }
                    if (v.restartPending) {
                        v.gate = std::max(0.0, v.gate - declickStep);
                    } else if (v.oneShotDone) {
                        v.gate -= oneShotStep;
                        if (v.gate <= 0.0) {
                            v.gate = 0.0;
                            v.active = false;
                            continue;
                        }
                    }
                    ++activeNow;
                    v.currentPitch += (v.targetPitch - v.currentPitch) * glideCoef;
                    const auto& vp = voiceChunk[static_cast<std::size_t>(vi)];
                    const auto& run = runs[static_cast<std::size_t>(vi)];
                    const double memberBendSt =
                        (v.memberChannel > 1) ? static_cast<double>(chBendSt[static_cast<std::size_t>(v.memberChannel)])
                                              : 0.0;
                    const double driftSt = 0.12 * vp.drift * v.driftA;
                    const double noteSt =
                        v.currentPitch + octShiftSt + vp.tune + vp.fine * 0.01 + masterBendSt + memberBendSt + driftSt;
                    const double hz = 440.0 * std::exp2((noteSt - 69.0) / 12.0);
                    vHz[static_cast<std::size_t>(vi)] = hz;

                    if (!v.sm.init) {
                        v.sm.scanFrame = run.startEff * static_cast<double>(kScanFrames - 1);
                        v.sm.clockLog = std::log2(vp.clockHz);
                        v.sm.bits = vp.bits;
                        v.sm.sub = vp.sub;
                        v.sm.init = true;
                    } else {
                        const double frameTarget = run.startEff * static_cast<double>(kScanFrames - 1);
                        v.sm.scanFrame += paramAlpha * (frameTarget - v.sm.scanFrame);
                        v.sm.clockLog += paramAlpha * (std::log2(vp.clockHz) - v.sm.clockLog);
                        v.sm.bits += paramAlpha * (vp.bits - v.sm.bits);
                        v.sm.sub += paramAlpha * (vp.sub - v.sm.sub);
                    }
                    if (stepped)
                        v.sm.scanFrame = std::round(run.startEff * static_cast<double>(kScanFrames - 1));
                    const double clockHz = std::exp2(v.sm.clockLog) * (1.0 + 0.015 * vp.drift * v.driftB);
                    vTickInc[static_cast<std::size_t>(vi)] = clockHz / osSr;
                    vLevels[static_cast<std::size_t>(vi)] = v.sm.bits;

                    double perSecond = 0.0;
                    if (run.src != nullptr) {
                        const SampleData& s = *run.src;
                        const bool loopSynth =
                            playMode == PlayMode::loopSynth || (playMode == PlayMode::wavescan && !run.scanMode);
                        if (run.scanMode)
                            perSecond = static_cast<double>(kScanFrameLength) * hz;
                        else if (loopSynth)
                            perSecond = v.period * hz;
                        else if (playMode == PlayMode::slice)
                            perSecond = s.rate * std::exp2((vp.tune + vp.fine * 0.01 + octShiftSt + masterBendSt +
                                                            memberBendSt + driftSt) /
                                                           12.0);
                        else
                            perSecond = s.rate * hz / std::max(1.0, s.rootHz);
                        if (freeze && !run.scanMode && !loopSynth)
                            perSecond = s.rate * hz / std::max(1.0, s.rootHz);
                        vPerSecond[static_cast<std::size_t>(vi)] = perSecond / clockHz;
                    }

                    vAmp[static_cast<std::size_t>(vi)] = ae * run.velGain * v.gate;
                    peakAmpEnv = std::max(peakAmpEnv, ae);
                    peakFltEnv = std::max(peakFltEnv, fe);
                }

                if (activeNow > 0) {
                    for (int sub = 0; sub < os; ++sub) {
                        double mixL = 0.0, mixR = 0.0;
                        for (int vi = 0; vi < kMaxVoices; ++vi) {
                            auto& v = voices[static_cast<std::size_t>(vi)];
                            if (!v.active)
                                continue;
                            const auto& run = runs[static_cast<std::size_t>(vi)];
                            double x = 0.0;
                            if (run.src != nullptr && run.mipData != nullptr && !v.oneShotDone) {
                                const double tickInc = vTickInc[static_cast<std::size_t>(vi)];
                                const double bits = vLevels[static_cast<std::size_t>(vi)];
                                const double step = vPerSecond[static_cast<std::size_t>(vi)];
                                const bool loopSynth = playMode == PlayMode::loopSynth ||
                                                       (playMode == PlayMode::wavescan && !run.scanMode);
                                v.dacPhase += tickInc;
                                double corrNow = 0.0;
                                // Up to six ticks a sample at 48 kHz on an 8 kHz host: the loop takes every one.
                                const int maxTicks = 2 + static_cast<int>(tickInc);
                                int guard = 0;
                                while (v.dacPhase >= 1.0 && guard++ < maxTicks) {
                                    v.dacPhase -= 1.0;
                                    const double t = std::min(v.dacPhase / std::max(tickInc, 1.0e-9), 0.999999);
                                    const double raw = tickRead(v, run, step, loopSynth);
                                    const double q = dac::quantize(raw, bits, run.muLaw);
                                    const double delta = q - v.dacHeld;
                                    v.dacHeld = q;
                                    v.blepPrevCorr += delta * 0.5 * t * t;
                                    corrNow -= delta * 0.5 * (1.0 - t) * (1.0 - t);
                                }
                                const double zoh = v.blepPrev + v.blepPrevCorr;
                                v.blepPrev = v.dacHeld;
                                v.blepPrevCorr = corrNow;
                                const double smooth = v.recon.process(zoh, 0.0);
                                x = (v.preamp.process(run.pre.gain * smooth + run.pre.bias) - run.preampBiasOut) *
                                    run.pre.makeup;
                                if (vi == leadVoice) {
                                    dacStepRing[static_cast<std::size_t>(dacWrite)] = static_cast<float>(zoh);
                                    dacSmoothRing[static_cast<std::size_t>(dacWrite)] = static_cast<float>(smooth);
                                    dacWrite = (dacWrite + 1) % kTelemetryDacPts;
                                }
                            }
                            double y =
                                v.zplane.process(applyDrive(run.drive, x), zplane::kStageCeiling) * run.drive.post;
                            if (!std::isfinite(y)) {
                                v.zplane.reset();
                                v.recon.reset();
                                y = 0.0;
                            }
                            if (v.sm.sub > 1.0e-4) {
                                v.subPhase += vHz[static_cast<std::size_t>(vi)] * run.subRatio / osSr;
                                v.subPhase -= std::floor(v.subPhase);
                                y += std::sin(kTwoPi * v.subPhase) * v.sm.sub * 0.7;
                            }
                            const double g = vAmp[static_cast<std::size_t>(vi)] * voiceTrim;
                            mixL += y * g * run.panL;
                            mixR += y * g * run.panR;
                        }
                        osBufL[static_cast<std::size_t>(sub)] = static_cast<float>(mixL);
                        osBufR[static_cast<std::size_t>(sub)] = static_cast<float>(mixR);
                    }
                }

                double sampleL = static_cast<double>(osBufL[0]);
                double sampleR = static_cast<double>(osBufR[0]);
                if (os == 2) {
                    sampleL = static_cast<double>(decim2L.process(osBufL.data()));
                    sampleR = static_cast<double>(decim2R.process(osBufR.data()));
                } else if (os == 4) {
                    sampleL = static_cast<double>(decim4L.process(osBufL.data()));
                    sampleR = static_cast<double>(decim4R.process(osBufR.data()));
                }

                smoothBusDrive += paramAlpha * (busDrive - smoothBusDrive);
                if (smoothBusDrive > 1.0e-4) {
                    const double g = 1.0 + 7.0 * smoothBusDrive * smoothBusDrive;
                    const double makeup = 1.0 / std::pow(g, 0.62);
                    sampleL = hba::dsp::EspBusSaturator::transfer(g * sampleL, 1.25, 0.14) * makeup;
                    sampleR = hba::dsp::EspBusSaturator::transfer(g * sampleR, 1.25, 0.14) * makeup;
                }

                // After the drive: its asymmetric curve makes a DC offset of its own.
                const double cleanL = sampleL - dcPrevInL + dcCoeff * dcPrevOutL;
                dcPrevInL = sampleL;
                dcPrevOutL = cleanL;
                const double cleanR = sampleR - dcPrevInR + dcCoeff * dcPrevOutR;
                dcPrevInR = sampleR;
                dcPrevOutR = cleanR;
                sampleL = cleanL;
                sampleR = cleanR;

                smoothChorusMix += paramAlpha * (chorusMix - smoothChorusMix);
                smoothDelayMix += paramAlpha * (delayMix - smoothDelayMix);
                smoothRoomMix += paramAlpha * (roomMix - smoothRoomMix);
                ensemble.process(sampleRate, smoothChorusMix, chorusDepth, chorusRate, sampleL, sampleR);
                delay.process(smoothDelayMix, delaySec, delayFb, delayTone, pingPong, sampleL, sampleR);
                room.process(smoothRoomMix, roomSize, roomShimmer, roomDamp, sampleL, sampleR);

                smoothOutGain += gainAlpha * (targetOutGain - smoothOutGain);
                sampleL *= smoothOutGain;
                sampleR *= smoothOutGain;

                if (limitOn) {
                    const double gr = hba::dsp::softClipLinked(sampleL, sampleR, 0.82 * ceilingLin, ceilingLin);
                    worstGr = std::min(worstGr, gr);
                }
                if (!std::isfinite(sampleL))
                    sampleL = 0.0;
                if (!std::isfinite(sampleR))
                    sampleR = 0.0;

                const float fL = static_cast<float>(sampleL);
                const float fR = static_cast<float>(sampleR);
                outL[pos + n] = fL;
                outR[pos + n] = fR;
                blockPeakL = std::max(blockPeakL, std::abs(fL));
                blockPeakR = std::max(blockPeakR, std::abs(fR));
                sumSqL += sampleL * sampleL;
                sumSqR += sampleR * sampleR;
                sumProdLR += sampleL * sampleR;
                spectrum.push(0.5f * (fL + fR));
                waveDecim = (waveDecim + 1) & 3;
                if (waveDecim == 0) {
                    const auto wi = static_cast<std::size_t>(waveWrite);
                    waveRingL[wi] = fL;
                    waveRingR[wi] = fR;
                    waveWrite = (waveWrite + 1) & (kTelemetryWavePts - 1);
                }
            }

            const double dtSec = static_cast<double>(chunk) / sampleRate;
            const double dtPpq = beatsPerSample * static_cast<double>(chunk);
            freeClockSec += dtSec;
            internalPpq += dtPpq;
            laneClock.noteSec += dtSec;
            laneClock.notePpq += dtPpq;
            for (auto& v : voices) {
                if (!v.active)
                    continue;
                v.noteSec += dtSec;
                v.notePpq += dtPpq;
            }
            pos += chunk;
        }

        telemetry.peakL = blockPeakL;
        telemetry.peakR = blockPeakR;
        telemetry.limiterGrDb = static_cast<float>(20.0 * std::log10(std::max(1.0e-4, worstGr)));
        const double denomCorr = std::sqrt(sumSqL * sumSqR);
        telemetry.stereoCorr =
            (denomCorr > 1.0e-10) ? static_cast<float>(std::clamp(sumProdLR / denomCorr, -1.0, 1.0)) : 1.0f;
        telemetry.ampEnvPeak = static_cast<float>(peakAmpEnv);
        telemetry.fltEnvPeak = static_cast<float>(peakFltEnv);

        int activeCount = 0;
        for (int i = 0; i < kMaxVoices; ++i) {
            const auto& v = voices[static_cast<std::size_t>(i)];
            auto& tv = telemetry.voices[static_cast<std::size_t>(i)];
            tv.active = v.active;
            tv.midiNote = v.midiNote;
            tv.ampEnv = static_cast<float>(v.ampEnv.value);
            tv.fltEnv = static_cast<float>(v.fltEnv.value);
            const SampleData* s = sourceAt(v.srcIndex);
            const double len = s ? static_cast<double>(std::max(1, s->length)) : 1.0;
            const bool scanTable = s && s->scan() && playMode == PlayMode::wavescan;
            if (scanTable) {
                const double framePos = v.sm.scanFrame / static_cast<double>(kScanFrames);
                tv.playhead = static_cast<float>(framePos + v.scanPhase / static_cast<double>(kScanFrames));
                tv.windowStart = static_cast<float>(framePos);
                tv.windowEnd = static_cast<float>(framePos + 1.0 / static_cast<double>(kScanFrames));
            } else {
                tv.playhead = static_cast<float>(std::clamp(v.pos / len, 0.0, 1.0));
                tv.windowStart = static_cast<float>(std::clamp(v.winA / len, 0.0, 1.0));
                tv.windowEnd = static_cast<float>(std::clamp(v.winB / len, 0.0, 1.0));
            }
            tv.frame = static_cast<float>(v.sm.scanFrame / static_cast<double>(kScanFrames - 1));
            tv.slice = playMode == PlayMode::slice ? v.slice : -1;
            if (v.active)
                ++activeCount;
        }
        telemetry.activeVoices = activeCount;
        telemetry.active = (activeCount > 0) || (blockPeakL > 1.0e-4f) || (blockPeakR > 1.0e-4f);
        telemetry.sampleRate = static_cast<float>(sampleRate);
        telemetry.filterRate = static_cast<float>(osSr);
        telemetry.oversampling = activeOs;
        telemetry.sourceIndex = currentSource;
        telemetry.userGeneration = userGen;
        telemetry.spectrum = spectrum.smoothed;
        for (int i = 0; i < kTelemetryWavePts; ++i) {
            const auto srcIdx = static_cast<std::size_t>((waveWrite + i) & (kTelemetryWavePts - 1));
            telemetry.outWaveL[static_cast<std::size_t>(i)] = waveRingL[srcIdx];
            telemetry.outWaveR[static_cast<std::size_t>(i)] = waveRingR[srcIdx];
        }
        for (int i = 0; i < kTelemetryDacPts; ++i) {
            const auto srcIdx = static_cast<std::size_t>((dacWrite + i) % kTelemetryDacPts);
            telemetry.dacSteps[static_cast<std::size_t>(i)] = dacStepRing[srcIdx];
            telemetry.dacSmooth[static_cast<std::size_t>(i)] = dacSmoothRing[srcIdx];
        }
        telemetry.modulated = modParams;
        telemetry.modSends = lastSends;
        for (int s = 0; s < kModSourceCount; ++s)
            telemetry.source[static_cast<std::size_t>(s)] = static_cast<float>(modSources[static_cast<std::size_t>(s)]);
        for (int m = 0; m < kModCount; ++m) {
            const auto mi = static_cast<std::size_t>(m);
            const auto time = hba::dsp::resolveLaneTime(lastLiveMods, m);
            telemetry.modTime[mi] = time;
            telemetry.modPhases[mi] = static_cast<float>(hba::dsp::resolveLanePhase(lastLiveMods, m, laneClock));
            telemetry.modClock[mi] = time.mode == hba::dsp::LaneMode::freeRun      ? laneClock.freeSec
                                     : time.mode == hba::dsp::LaneMode::freeRetrig ? laneClock.noteSec
                                     : time.mode == hba::dsp::LaneMode::sync       ? laneClock.hostPpq
                                                                                   : laneClock.notePpq;
            telemetry.modValues[mi] = static_cast<float>(modSources[static_cast<std::size_t>(modulatorSource(m))]);
        }
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int) { impl_->prepare(sampleRate); }
void Engine::reset() noexcept VN_NONBLOCKING { impl_->reset(); }

void Engine::setOversamplingOverride(int factor) noexcept VN_NONBLOCKING {
    impl_->osOverride.store(factor, std::memory_order_relaxed);
}

int Engine::latencyForOversampling(int factor) noexcept VN_NONBLOCKING {
    // The decimator's measured delay rounded: 1.77 samples at 2x and 2.35 at 4x.
    return factor >= 2 ? 2 : 0;
}

void Engine::setRoutes(const ModRoutes& routes) noexcept VN_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept VN_NONBLOCKING { impl_->modCurves = curves; }
void Engine::setVoicing(VoiceMode voiceMode, GlideMode glideMode) noexcept VN_NONBLOCKING {
    impl_->changeVoiceMode(voiceMode);
    impl_->lastGlideMode = glideMode;
}

void Engine::setUserSample(const SampleData* data, std::uint32_t generation) noexcept VN_NONBLOCKING {
    impl_->pendingUser.store(data, std::memory_order_release);
    impl_->pendingUserGen.store(generation, std::memory_order_release);
}

std::uint32_t Engine::userSampleAck() const noexcept VN_NONBLOCKING {
    return impl_->userAck.load(std::memory_order_acquire);
}

void Engine::noteOn(int midiNote, float velocity, int memberChannel) noexcept VN_NONBLOCKING {
    impl_->noteOn(midiNote, velocity, memberChannel, impl_->lastVoiceMode, impl_->lastGlideMode);
}

void Engine::noteOff(int midiNote, int memberChannel) noexcept VN_NONBLOCKING {
    impl_->noteOff(midiNote, memberChannel, impl_->lastVoiceMode);
}

void Engine::allNotesOff() noexcept VN_NONBLOCKING { impl_->releaseAllNotes(); }
void Engine::setSustain(bool down) noexcept VN_NONBLOCKING { impl_->applySustain(down); }

void Engine::setMemberBendRange(float semitones) noexcept VN_NONBLOCKING {
    impl_->memberBendRangeSt = std::clamp(semitones, 1.0f, 96.0f);
}

void Engine::setChannelPitchBend(int channel, float semitones) noexcept VN_NONBLOCKING {
    impl_->chBendSt[static_cast<std::size_t>(std::clamp(channel, 1, 16))] = std::clamp(semitones, -96.0f, 96.0f);
}

void Engine::setChannelPressure(int channel, float norm01) noexcept VN_NONBLOCKING {
    impl_->chPress[static_cast<std::size_t>(std::clamp(channel, 1, 16))] = std::clamp(norm01, 0.0f, 1.0f);
}

void Engine::setChannelSlide(int channel, float normMinus1To1) noexcept VN_NONBLOCKING {
    impl_->chSlide[static_cast<std::size_t>(std::clamp(channel, 1, 16))] = std::clamp(normMinus1To1, -1.0f, 1.0f);
}

void Engine::setNotePressure(int midiNote, float norm01) noexcept VN_NONBLOCKING {
    const int note = std::clamp(midiNote, 0, 127);
    const float p = std::clamp(norm01, 0.0f, 1.0f);
    for (auto& v : impl_->voices)
        if (v.active && v.midiNote == note)
            v.notePressure = p;
}

void Engine::clearNotePressures() noexcept VN_NONBLOCKING {
    for (auto& v : impl_->voices)
        v.notePressure = 0.0f;
}

void Engine::setTouchPlayState(bool active, int midiNote, int chordMode) noexcept VN_NONBLOCKING {
    impl_->touchPacked.store(Impl::packTouch(active, midiNote, chordMode), std::memory_order_release);
}

void Engine::process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                     float* outR, int numSamples) noexcept VN_NONBLOCKING {
    impl_->process(params, transport, expression, outL, outR, numSamples);
}

double Engine::tailSeconds(const Params& params, const ModRoutes&) const noexcept VN_NONBLOCKING {
    const double relSec = std::clamp(static_cast<double>(params[ParamId::ampRelease]), 10.0, 10000.0) * 0.001;
    double tail = 0.0;
    if (params[ParamId::delayMix] > 0.01f) {
        const double fb = std::clamp(static_cast<double>(params[ParamId::delayFeedback]), 0.0, 0.95);
        const double rawBpm = impl_->lastBpm.load(std::memory_order_relaxed);
        const double bpm = (rawBpm > 20.0 && rawBpm < 400.0) ? rawBpm : 120.0;
        const double delaySec =
            kDelayDivQuarters[static_cast<std::size_t>(std::clamp(params.choice(ParamId::delayDiv), 0, 8))] *
            (60.0 / bpm);
        const double repeats = (fb > 0.02) ? std::min(24.0, -3.0 / std::log10(std::max(0.05, fb))) : 1.0;
        tail = std::max(tail, delaySec * repeats);
    }
    if (params[ParamId::roomMix] > 0.01f)
        tail = std::max(tail, ShimmerRoom::decaySeconds(static_cast<double>(params[ParamId::roomSize])) *
                                  (1.0 + static_cast<double>(params[ParamId::roomShimmer])));
    return std::clamp(relSec + tail + 0.05, 0.05, 20.0);
}

const TelemetrySnapshot& Engine::telemetry() const noexcept VN_NONBLOCKING { return impl_->telemetry; }

double Engine::measureZPlaneBlock(const zplane::Setting& setting, double sampleRate, const double* in, double* out,
                                  int numSamples) {
    auto ramp = std::make_unique<ZPlaneRamp>();
    const auto d = zplane::design(setting, sampleRate);
    ramp->setTarget(d.sections.data(), d.count, 0);
    double peak = 0.0;
    for (int i = 0; i < numSamples; ++i) {
        out[i] = ramp->process(in[i], zplane::kStageCeiling);
        peak = std::max(peak, std::abs(out[i]));
    }
    return peak;
}

double Engine::measureReconBlock(Recon recon, double clockHz, double sampleRate, const double* in, double* out,
                                 int numSamples) {
    ReconRamp ramp;
    const auto d = dac::reconDesign(recon, clockHz, sampleRate);
    ramp.setTarget(d.sections, d.count, 0);
    double peak = 0.0;
    for (int i = 0; i < numSamples; ++i) {
        out[i] = ramp.process(in[i], 0.0);
        peak = std::max(peak, std::abs(out[i]));
    }
    return peak;
}

double Engine::measurePreampBlock(double amount, const double* in, double* out, int numSamples) {
    PreampAdaa shaper;
    const auto p = dac::preamp(amount);
    const double biasOut = dac::PreampShaper::eval(p.bias);
    shaper.prime(p.bias, p.bias);
    double peak = 0.0;
    for (int i = 0; i < numSamples; ++i) {
        out[i] = (shaper.process(p.gain * in[i] + p.bias) - biasOut) * p.makeup;
        peak = std::max(peak, std::abs(out[i]));
    }
    return peak;
}

} // namespace vn
