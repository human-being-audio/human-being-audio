// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kymogram's voices and effects. A voice reads its source at the converter's clock (held between ticks, each step
// band-limited so the hold itself never folds back), rounds to the bit depth, smooths the steps with the output
// filter, drives the preamp, and runs its own z-plane filter; a clean sine sub sits under it.
#include "vn/engine.h"
#include "vn/loop_law.h"
#include "vn/stretch_law.h"

#include "sample_cell.h"
#include "space.h"
#include "vn/biquad.h"
#include "vn/preset.h"

#include <hba/core/motion.h>
#include <hba/dsp/adaa.h>
#include <hba/dsp/adsr.h>
#include <hba/dsp/control.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/extrema_ola.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/member_notes.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/sample_exchange.h>
#include <hba/dsp/svf.h>
#include <hba/dsp/voice_allocator.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <vector>

namespace vn {

namespace {

using hba::dsp::kPi;
using hba::dsp::kTwoPi;

constexpr int kAudition = hba::dsp::MemberNotes::kAudition;
constexpr int kControlBlock = 32;
constexpr int kSpecFftSize = 256;
constexpr int kSincTaps = 8;
constexpr int kSincHalf = kSincTaps / 2;
constexpr int kSincPhases = 256;
constexpr double kDeclickSeconds = 0.003;
constexpr double kOneShotFadeSeconds = 0.002;
constexpr double kChokeSeconds = 0.005;
constexpr double kClockDrift = 0.015;
constexpr double kPitchDrift = 0.12; // semitones
// A window played once always fades into its end over at least this, so it never stops mid-wave.
constexpr double kMinEndFadeSeconds = 0.0005;
using loop::kMinLoop;

struct AdsrCoefs {
    hba::dsp::AdsrRates rates;
    double sus = 0.7;
};

inline AdsrCoefs makeAdsrCoefs(double sr, double atkMs, double decMs, double sus,
                               double relMs) noexcept HBA_NONBLOCKING {
    const double fs = std::max(8000.0, sr);
    AdsrCoefs c{};
    c.rates.attack = 1.0 - std::exp(-1.6094379124341003 / (std::max(0.0005, atkMs * 0.001) * fs));
    c.rates.decay = 1.0 - std::exp(-4.605170185988091 / (std::max(0.005, decMs * 0.001) * fs));
    c.sus = std::clamp(sus, 0.0, 1.0);
    c.rates.follow = 1.0 - std::exp(-1.0 / (0.015 * fs));
    c.rates.release = 1.0 - std::exp(-6.907755278982137 / (std::max(0.005, relMs * 0.001) * fs));
    return c;
}

// The attack aims a quarter past full, the decay lands on the sustain level and the release frees the voice at -80 dB.
inline constexpr hba::dsp::AdsrShape kAdsrShape{.attackAim = 1.25, .snapToSustain = true, .freeLevel = 1.0e-4};

// The output's spectrum at spectrumBandHz, refreshed every 128 samples.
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

    void prepare(double sr) noexcept HBA_NONBLOCKING {
        const double fs = std::max(8000.0, sr);
        for (int n = 0; n < kSpecFftSize; ++n)
            hann[static_cast<std::size_t>(n)] = static_cast<float>(
                0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(n) / static_cast<double>(kSpecFftSize - 1)));
        for (int b = 0; b < kTelemetrySpecBins; ++b) {
            const double w = kTwoPi * std::min(spectrumBandHz(static_cast<double>(b)), 0.48 * fs) / fs;
            cosStep[static_cast<std::size_t>(b)] = std::cos(w);
            sinStep[static_cast<std::size_t>(b)] = std::sin(w);
        }
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : ring)
            x = 0.0f;
        for (auto& x : smoothed)
            x = 0.0f;
        writePos = 0;
        sinceUpdate = 0;
        curHopPeak = 0.0f;
        prevHopPeak = 0.0f;
        settled = true;
    }

    void push(float mono) noexcept HBA_NONBLOCKING {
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
                for (auto& x : smoothed)
                    x = 0.0f;
                settled = true;
            }
        }
    }

    void compute() noexcept HBA_NONBLOCKING {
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

inline int clampIndex(int i, int n) noexcept HBA_NONBLOCKING { return i < 0 ? 0 : (i >= n ? n - 1 : i); }
inline int wrapIndex(int i, int n) noexcept HBA_NONBLOCKING {
    const int r = i % n;
    return r < 0 ? r + n : r;
}

// Reads `d` (length n) at position p with the converter's interpolation; Wrap reads a cycle, otherwise the ends hold.
template <bool Wrap>
inline double readAt(const float* d, int n, double p, Interp interp, const SincTable& sinc) noexcept HBA_NONBLOCKING {
    if (n <= 0)
        return 0.0;
    const double fl = std::floor(p);
    const int i0 = static_cast<int>(fl);
    const double f = p - fl;
    const auto at = [d, n](int i) noexcept HBA_NONBLOCKING -> double {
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

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& s : state)
            s.reset();
        rampLeft = 0;
        primed = false;
    }

    void setTarget(const Biquad* target, int targetCount, int samples) noexcept HBA_NONBLOCKING {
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

    double process(double x, double stageCeiling) noexcept HBA_NONBLOCKING {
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

inline Drive makeDrive(double amount) noexcept HBA_NONBLOCKING {
    Drive d;
    d.gain = zplane::driveGain(amount);
    d.blend = std::clamp(4.0 * amount, 0.0, 1.0);
    d.post = 1.0 / ((1.0 - d.blend) + d.blend * d.gain);
    return d;
}

inline double applyDrive(const Drive& d, double x) noexcept HBA_NONBLOCKING {
    return d.blend > 0.0 ? (1.0 - d.blend) * x + d.blend * std::tanh(d.gain * x) : x;
}

struct VoiceSmooth {
    bool init = false;
    double scanFrame = 0.0;
    double clockLog = 15.0;
    double bits = 16.0;
    double sub = 0.0;
    double speed = 1.0;
};

// The window a head plays, in source samples.
struct Pass {
    double winA = 0.0;
    double winB = 1.0;
    double xfade = 0.0;
    double period = 1.0;
    double back = 1.0; // how far the seam sends the head back: a period, or in Step into the next window
    loop::Window next; // Step's next window
};

// A grain of Stretch or Beats: where it reads, which way, and its window in converter ticks.
struct Grain {
    bool active = false;
    bool head = false; // a hit kept whole: it starts at full level
    double pos = 0.0;  // source samples at mip 0
    int dir = 1;
    bool tail = false; // Beats: fills the gap after a hit, at stretch::tailLevel
    double age = 0.0, len = 0.0, in = 0.0, out = 0.0;
    double cut = 1.0, cutStep = 0.0; // a cut fades the grain out over stretch::kCutSeconds
    Pass pass;                       // Step: the window it started in, which it plays while the voice's walks on
};

// Both sides share tick times, never their sample holds, nonlinear history or filter state.
struct VoiceSide {
    double dacHeld = 0.0;
    double blepPrev = 0.0;
    double blepPrevCorr = 0.0;
    ReconRamp recon;
    PreampAdaa preamp;
    ZPlaneRamp zplane;

    void quantize(double raw, double bits, bool muLaw, double t, double& corrNow) noexcept HBA_NONBLOCKING {
        const double q = dac::quantize(raw, bits, muLaw);
        const double delta = q - dacHeld;
        dacHeld = q;
        blepPrevCorr += delta * 0.5 * t * t;
        corrNow -= delta * 0.5 * (1.0 - t) * (1.0 - t);
    }

    double convert(double correction, const dac::Preamp& pre, double biasOut, double& zoh,
                   double& smooth) noexcept HBA_NONBLOCKING {
        zoh = blepPrev + blepPrevCorr;
        blepPrev = dacHeld;
        blepPrevCorr = correction;
        smooth = recon.process(zoh, 0.0);
        return (preamp.process(pre.gain * smooth + pre.bias) - biasOut) * pre.makeup;
    }

    double filter(double x, const Drive& drive) noexcept HBA_NONBLOCKING {
        const double y = zplane.process(applyDrive(drive, x), zplane::kStageCeiling) * drive.post;
        if (std::isfinite(y))
            return y;
        zplane.reset();
        recon.reset();
        return 0.0;
    }
};

// The ends Zero Lock last moved, and where to.
struct Snap {
    double rawA = -1.0, rawB = -1.0;
    loop::Window to;
};

struct Voice : Pass {
    bool active = false;
    bool held = false;
    bool sustained = false;
    int midiNote = 60;
    int memberChannel = 1;
    std::uint64_t age = 0;
    float velocity = 0.8f;
    double playedVelocity = 0.8; // the velocity it sounds at: a note fading out for the next keeps its own
    float voiceRnd = 0.0f;
    float startRnd01 = 0.0f;
    float notePressure = 0.0f;
    double targetPitch = 60.0;
    double currentPitch = 60.0;

    hba::dsp::Adsr ampEnv{kAdsrShape};
    hba::dsp::Adsr fltEnv{kAdsrShape};

    // Each voice's own Motion clock, for its function generators, and what they sent on the last tick.
    double notePpq = 0.0;
    double noteSec = 0.0;
    double releasePpq = -1.0;
    std::uint32_t seed = 0;
    std::array<double, kFuncCount> funcSends{};
    hba::core::ModPlayback<MotionTraits> modPlayback{};

    SampleEngine engine = SampleEngine::classic;
    bool stereo = false;
    int srcIndex = 0;
    int slice = 0;
    bool sourcePending = true; // takes the block's source when it first renders
    double pos = 0.0;          // the playhead, in the source's own samples
    int dir = 1;
    double stepOffset = 0.0, nextOffset = 0.0; // Step: how far the window has walked, and will have after its seam
    double scanPhase = 0.0;
    bool fresh = true;
    bool oneShotDone = false;
    double gate = 1.0;
    bool restartPending = false;
    bool hit = false;    // Slice One Shot: the slice plays whole, whatever its key does
    bool choked = false; // fading out: a newer slice choked it

    std::array<Grain, stretch::kGrainSlots> grains{};
    bool playingHits = false;
    int youngest = -1;             // the grain started last
    bool timeDone = false;         // the time head has reached the end of a window played once
    double segA = 0.0, segB = 0.0; // Beats: the hit the head is in, from its transient to the next
    double tailGain = 1.0;         // Beats: the level its tail grains play at now

    Snap snap, nextSnap;

    double dacPhase = 1.0;
    VoiceSide left, right;
    double subPhase = 0.0;

    std::uint32_t driftRng = 1;
    double driftA = 0.0, driftB = 0.0, driftTargetA = 0.0, driftTargetB = 0.0;
    int driftCountdown = 0;

    bool zInit = false;
    double zMorph = 0.0, zFreq = 0.5, zTransform = 0.5, zScaleLog = 0.0, zDrive = 0.0;

    VoiceSmooth sm;

    void reset(int idx) noexcept HBA_NONBLOCKING {
        const int keepIdx = idx;
        *this = Voice{};
        driftRng = 0x9E3779B9u ^ static_cast<std::uint32_t>(keepIdx * 7919 + 17);
    }

    double nextRandom() noexcept HBA_NONBLOCKING {
        driftRng ^= driftRng << 13;
        driftRng ^= driftRng >> 17;
        driftRng ^= driftRng << 5;
        return static_cast<double>(driftRng) / 2147483647.5 - 1.0;
    }
};

using loop::smoothstep;

// What a voice plays this control tick, worked out once from its settings.
// Converter ticks of fade-in a Beats hit starts with: its transient kept, its first sample never a step.

struct VoiceRun {
    const SampleData* src = nullptr;
    bool steady = false;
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
    dac::Preamp pre{};
    double preampBiasOut = 0.0;
    Drive drive{};
    double panL = 1.0, panR = 1.0;
    double subRatio = 0.5;
    double startEff = 0.0;
    double loopLength = 1.0, crossfade = 0.0;
    bool grainWindow = false; // Freeze holds the window to a grain's length
    bool zeroLock = false;
    TimeMode time = TimeMode::varispeed; // Varispeed wherever Time does not act
    double speed = 1.0;                  // Speed with Fit, where Time acts
    double grainMs = 60.0;
    double smooth = 0.7;
    bool once = false;           // the window plays once: One Shot, or a Slice One Shot hit
    bool frozen = false;         // Stretch and Beats under Freeze: the head holds at the window's start
    double endFadeSamples = 0.0; // a window played once fades into its end over this much source

    bool walks() const noexcept HBA_NONBLOCKING { return direction == Direction::step && !once; }
};

} // namespace

// Slower than this a playhead stands still.
inline constexpr double kStalledSpeed = 1.0e-3;
// The longest a One Shot slice is reported to play on for, however slow a route can make it.
inline constexpr double kLongestHitSeconds = 600.0;

// How long a source and its longest slice last as recorded.
struct SourceSeconds {
    float whole = 0.0f;
    float slice = 0.0f;
};
static_assert(std::atomic<SourceSeconds>::is_always_lock_free);

// How far down the notes are bent, in semitones.
struct BentDown {
    float master = 0.0f;
    float member = 0.0f; // the MPE member bent furthest
};
static_assert(std::atomic<BentDown>::is_always_lock_free);

inline SourceSeconds secondsOf(const SampleData& s) noexcept HBA_NONBLOCKING {
    int longest = 0;
    for (int i = 0; i < std::max(1, s.sliceCount); ++i)
        longest = std::max(longest, s.sliceEnd(i) - s.sliceStart(i));
    return {static_cast<float>(s.length / s.rate), static_cast<float>(longest / s.rate)};
}

struct Engine::Impl {
    std::array<const SampleData*, kVaultCount> vaultPtrs{};
    const SincTable* sinc = nullptr;
    double sampleRate = 48000.0;
    std::atomic<double> lastBpm{120.0};
    std::atomic<int> osOverride{0};
    int activeOs = 2;

    struct Import {
        std::shared_ptr<const SampleData> data;
        std::uint32_t generation = 0;
    };
    hba::dsp::SampleExchange<Import> imports;
    std::atomic<SourceSeconds> importSeconds{};
    std::atomic<BentDown> bentDown{};
    const SampleData* user = nullptr;
    std::uint32_t userGen = 0;
    int currentSource = 12;

    std::array<Voice, kMaxVoices> voices{};
    std::array<SampleCell, kMaxVoices> cells{};
    double preparedRate = 0.0;
    bool offline = false;
    hba::dsp::MemberNotes monoStack{};
    std::uint64_t noteCounter = 0;
    std::uint32_t seedCounter = 0;
    int lastMidiNote = 60;
    bool hasLastNote = false;
    hba::dsp::MemberPedals pedals{};
    VoiceMode lastVoiceMode = VoiceMode::poly;
    GlideMode lastGlideMode = GlideMode::legato;
    // The last block's settings that decide what a note does when it starts or ends.
    PlayMode playModeNow = PlayMode::chromatic;
    bool sliceOneShotNow = false;
    bool chokeNow = false;
    int telemetryLead = -1;

    float memberBendRangeSt = 48.0f;
    std::array<float, 17> chBendSt{};
    std::array<float, 17> chPress{};
    std::array<float, 17> chSlide{};

    static std::uint64_t packTouch(bool active, int midiNote, int chordMode) noexcept HBA_NONBLOCKING {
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
    hba::dsp::TuningTable tuning = hba::dsp::TuningTable::equal12();
    ModSourceValues modSources{};
    hba::dsp::LaneClock laneClock{};
    hba::core::ModPlayback<MotionTraits> modPlayback{};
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
        if (preparedRate != sampleRate) {
            // The converter can tick faster than a low-rate host, even just above 48 kHz with Drift.
            const double maxRate = std::max(sampleRate, dac::kMaxClockHz * (1.0 + kClockDrift));
            for (auto& cell : cells)
                cell.prepare(maxRate);
            preparedRate = sampleRate;
        }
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

    void reset() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < kMaxVoices; ++i)
            voices[static_cast<std::size_t>(i)].reset(i);
        monoStack.clear();
        noteCounter = 0;
        hasLastNote = false;
        pedals = {};
        for (auto& x : chBendSt)
            x = 0.0f;
        for (auto& x : chPress)
            x = 0.0f;
        for (auto& x : chSlide)
            x = 0.0f;
        // What the editor holds is its own to let go of, so touchPacked stays and the chord starts again.
        touchWasActive = false;
        lastTouchChordMode = -1;
        touchNoteCount = 0;
        for (auto& x : touchNotes)
            x = -1;
        for (auto& x : modSources)
            x = 0.0;
        laneClock = {};
        modPlayback = {};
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
        for (auto& x : waveRingL)
            x = 0.0f;
        for (auto& x : waveRingR)
            x = 0.0f;
        waveWrite = 0;
        waveDecim = 0;
        for (auto& x : dacStepRing)
            x = 0.0f;
        for (auto& x : dacSmoothRing)
            x = 0.0f;
        dacWrite = 0;
        telemetry = {};
        telemetry.sampleRate = static_cast<float>(sampleRate);
    }

    const SampleData* sourceAt(int index) const noexcept HBA_NONBLOCKING {
        if (index >= 0 && index < kVaultCount)
            return vaultPtrs[static_cast<std::size_t>(index)];
        return index == kUserSource ? user : nullptr;
    }

    // How long a One Shot slice can play on once its key is up: the longest slice at the slowest `low` lets it move.
    // One that stands still ends with its key.
    double hitSeconds(const Params& params, const Params& low, const Params& high) const noexcept HBA_NONBLOCKING {
        const auto mode = static_cast<PlayMode>(params.choice(ParamId::playMode));
        if (mode != PlayMode::slice ||
            static_cast<SliceTrigger>(params.choice(ParamId::sliceTrigger)) != SliceTrigger::oneShot)
            return 0.0;
        const int index = params.choice(ParamId::source);
        const SourceSeconds source = index >= 0 && index < kVaultCount
                                         ? secondsOf(*vaultPtrs[static_cast<std::size_t>(index)])
                                         : importSeconds.load(std::memory_order_relaxed);
        const double fit = stretch::fitSpeed(static_cast<double>(source.whole), params.choice(ParamId::timeFit),
                                             lastBpm.load(std::memory_order_relaxed));
        if (stretch::playSpeed(static_cast<double>(high[ParamId::timeSpeed]), fit) < kStalledSpeed)
            return 0.0;
        double speed = std::max(kStalledSpeed, stretch::playSpeed(static_cast<double>(low[ParamId::timeSpeed]), fit));
        if (static_cast<SampleEngine>(params.choice(ParamId::engine)) == SampleEngine::classic &&
            stretch::timeOf(mode, static_cast<TimeMode>(params.choice(ParamId::timeMode))) == TimeMode::varispeed) {
            // The wheel may still go to the bottom of Bend. A host can set a wider range, and an MPE member has its
            // own: those count as far as they are bent now.
            const auto bent = bentDown.load(std::memory_order_relaxed);
            const double wheel = -static_cast<double>(
                kBendSemitones[static_cast<std::size_t>(std::clamp(params.choice(ParamId::bendRange), 0, 4))]);
            const double bend = std::min(wheel, static_cast<double>(bent.master)) + static_cast<double>(bent.member);
            const double semitones = bend + static_cast<double>(low[ParamId::tune]) +
                                     0.01 * static_cast<double>(low[ParamId::fine]) +
                                     12.0 * std::round(static_cast<double>(params[ParamId::octave])) -
                                     kPitchDrift * static_cast<double>(high[ParamId::drift]);
            speed *= std::exp2(semitones / 12.0);
        }
        return std::min(static_cast<double>(source.slice) / speed, kLongestHitSeconds);
    }

    int allocateVoice(int midiNote, int memberChannel) noexcept HBA_NONBLOCKING {
        return static_cast<int>(hba::dsp::chooseVoice(
            voices,
            [&](const Voice& v) { return v.active && v.midiNote == midiNote && v.memberChannel == memberChannel; },
            [](const Voice& v) { return !v.active; },
            [](const Voice& v) {
                return (v.held ? 1000.0 : 0.0) + v.ampEnv.level() * 100.0 + static_cast<double>(v.age) * 1.0e-6;
            }));
    }

    // Starts the voice's sound from the top: playhead, converter, filters and envelopes.
    void restartVoice(Voice& v) noexcept HBA_NONBLOCKING {
        v.restartPending = false;
        v.sourcePending = true;
        v.fresh = true;
        v.oneShotDone = false;
        v.playedVelocity = v.velocity;
        v.gate = 1.0;
        v.choked = false;
        for (auto& g : v.grains)
            g.active = false;
        v.youngest = -1;
        v.timeDone = false;
        v.tailGain = 1.0;
        v.stepOffset = 0.0;
        v.scanPhase = 0.0;
        v.dacPhase = 1.0;
        v.left = v.right = {};
        v.stereo = false;
        v.snap = v.nextSnap = {};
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
        v.modPlayback = modPlayback;
        for (auto& f : v.funcSends)
            f = 0.0;
        v.startRnd01 = static_cast<float>(0.5 + 0.5 * v.nextRandom());
        v.voiceRnd = static_cast<float>(v.nextRandom());
        if (!v.held && !v.sustained && !keepsPlaying(v))
            releaseVoice(v);
    }

    // A Slice One Shot hit ignores its key's release; the voice loop ends one whose time cannot move (`stalled`).
    static bool keepsPlaying(const Voice& v) noexcept HBA_NONBLOCKING { return v.hit; }

    // A new slice cuts every other voice: Choke.
    void chokeOthers(int keep) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < kMaxVoices; ++i) {
            auto& o = voices[static_cast<std::size_t>(i)];
            if (i != keep && o.active)
                o.choked = true;
        }
    }

    void releaseVoice(Voice& v) noexcept HBA_NONBLOCKING {
        v.ampEnv.release();
        v.fltEnv.release();
        if (v.releasePpq < 0.0)
            v.releasePpq = v.notePpq;
    }

    void triggerVoice(int idx, int midiNote, float velocity, int memberChannel, bool legatoSlide, bool shouldGlide,
                      double glideFromPitch) noexcept HBA_NONBLOCKING {
        auto& v = voices[static_cast<std::size_t>(idx)];
        const bool wasActive = v.active;
        const bool sounding = wasActive && v.ampEnv.level() > 1.0e-3 && !v.oneShotDone;
        v.active = true;
        v.held = true;
        v.sustained = false;
        v.midiNote = midiNote;
        v.memberChannel = std::clamp(memberChannel, kAudition, 16);
        v.hit = playModeNow == PlayMode::slice && sliceOneShotNow;
        // A legato note continues the one sounding, so its level does too.
        if (!(legatoSlide && wasActive))
            v.velocity = std::clamp(velocity, 0.01f, 1.0f);
        v.notePressure = 0.0f;
        v.age = ++noteCounter;
        v.targetPitch = tuning.keyMidi(midiNote);
        v.currentPitch = shouldGlide ? glideFromPitch : v.targetPitch;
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
                GlideMode gMode) noexcept HBA_NONBLOCKING {
        const int note = std::clamp(midiNote, 0, 127);
        if (playModeNow != PlayMode::slice && !tuning.isMapped(note))
            return;
        const int ch = std::clamp(memberChannel, kAudition, 16);
        if (vMode == VoiceMode::poly) {
            const int idx = allocateVoice(note, ch);
            if (chokeNow && playModeNow == PlayMode::slice)
                chokeOthers(idx);
            const bool shouldGlide = (gMode == GlideMode::always) && hasLastNote;
            triggerVoice(idx, note, velocity, ch, false, shouldGlide, tuning.keyMidi(lastMidiNote));
            return;
        }
        const bool hadHeld = monoStack.top().note >= 0;
        monoStack.push(note, ch, std::clamp(velocity, 0.01f, 1.0f));
        auto& v0 = voices[0];
        // Each key of Slice mode is its own slice, so even Legato starts it from the top.
        const bool legatoNoRetrig =
            (vMode == VoiceMode::legato) && hadHeld && v0.active && !v0.oneShotDone && playModeNow != PlayMode::slice;
        const bool shouldGlide = ((gMode == GlideMode::always) && hasLastNote) || (hadHeld && v0.active);
        const double glideFrom = v0.active ? v0.currentPitch : tuning.keyMidi(lastMidiNote);
        triggerVoice(0, note, velocity, ch, legatoNoRetrig, shouldGlide, glideFrom);
        for (int i = 1; i < kMaxVoices; ++i)
            voices[static_cast<std::size_t>(i)].ampEnv.release();
        if (chokeNow && playModeNow == PlayMode::slice)
            chokeOthers(0);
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
        v.hit = playModeNow == PlayMode::slice && sliceOneShotNow;
        if ((mode == VoiceMode::mono || playModeNow == PlayMode::slice) && v.active)
            v.restartPending = true;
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
            v0.held = false;
            if (keepsPlaying(v0))
                return;
            if (pedals.holds(ch)) {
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
            if (v.active && v.held && v.midiNote == note && v.memberChannel == ch) {
                v.held = false;
                if (keepsPlaying(v))
                    continue;
                if (pedals.holds(ch))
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

    // MIDI lets go of the keyboard's notes, or of one member's. The Touch Play chord is the editor's, so it plays on
    // unless `keepAudition` is false.
    void releaseAllNotes(bool keepAudition, int member = 0) noexcept HBA_NONBLOCKING {
        if (keepAudition)
            monoStack.clearMidi(member);
        else
            monoStack.clear();
        bool stillHeld = false;
        for (auto& v : voices) {
            if (keepAudition && v.active) {
                if (v.memberChannel == kAudition || (member && v.memberChannel != member)) {
                    stillHeld |= v.held || v.sustained;
                    continue;
                }
                if (lastVoiceMode != VoiceMode::poly && &v == &voices[0] && returnToHeld(lastVoiceMode)) {
                    stillHeld = true;
                    continue;
                }
            }
            v.held = false;
            v.sustained = false;
            v.restartPending = false;
            releaseVoice(v);
        }
        if (!stillHeld)
            laneClock.releasePpq = laneClock.notePpq;
    }

    void syncNoteParams(const Params& params) noexcept HBA_NONBLOCKING {
        playModeNow = static_cast<PlayMode>(params.choice(ParamId::playMode));
        sliceOneShotNow = params.choice(ParamId::sliceTrigger) == static_cast<int>(SliceTrigger::oneShot);
        chokeNow = params.on(ParamId::sliceChoke);
        changeVoiceMode(static_cast<VoiceMode>(params.choice(ParamId::voiceMode)));
        lastGlideMode = static_cast<GlideMode>(params.choice(ParamId::glideMode));
    }

    // Poly keeps a voice per key and mono one voice over a stack of keys, so notes held under one cannot be
    // released by the other: a change of mode lets go of every note. A latched Touch Play chord starts again in the
    // new mode.
    void changeVoiceMode(VoiceMode mode) noexcept HBA_NONBLOCKING {
        if (mode == lastVoiceMode)
            return;
        releaseAllNotes(false);
        lastVoiceMode = mode;
        touchWasActive = false;
        touchNoteCount = 0;
        for (auto& note : touchNotes)
            note = -1;
    }

    void applySustain(bool down, int member = 0) noexcept HBA_NONBLOCKING {
        if (!pedals.set(down, member))
            return;
        bool releasedAny = false;
        bool anyHeld = false;
        for (auto& v : voices) {
            if (v.active && v.sustained && !pedals.holds(v.memberChannel)) {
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

    void syncTouchPlay(VoiceMode vMode, GlideMode gMode) noexcept HBA_NONBLOCKING {
        const std::uint64_t packed = touchPacked.load(std::memory_order_acquire);
        const bool touchActive = (packed & 1u) != 0u;
        const int touchChordMode = static_cast<int>((packed >> 1) & 3u);
        const int touchMidiNote = static_cast<int>((packed >> 3) & 0x7fu);
        const auto releaseTouch = [&]() noexcept HBA_NONBLOCKING {
            for (int i = 0; i < touchNoteCount; ++i)
                if (touchNotes[static_cast<std::size_t>(i)] >= 0)
                    noteOff(touchNotes[static_cast<std::size_t>(i)], kAudition, vMode);
            touchNoteCount = 0;
            for (auto& x : touchNotes)
                x = -1;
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
                noteOn(n, 0.80f, kAudition, vMode, gMode);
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

    void takeUserSample() noexcept HBA_NONBLOCKING {
        if (!imports.pull())
            return;
        user = imports.current().data.get();
        userGen = imports.current().generation;
        const int slices = user != nullptr ? std::max(1, user->sliceCount) : 1;
        for (auto& v : voices)
            if (v.active && v.srcIndex == kUserSource) {
                v.snap = v.nextSnap = {};
                v.fresh = true;
                v.slice = ((v.midiNote - kSliceBaseNote) % slices + slices) % slices;
                for (auto& g : v.grains)
                    g.active = false;
                v.youngest = -1;
                v.timeDone = false;
            }
    }

    // The window as it plays, `walked` samples into Step's walk.
    static loop::Window placeWindow(const Voice& v, const VoiceRun& run, loop::Window r, double walked,
                                    Snap& snap) noexcept HBA_NONBLOCKING {
        const SampleData& s = *run.src;
        const double lo = r.a, hi = r.b;
        auto [a, b] = loop::window(s, r, run.startEff, run.loopLength, run.grainWindow, walked);
        if (run.zeroLock && b - a > loop::kZeroLockMinWindow && !s.mips[0].empty()) {
            if (std::abs(a - snap.rawA) >= 0.5 || std::abs(b - snap.rawB) >= 0.5)
                snap = {a, b, loop::zeroLocked(s, {a, b}, r)};
            a = snap.to.a;
            b = snap.to.b;
        }
        if (v.stereo) {
            // Only whole file frames in [a,b) belong to a read, even when a filter reaches either edge.
            const double last = std::min(static_cast<double>(s.length), run.mode == PlayMode::slice && s.sliceCount > 0
                                                                            ? static_cast<double>(s.sliceEnd(v.slice))
                                                                            : hi);
            // A float row can place an integral cut (0.1 of 24000, say) just above a whole frame.
            const auto cut = [](double frame) {
                const double tolerance = std::min(0.001, frame * 0.5 * std::numeric_limits<float>::epsilon());
                return std::ceil(frame - tolerance);
            };
            a = std::clamp(cut(a), lo, std::max(lo, last - 1.0));
            b = std::min(cut(b), last);
        }
        return {a, b};
    }

    // The window the playhead loops in this tick (source samples), with its crossfade, period and seam.
    static void computeWindow(Voice& v, const VoiceRun& run) noexcept HBA_NONBLOCKING {
        const loop::Window r = loop::region(*run.src, run.mode, v.slice);
        const bool step = run.direction == Direction::step;
        if (step && loop::startOf(r, run.startEff) + v.stepOffset + kMinLoop > r.b)
            v.stepOffset = 0.0;
        const loop::Window w = placeWindow(v, run, r, step ? v.stepOffset : 0.0, v.snap);
        const auto [a, b] = w;
        v.winA = a;
        v.winB = b;
        v.xfade = run.once ? 0.0 : loop::crossfade(w, run.direction, run.crossfade);
        if (run.walks()) {
            const double width = loop::width(*run.src, r, run.loopLength, run.grainWindow);
            v.nextOffset = loop::walkOn(r, run.startEff, width, v.stepOffset, w);
            const loop::Window next = placeWindow(v, run, r, v.nextOffset, v.nextSnap);
            v.xfade = loop::stepCrossfade(w, next, run.crossfade);
            v.back = std::max(1.0, b - v.xfade - next.a);
            v.next = next;
        }
        v.period = run.direction == Direction::pingPong ? 2.0 * (b - a) : std::max(1.0, (b - a) - v.xfade);
        if (!run.walks())
            v.back = v.period;
        if (v.fresh) {
            v.fresh = false;
            const bool reverse = run.direction == Direction::reverse;
            v.pos = reverse ? b - 1.0 : a;
            v.dir = reverse ? -1 : 1;
        }
    }

    // Step's head has passed its seam: the window it landed in is the one that plays.
    static void walkWindow(Voice& v, const VoiceRun& run) noexcept HBA_NONBLOCKING {
        v.stepOffset = v.nextOffset;
        v.snap = v.nextSnap;
        computeWindow(v, run);
    }

    // Moves a playhead `step` source samples through the window `w` the way Direction plays it. A window played once
    // stops at its end and returns true there.
    static bool moveHead(const Pass& w, double& pos, int& dir, const VoiceRun& run, double step,
                         bool loopSynth) noexcept HBA_NONBLOCKING {
        const double a = w.winA, b = w.winB, X = w.xfade, period = w.period;
        if (run.once) {
            if (run.direction == Direction::reverse) {
                pos -= step;
                if (pos <= a) {
                    pos = a;
                    return true;
                }
            } else {
                pos += step;
                if (pos >= b) {
                    pos = b;
                    return true;
                }
            }
            return false;
        }
        switch (run.direction) {
        case Direction::step:
            pos += step;
            if (pos >= b) {
                pos -= w.back;
                if (pos >= b)
                    pos = b - w.back;
            } else if (loopSynth && pos < a - period) {
                pos = a;
            }
            break;
        case Direction::forward:
        case Direction::oneShot:
            pos += step;
            if (pos >= b) {
                pos -= period;
                if (pos >= b || pos < a - period)
                    pos = a + X;
            } else if (loopSynth && pos < a - period) {
                pos = a;
            }
            break;
        case Direction::reverse:
            pos -= step;
            if (pos < a) {
                pos += period;
                if (pos < a || pos >= b + period)
                    pos = b - X - 1.0;
            } else if (loopSynth && pos >= b + period) {
                pos = b - 1.0;
            }
            break;
        case Direction::pingPong:
            pos += static_cast<double>(dir) * step;
            if (pos >= b) {
                pos = std::max(a, b - (pos - b));
                dir = -1;
            } else if (pos < a) {
                pos = std::min(b, a + (a - pos));
                dir = 1;
            }
            break;
        case Direction::count:
            break;
        }
        return false;
    }

    // Moves the voice's own playhead, and in Step the window with it.
    static bool moveVoiceHead(Voice& v, const VoiceRun& run, double step, bool loopSynth) noexcept HBA_NONBLOCKING {
        const double before = v.pos;
        const bool ended = moveHead(v, v.pos, v.dir, run, step, loopSynth);
        if (run.walks() && v.pos < before) {
            walkWindow(v, run);
            if (v.pos < v.winA || v.pos >= v.winB)
                v.pos = v.winA + v.xfade;
        }
        return ended;
    }

    // Moves a grain through `w`: in Step it crosses into the next window as the head does, and stays in that one.
    static bool moveGrain(Grain& g, const Pass& w, const VoiceRun& run, double step,
                          bool loopSynth) noexcept HBA_NONBLOCKING {
        const double before = g.pos;
        const bool ended = moveHead(w, g.pos, g.dir, run, step, loopSynth);
        if (run.walks() && g.pos < before) {
            auto& p = g.pass;
            p.winA = p.next.a;
            p.winB = p.next.b;
            p.period = p.back = std::max(1.0, p.winB - p.winA - p.xfade);
            p.next = {p.winA, p.winB};
        }
        return ended;
    }

    // The source at `pos` as the window `w` plays it: across the seam, its end fades into where the head goes next.
    double readWindow(const Pass& w, const VoiceRun& run, double pos) const noexcept HBA_NONBLOCKING {
        const auto read = [&](double p) noexcept HBA_NONBLOCKING -> double {
            return readAt<false>(run.mipData, run.mipLen, p * run.mipScale, run.interp, *sinc);
        };
        const double a = w.winA, b = w.winB, X = w.xfade;
        double y = read(pos);
        if (X > 1.0) {
            if (run.direction == Direction::reverse) {
                if (pos < a + X && pos >= a) {
                    const double g = smoothstep((a + X - pos) / X);
                    y = (1.0 - g) * y + g * read(pos + w.back);
                }
            } else if (pos >= b - X && pos < b) {
                const double g = smoothstep((pos - (b - X)) / X);
                y = (1.0 - g) * y + g * read(pos - w.back);
            }
        }
        return y;
    }

    // A window played once fades into its end over End Fade (never under kMinEndFadeSeconds, so it ends on silence).
    double endGain(const Voice& v, const VoiceRun& run, double head) const noexcept HBA_NONBLOCKING {
        if (!run.once)
            return 1.0;
        const double left = run.direction == Direction::reverse ? head - v.winA : v.winB - head;
        return stretch::rise(left / std::max(1.0, run.endFadeSamples));
    }

    // Moves the playhead one converter tick (`step` source samples) and reads the source there.
    double tickRead(Voice& v, const VoiceRun& run, double step, bool loopSynth) noexcept HBA_NONBLOCKING {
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
        if (moveVoiceHead(v, run, step, loopSynth))
            v.oneShotDone = true;
        return readWindow(v, run, v.pos) * endGain(v, run, v.pos);
    }

    // One tick at the converter clock. The head moves in file time, independent of the read's pitch.
    std::array<double, 2> engineRead(Voice& v, SampleCell& cell, const VoiceRun& run, double clockHz, double pitchStep,
                                     double remaining) noexcept HBA_NONBLOCKING {
        const double a = v.winA, b = v.winB;
        const bool ping = !run.once && run.direction == Direction::pingPong;
        if (!ping || run.frozen)
            v.dir = run.direction == Direction::reverse ? -1 : 1;
        const double speed = run.frozen ? 0.0 : v.sm.speed * run.src->rate / clockHz;
        const double turn = ping ? hba::dsp::kPingPongTurn : 0.0;
        if (run.once && !run.frozen && (v.dir < 0 ? v.pos < a : v.pos >= b)) {
            v.oneShotDone = true;
            return {};
        }
        if (run.frozen || v.pos < a - turn || (ping ? v.pos > b - turn : v.pos >= b))
            v.pos = v.dir < 0 ? b - 1.0 : a;
        const double step = static_cast<double>(v.dir) * speed;
        const auto out = cell.tick(v.engine, *run.src, {v.pos, step}, clockHz, pitchStep * clockHz / run.src->rate,
                                   v.seed, remaining);
        const double gain = endGain(v, run, v.pos);
        v.pos += step;
        if (v.pos < a - turn || v.pos >= b - turn) {
            if (run.once) {
                v.pos = std::clamp(v.pos, a, b - 1.0);
                v.oneShotDone = true;
            } else if (ping) {
                // Preserve the overshoot even if one tick crosses several turns.
                const double span = b - a;
                double phase = std::fmod(v.pos - a + turn, 2.0 * span);
                if (phase < 0.0)
                    phase += 2.0 * span;
                if (phase >= span) {
                    phase = 2.0 * span - phase;
                    v.dir = -v.dir;
                }
                v.pos = a - turn + phase;
            } else {
                v.pos = hba::dsp::foldIntoLoop({a, b, hba::dsp::LoopWrap::loop}, v.pos);
                if (run.walks()) {
                    const double past = v.pos - a;
                    walkWindow(v, run);
                    v.pos = v.winA + std::min(past, v.winB - v.winA - 1.0);
                    cell.setWindow(v.winA, v.winB, false, false);
                }
            }
        }
        return {out[0] * gain, out[1] * gain};
    }

    // A free grain slot, else the quietest grain's, so a window looping faster than the slots turn over (a few ms
    // at 16x) cuts the least.
    static int grainSlot(Voice& v) noexcept HBA_NONBLOCKING {
        int quietest = 0;
        double least = 2.0;
        for (int i = 0; i < stretch::kGrainSlots; ++i) {
            const auto& g = v.grains[static_cast<std::size_t>(i)];
            if (!g.active)
                return i;
            const double w = stretch::window(g.age, g.len, g.in, g.out) * g.cut;
            if (w < least) {
                least = w;
                quietest = i;
            }
        }
        return quietest;
    }

    // Moves a grain's planned start onto the waveform the youngest grain is playing where they will overlap (WSOLA
    // on the source's own samples, hba/dsp/extrema_ola.h), within `radius` source samples either side.
    double aligned(const Voice& v, const SampleData& s, double target, double overlap, double pitchStep,
                   double radius) const noexcept HBA_NONBLOCKING {
        if (v.youngest < 0 || radius < 4.0)
            return target;
        const auto& ref = v.grains[static_cast<std::size_t>(v.youngest)];
        if (!ref.active || ref.dir < 0)
            return target;
        // The 48-tick template sits in the middle of the overlap, as HBAG96's grains align.
        const double tMid = std::max(0.0, 0.5 * overlap - 24.0);
        const auto& d = s.mips[0];
        const double best = hba::dsp::bestWsolaAlignedStart(d.data(), d.size(), ref.pos + tMid * pitchStep, pitchStep,
                                                            target + tMid * pitchStep, pitchStep, radius);
        return best - tMid * pitchStep;
    }

    // Starts a grain at `at`: `head` grains keep an attack whole (Beats' hits, a note's first grain).
    void spawnGrain(Voice& v, double at, int dir, double len, double in, double out, bool head,
                    bool tail) noexcept HBA_NONBLOCKING {
        const int slot = grainSlot(v);
        auto& g = v.grains[static_cast<std::size_t>(slot)];
        g = Grain{};
        g.active = true;
        g.head = head;
        g.tail = tail;
        g.pos = at;
        g.dir = dir;
        g.pass = v;
        g.len = std::max(1.0, len);
        g.in = std::clamp(in, 0.0, g.len);
        g.out = std::clamp(out, 0.0, g.len - g.in);
        v.youngest = slot;
    }

    static void cutGrains(Voice& v, double cutStep) noexcept HBA_NONBLOCKING {
        for (auto& g : v.grains)
            if (g.active && g.cutStep <= 0.0)
                g.cutStep = cutStep;
    }

    // Beats: a hit starting at `at` plays its whole segment, to the next transient, at the key's pitch; the grains
    // before it are cut.
    void startHit(Voice& v, const SampleData& s, double at, double pitchStep, double grainTicks, double cutStep,
                  double fadeInTicks) noexcept HBA_NONBLOCKING {
        cutGrains(v, cutStep);
        const int next = s.onsetAfter(at);
        v.segA = at;
        v.segB = next < s.onsetCount ? std::min(static_cast<double>(s.onsets[static_cast<std::size_t>(next)]), v.winB)
                                     : v.winB;
        const double segTicks = std::max(stretch::kMinGrainTicks, (v.segB - v.segA) / pitchStep);
        // The tail that follows overlaps its whole first half, so the hit's fade-out is half a tail grain.
        const double tailTicks = stretch::tailLength(grainTicks, segTicks, stretch::kMinGrainTicks);
        spawnGrain(v, at, 1, segTicks, fadeInTicks, stretch::kBeatsFadeShare * tailTicks, true, false);
    }

    // Stretch and Beats: the time head moves through the window at Speed while grains read it at the key's pitch
    // (`pitchStep` source samples a tick), each laid where the head is when the one before starts to fade.
    double timeRead(Voice& v, const VoiceRun& run, double speed, double pitchStep, double clockHz,
                    bool loopSynth) noexcept HBA_NONBLOCKING {
        const SampleData& s = *run.src;
        const double headStep = speed * s.rate / clockHz;
        const double before = v.pos;
        if (!v.timeDone) {
            if (run.frozen)
                v.pos = run.direction == Direction::reverse ? v.winB - 1.0 : v.winA;
            else if (moveVoiceHead(v, run, headStep, loopSynth))
                v.timeDone = true;
        }
        const double grainTicks = std::max(stretch::kMinGrainTicks, run.grainMs * 0.001 * clockHz);
        const double cutStep = 1.0 / std::max(1.0, stretch::kCutSeconds * clockHz);
        const bool beats = stretch::grainMode(run.time, run.direction, run.frozen ? 0.0 : run.speed) == TimeMode::beats;
        const auto* young = v.youngest >= 0 ? &v.grains[static_cast<std::size_t>(v.youngest)] : nullptr;
        const bool none = young == nullptr || !young->active;
        const bool changing = !none && v.playingHits != beats;
        v.playingHits = beats;

        if (beats) {
            const double hitIn = stretch::kHitFadeSeconds * clockHz;
            if ((none || changing) && !v.timeDone) {
                startHit(v, s, before, pitchStep, grainTicks, cutStep, changing ? hitIn : 0.0);
            } else if (!v.timeDone && v.pos < before) {
                // The loop came round: its start is a hit.
                startHit(v, s, v.pos, pitchStep, grainTicks, cutStep, hitIn);
            } else if (!v.timeDone && v.pos >= v.segB && v.segB < v.winB) {
                // The head passed a transient: the last one it passed starts its hit there, whole.
                const int last = s.onsetAfter(v.pos) - 1;
                const double at = last >= 0 ? static_cast<double>(s.onsets[static_cast<std::size_t>(last)]) : v.segB;
                startHit(v, s, std::max(at, v.segB), pitchStep, grainTicks, cutStep, hitIn);
            } else if (!v.timeDone && young != nullptr && young->age >= young->len - young->out) {
                // The tail: the hit's last stretch looped, each grain moved onto the one before.
                const double segTicks = (v.segB - v.segA) / pitchStep;
                const double len = stretch::tailLength(grainTicks, segTicks, stretch::kMinGrainTicks);
                const double srcLen = len * pitchStep;
                const double radius = std::min(stretch::searchRadius(1.0, s.rate), 0.5 * (v.segB - v.segA));
                const double latest = v.segB - srcLen;
                const double at = aligned(v, s, latest - radius, young->out, pitchStep, radius);
                spawnGrain(v, std::clamp(at, v.segA, std::max(v.segA, latest)), 1, len, young->out,
                           stretch::kBeatsFadeShare * len, false, true);
            }
        } else if (!v.timeDone && (none || changing || young->age >= young->len - young->out)) {
            if (changing)
                cutGrains(v, cutStep);
            const int dir = run.direction == Direction::reverse ? -1 : v.dir;
            double len = grainTicks;
            const double in = changing ? 1.0 / cutStep : (none ? 0.0 : young->out);
            double at = none ? before : v.pos;
            if (!none && dir > 0)
                at = aligned(v, s, at, in, pitchStep, stretch::searchRadius(run.smooth, s.rate));
            at = std::clamp(at, v.winA, std::max(v.winA, v.winB - 1.0));
            if (run.once)
                len = std::min(len, (dir > 0 ? v.winB - at : at - v.winA) / pitchStep);
            if (len < stretch::kMinGrainTicks)
                v.timeDone = run.once;
            else
                spawnGrain(v, at, dir, len, in, stretch::fadeShare(run.smooth) * len, none, false);
        }

        const double tail =
            beats ? stretch::tailLevel((v.pos - v.segA) / std::max(1.0, v.segB - v.segA), run.smooth) : 1.0;
        v.tailGain = tail;
        double y = 0.0;
        bool any = false;
        for (auto& g : v.grains) {
            if (!g.active)
                continue;
            const Pass& pass = run.walks() ? g.pass : v;
            const double w = stretch::window(g.age, g.len, g.in, g.out) * g.cut * (g.tail ? tail : 1.0);
            if (w > 0.0)
                y += w * readWindow(pass, run, g.pos);
            g.age += 1.0;
            if (g.cutStep > 0.0)
                g.cut -= g.cutStep;
            if (g.age >= g.len || g.cut <= 0.0 || moveGrain(g, pass, run, pitchStep, loopSynth))
                g.active = false;
            any = any || g.active;
        }
        if (run.once && v.timeDone && !any)
            v.oneShotDone = true;
        return y * endGain(v, run, v.pos);
    }

    void process(const Params& params, const Transport& transport, const Expression& expression, float* outL,
                 float* outR, int numSamples) noexcept HBA_NONBLOCKING {
        hba::dsp::ScopedFlushDenormals flushDenormals;
        if (numSamples <= 0 || outL == nullptr || outR == nullptr || sinc == nullptr)
            return;

        takeUserSample();

        applySustain(expression.sustain);

        currentSource = std::clamp(params.choice(ParamId::source), 0, kSourceCount - 1);
        syncNoteParams(params);
        syncTouchPlay(lastVoiceMode, lastGlideMode);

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
                v.left.recon.reset();
                v.right.recon.reset();
                v.left.zplane.reset();
                v.right.zplane.reset();
            }
            activeOs = os;
        }

        const double osSr = sampleRate * static_cast<double>(os);
        const double bpm =
            (transport.bpm >= 20.0 && transport.bpm <= 400.0 && std::isfinite(transport.bpm)) ? transport.bpm : 120.0;
        lastBpm.store(bpm, std::memory_order_relaxed);
        const double beatsPerSample = bpm / (60.0 * sampleRate);
        if (transport.playing)
            internalPpq = transport.ppq;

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

        const auto sampleEngine = static_cast<SampleEngine>(params.choice(ParamId::engine));
        const auto playMode = static_cast<PlayMode>(params.choice(ParamId::playMode));
        const auto direction = static_cast<Direction>(params.choice(ParamId::direction));
        const auto interp = static_cast<Interp>(params.choice(ParamId::interp));
        const auto recon = static_cast<Recon>(params.choice(ParamId::recon));
        const bool muLaw = params.on(ParamId::muLaw);
        const bool freeze = params.on(ParamId::freeze);
        const bool zeroLock = params.on(ParamId::zeroLock);
        const auto timeSet = static_cast<TimeMode>(params.choice(ParamId::timeMode));
        const int timeFit = params.choice(ParamId::timeFit);
        const double endFadeSec = std::max(kMinEndFadeSeconds, 0.001 * static_cast<double>(params[ParamId::endFade]));
        const double chokeStep = 1.0 / (kChokeSeconds * sampleRate);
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
        const double masterBendSt = expression.hasMasterBendSt
                                        ? static_cast<double>(expression.masterBendSt)
                                        : static_cast<double>(expression.pitchBend) * bendRangeSt;
        BentDown bent{std::min(0.0f, static_cast<float>(masterBendSt)), 0.0f};
        for (std::size_t ch = 2; ch < chBendSt.size(); ++ch)
            bent.member = std::min(bent.member, chBendSt[ch]);
        bentDown.store(bent, std::memory_order_relaxed);
        tuning.setRefPitch(static_cast<double>(params[ParamId::refPitch]));

        float blockPeakL = 0.0f, blockPeakR = 0.0f;
        double sumSqL = 0.0, sumSqR = 0.0, sumProdLR = 0.0;
        double worstGr = 1.0;
        double peakAmpEnv = 0.0, peakFltEnv = 0.0;

        ModConfigs lastLiveMods{};
        ModSums lastSums{};
        Params modParams = params;
        const double gainAlpha = 1.0 - std::exp(-1.0 / (0.005 * sampleRate));
        const double paramAlpha = 1.0 - std::exp(-1.0 / (0.0015 * sampleRate));
        const double velocityCoef = hba::dsp::onePoleCoef(0.003, 1.0 / sampleRate);
        const double dcCoeff = 1.0 - (kTwoPi * 12.0 / sampleRate);
        const double declickStep = 1.0 / (kDeclickSeconds * sampleRate);
        const double oneShotStep = 1.0 / (kOneShotFadeSeconds * sampleRate);

        struct VoiceChunk {
            double start = 0.0, loopLength = 1.0, xfade = 0.1, tune = 0.0, fine = 0.0;
            double clockHz = 32000.0, bits = 16.0, preamp = 0.1, sub = 0.0;
            double zMorph = 0.0, zFreq = 0.75, zTransform = 0.5, zDrive = 0.0, zKeytrack = 0.5, zEnvAmt = 0.0;
            double drift = 0.1, spread = 0.3, velToFilt = 0.25, velToStart = 0.0, startRnd = 0.0, velToAmp = 0.6;
            double speed = 1.0, grainMs = 60.0, smooth = 0.7;
            AdsrCoefs amp{}, flt{};
        };
        const auto fillVoiceChunk = [&](const ModSums& sums) noexcept HBA_NONBLOCKING -> VoiceChunk {
            const auto vm = [&](ParamId id) noexcept HBA_NONBLOCKING -> double {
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
            c.speed = std::clamp(vm(ParamId::timeSpeed), 0.0, 4.0);
            c.grainMs = std::clamp(vm(ParamId::timeGrain), 8.0, 250.0);
            c.smooth = std::clamp(vm(ParamId::timeSmooth), 0.0, 1.0);
            c.amp = makeAdsrCoefs(sampleRate, vm(ParamId::ampAttack), vm(ParamId::ampDecay), vm(ParamId::ampSustain),
                                  vm(ParamId::ampRelease));
            c.flt = makeAdsrCoefs(sampleRate, vm(ParamId::fltAttack), vm(ParamId::fltDecay), vm(ParamId::fltSustain),
                                  vm(ParamId::fltRelease));
            return c;
        };

        const auto voiceSources = [&](const Voice& v, ModSourceValues& vs) noexcept HBA_NONBLOCKING {
            vs[static_cast<std::size_t>(ModSource::ampEnv)] = v.ampEnv.level();
            vs[static_cast<std::size_t>(ModSource::fltEnv)] = v.fltEnv.level();
            vs[static_cast<std::size_t>(ModSource::key)] = std::clamp((v.currentPitch - 60.0) / 48.0, -1.0, 1.0);
            // A voice whose fade is over restarts on this tick, at the new note's velocity.
            vs[static_cast<std::size_t>(ModSource::vel)] =
                v.restartPending && v.gate <= 0.0 ? static_cast<double>(v.velocity) : v.playedVelocity;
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
            const ModSourceValues heldSources = modSources;
            lastLiveMods = hba::core::runModulators<MotionTraits>(params, routes, modCurves, laneClock, modSources,
                                                                  motionScale, &modPlayback);
            lastSums = Matrix::sums(routes, modSources);

            const auto mv = [&](ParamId id) noexcept HBA_NONBLOCKING -> double {
                return Matrix::moved(params, lastSums, id);
            };

            // With a per-voice route, every voice (the newest too, whose key can be up while an older one is held)
            // runs the matrix's first pass on its own sources and its own note and release clocks, so its
            // functions' settings and sends are its own. The LFOs are the instrument's and send the same to all.
            const VoiceChunk sharedChunk = fillVoiceChunk(lastSums);
            std::array<VoiceChunk, kMaxVoices> voiceChunk{};
            if (!hasVoiceRoutes) {
                for (std::size_t vi = 0; vi < voices.size(); ++vi) {
                    if (!voices[vi].active)
                        continue;
                    voiceChunk[vi] = sharedChunk;
                    if (voices[vi].engine != SampleEngine::classic || sampleEngine != SampleEngine::classic)
                        cells[vi].setRows(params, lastSums);
                }
            } else {
                for (int vi = 0; vi < kMaxVoices; ++vi) {
                    auto& v = voices[static_cast<std::size_t>(vi)];
                    if (!v.active)
                        continue;
                    ModSourceValues vs = heldSources;
                    voiceSources(v, vs);
                    for (int f = 0; f < kFuncCount; ++f)
                        vs[static_cast<std::size_t>(modulatorSource(kLfoCount + f))] =
                            v.funcSends[static_cast<std::size_t>(f)];
                    hba::dsp::LaneClock vc = laneClock;
                    vc.notePpq = v.notePpq;
                    vc.noteSec = v.noteSec;
                    vc.releasePpq = v.releasePpq;
                    vc.seed = v.seed;
                    double voiceMotion = motionScale;
                    (void)hba::core::runModulators<MotionTraits>(params, routes, modCurves, vc, vs, voiceMotion,
                                                                 &v.modPlayback);
                    for (int m = 0; m < kLfoCount; ++m)
                        vs[static_cast<std::size_t>(modulatorSource(m))] =
                            modSources[static_cast<std::size_t>(modulatorSource(m))];
                    for (int f = 0; f < kFuncCount; ++f)
                        v.funcSends[static_cast<std::size_t>(f)] =
                            vs[static_cast<std::size_t>(modulatorSource(kLfoCount + f))];
                    const auto sums = Matrix::sums(routes, vs);
                    voiceChunk[static_cast<std::size_t>(vi)] = fillVoiceChunk(sums);
                    if (v.engine != SampleEngine::classic || sampleEngine != SampleEngine::classic)
                        cells[static_cast<std::size_t>(vi)].setRows(params, sums);
                }
            }

            const double glideMs = std::max(0.0, mv(ParamId::glideMs));
            const double glideCoef =
                (glideMs < 0.25) ? 1.0 : (1.0 - std::exp(-2.3025850929940459 / (glideMs * 0.001 * sampleRate)));
            const double chunkAlpha = 1.0 - std::exp(-static_cast<double>(chunk) / (0.0015 * sampleRate));

            // Each voice's run for this tick: its source, window, converter, preamp and filter targets.
            std::array<VoiceRun, kMaxVoices> runs{};
            for (int vi = 0; vi < kMaxVoices; ++vi) {
                auto& v = voices[static_cast<std::size_t>(vi)];
                if (!v.active)
                    continue;
                v.targetPitch = tuning.keyMidi(v.midiNote);
                if (v.restartPending && v.gate <= 0.0)
                    restartVoice(v);
                if (v.sourcePending) {
                    v.sourcePending = false;
                    v.srcIndex = currentSource;
                    v.engine = sampleEngine;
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
                                              vp.velToStart * v.playedVelocity * 0.5,
                                          0.0, 1.0);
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
                const double clockHz = vp.clockHz * (1.0 + kClockDrift * vp.drift * v.driftB);
                const bool scanTable = s->scan() && playMode == PlayMode::wavescan;
                run.scanMode = scanTable;
                const bool loopSynth =
                    playMode == PlayMode::loopSynth || (playMode == PlayMode::wavescan && !scanTable);
                const bool stereo = v.engine != SampleEngine::classic && stretch::timeActs(playMode);
                auto& cell = cells[static_cast<std::size_t>(vi)];
                if (v.stereo != stereo) {
                    v.stereo = stereo;
                    v.fresh = true;
                    if (stereo)
                        v.right = v.left;
                }
                if (v.fresh)
                    cell.starting = true;
                run.time = scanTable || loopSynth ? TimeMode::varispeed : stretch::timeOf(playMode, timeSet);
                run.once = direction == Direction::oneShot || v.hit;
                run.speed =
                    stretch::timeActs(playMode) && !scanTable && !loopSynth
                        ? stretch::playSpeed(vp.speed,
                                             stretch::fitSpeed(static_cast<double>(s->length) / s->rate, timeFit, bpm))
                        : 1.0;
                run.grainMs = vp.grainMs;
                run.smooth = vp.smooth;
                run.frozen = freeze && (stereo || run.time != TimeMode::varispeed);
                run.endFadeSamples = endFadeSec * s->rate;
                if (!scanTable) {
                    run.loopLength = vp.loopLength;
                    run.crossfade = stereo ? 0.0 : vp.xfade;
                    run.grainWindow = freeze && !stereo && run.time == TimeMode::varispeed;
                    run.zeroLock = zeroLock;
                    const bool stopped =
                        !v.fresh && run.speed == 0.0 && !run.frozen && (stereo || run.time != TimeMode::varispeed);
                    const double previousStart = v.winA;
                    computeWindow(v, run);
                    // A reverse one-shot ends at winA, so scrubbing it there would cut the note.
                    if (stopped && v.winA != previousStart)
                        v.pos = run.once && direction == Direction::reverse ? v.winB - 1.0 : v.winA;
                    if (stereo) {
                        cell.configure(v.engine, *s, v.winA, v.winB, run.once, direction == Direction::pingPong,
                                       !offline);
                        run.steady = std::abs(v.currentPitch - v.targetPitch) < 1.0e-10 &&
                                     (!v.sm.init || (std::abs(v.sm.clockLog - std::log2(vp.clockHz)) < 1.0e-10 &&
                                                     std::abs(v.sm.speed - run.speed) < 1.0e-10));
                    }
                }
                // The source's own samples per second at this note, to choose a mip ahead of the ticks.
                const double hz = tuning.noteToHz(v.midiNote, octShiftSt + vp.tune + vp.fine * 0.01);
                double perSecond = 0.0;
                if (scanTable)
                    perSecond = static_cast<double>(kScanFrameLength) * hz;
                else if (loopSynth)
                    perSecond = v.period * hz;
                else if (playMode == PlayMode::slice)
                    perSecond = s->rate * std::exp2((vp.tune + vp.fine * 0.01 + octShiftSt) / 12.0);
                else
                    perSecond = s->rate * hz / std::max(1.0, s->rootHz);
                if (freeze && !scanTable && !loopSynth && run.time == TimeMode::varispeed)
                    perSecond = s->rate * hz / std::max(1.0, s->rootHz);
                if (run.time == TimeMode::varispeed)
                    perSecond *= run.speed;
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
                v.left.recon.setTarget(rd.sections, rd.count, osChunk);
                if (stereo)
                    v.right.recon.setTarget(rd.sections, rd.count, osChunk);

                // Filter: the setting glides with a 1.5 ms lag, its coefficients linearly across the tick.
                const double keyOct = (v.currentPitch - 60.0) / 12.0;
                const double scaleLog = vp.zKeytrack * keyOct + 5.0 * vp.zEnvAmt * v.fltEnv.level() +
                                        vp.velToFilt * (v.playedVelocity - 0.5) * 3.0;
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
                v.left.zplane.setTarget(zd.sections.data(), zd.count, osChunk);
                if (stereo)
                    v.right.zplane.setTarget(zd.sections.data(), zd.count, osChunk);
            }

            if (pos + chunk >= numSamples) {
                for (std::size_t pi = 0; pi < kParamCount; ++pi)
                    modParams.values[pi] =
                        static_cast<float>(Matrix::moved(params, lastSums, static_cast<ParamId>(pi)));
                if (leadVoice >= 0) {
                    const auto& lv = voices[static_cast<std::size_t>(leadVoice)];
                    telemetry.zScale = static_cast<float>(std::exp2(std::clamp(lv.zScaleLog, -8.0, 8.0)));
                } else {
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

            const double voiceTrim = (lastVoiceMode == VoiceMode::poly) ? 0.42 : 0.55;
            for (int n = 0; n < chunk; ++n) {
                std::array<float, 4> osBufL{};
                std::array<float, 4> osBufR{};

                std::array<double, kMaxVoices> vAmp{};
                std::array<double, kMaxVoices> vHz{};
                std::array<double, kMaxVoices> vPerSecond{};
                std::array<double, kMaxVoices> vTickInc{};
                std::array<double, kMaxVoices> vClockHz{};
                std::array<double, kMaxVoices> vLevels{};
                int activeNow = 0;
                for (int vi = 0; vi < kMaxVoices; ++vi) {
                    auto& v = voices[static_cast<std::size_t>(vi)];
                    if (!v.active)
                        continue;
                    const auto& env = voiceChunk[static_cast<std::size_t>(vi)];
                    const double ae = v.ampEnv.tick(env.amp.rates, env.amp.sus);
                    const double fe = v.fltEnv.tick(env.flt.rates, env.flt.sus);
                    if (!v.ampEnv.active() && !v.restartPending) {
                        v.active = false;
                        continue;
                    }
                    if (v.restartPending) {
                        v.gate = std::max(0.0, v.gate - declickStep);
                    } else if (v.oneShotDone || v.choked) {
                        v.gate -= v.oneShotDone ? oneShotStep : chokeStep;
                        if (v.gate <= 0.0) {
                            v.gate = 0.0;
                            v.active = false;
                            continue;
                        }
                    }
                    ++activeNow;
                    v.currentPitch += (v.targetPitch - v.currentPitch) * glideCoef;
                    if (!v.restartPending)
                        v.playedVelocity += velocityCoef * (v.velocity - v.playedVelocity);
                    const auto& vp = voiceChunk[static_cast<std::size_t>(vi)];
                    const auto& run = runs[static_cast<std::size_t>(vi)];
                    const double memberBendSt =
                        (v.memberChannel > 1) ? static_cast<double>(chBendSt[static_cast<std::size_t>(v.memberChannel)])
                                              : 0.0;
                    const double driftSt = kPitchDrift * vp.drift * v.driftA;
                    const double offsetSt = (v.currentPitch - v.targetPitch) + octShiftSt + vp.tune + vp.fine * 0.01 +
                                            masterBendSt + memberBendSt + driftSt;
                    const double hz = tuning.noteToHz(v.midiNote, offsetSt);
                    vHz[static_cast<std::size_t>(vi)] = hz;

                    if (!v.sm.init) {
                        v.sm.scanFrame = run.startEff * static_cast<double>(kScanFrames - 1);
                        v.sm.clockLog = std::log2(vp.clockHz);
                        v.sm.bits = vp.bits;
                        v.sm.sub = vp.sub;
                        v.sm.speed = run.speed;
                        v.sm.init = true;
                    } else {
                        const double frameTarget = run.startEff * static_cast<double>(kScanFrames - 1);
                        v.sm.scanFrame += paramAlpha * (frameTarget - v.sm.scanFrame);
                        v.sm.clockLog += paramAlpha * (std::log2(vp.clockHz) - v.sm.clockLog);
                        v.sm.bits += paramAlpha * (vp.bits - v.sm.bits);
                        v.sm.sub += paramAlpha * (vp.sub - v.sm.sub);
                        v.sm.speed += paramAlpha * (run.speed - v.sm.speed);
                    }
                    if (stepped)
                        v.sm.scanFrame = std::round(run.startEff * static_cast<double>(kScanFrames - 1));
                    // A hit plays to its end whatever its key does, so one that cannot get there (time held by
                    // Freeze or Speed at 0, a scan table's frame read round and round, or nothing to read) ends when
                    // its key is up.
                    const bool stalled =
                        run.mipData == nullptr || run.scanMode || run.frozen || v.sm.speed < kStalledSpeed;
                    if (v.hit && stalled && !v.held && !v.sustained && !v.ampEnv.releasing())
                        releaseVoice(v);
                    const double clockHz = std::exp2(v.sm.clockLog) * (1.0 + kClockDrift * vp.drift * v.driftB);
                    vTickInc[static_cast<std::size_t>(vi)] = clockHz / osSr;
                    vClockHz[static_cast<std::size_t>(vi)] = clockHz;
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
                        if (freeze && !v.stereo && !run.scanMode && !loopSynth && run.time == TimeMode::varispeed)
                            perSecond = s.rate * hz / std::max(1.0, s.rootHz);
                        if (!v.stereo && run.time == TimeMode::varispeed)
                            perSecond *= v.sm.speed;
                        vPerSecond[static_cast<std::size_t>(vi)] = perSecond / clockHz;
                    }

                    const double velGain = (1.0 - vp.velToAmp) + vp.velToAmp * v.playedVelocity;
                    vAmp[static_cast<std::size_t>(vi)] = ae * velGain * v.gate;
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
                            double x = 0.0, xr = 0.0;
                            if (run.src != nullptr && run.mipData != nullptr && !v.oneShotDone) {
                                const double tickInc = vTickInc[static_cast<std::size_t>(vi)];
                                const double bits = vLevels[static_cast<std::size_t>(vi)];
                                const double step = vPerSecond[static_cast<std::size_t>(vi)];
                                const bool loopSynth = playMode == PlayMode::loopSynth ||
                                                       (playMode == PlayMode::wavescan && !run.scanMode);
                                v.dacPhase += tickInc;
                                double corrNow = 0.0, corrRight = 0.0;
                                // Up to six ticks a sample at 48 kHz on an 8 kHz host: the loop takes every one.
                                const int maxTicks = 2 + static_cast<int>(tickInc);
                                int guard = 0;
                                while (v.dacPhase >= 1.0 && guard++ < maxTicks) {
                                    v.dacPhase -= 1.0;
                                    const double t = std::min(v.dacPhase / std::max(tickInc, 1.0e-9), 0.999999);
                                    const auto index = static_cast<std::size_t>(vi);
                                    if (v.stereo) {
                                        if (v.oneShotDone)
                                            break;
                                        // How many more ticks, including this one, fit before the next control
                                        // change? Round down if the last falls within a rounding error of the end.
                                        const double remaining =
                                            run.steady
                                                ? 1.0 + v.dacPhase + ((chunk - n) * os - sub - 1) * tickInc - 1.0e-8
                                                : 1.0;
                                        const auto raw =
                                            engineRead(v, cells[index], run, vClockHz[index], step, remaining);
                                        v.left.quantize(raw[0], bits, run.muLaw, t, corrNow);
                                        v.right.quantize(raw[1], bits, run.muLaw, t, corrRight);
                                    } else {
                                        const double raw =
                                            run.time == TimeMode::varispeed
                                                ? tickRead(v, run, step, loopSynth)
                                                : timeRead(v, run, v.sm.speed, step, vClockHz[index], loopSynth);
                                        v.left.quantize(raw, bits, run.muLaw, t, corrNow);
                                    }
                                }
                                double zoh = 0.0, smooth = 0.0;
                                if (v.stereo)
                                    xr = v.right.convert(corrRight, run.pre, run.preampBiasOut, zoh, smooth);
                                x = v.left.convert(corrNow, run.pre, run.preampBiasOut, zoh, smooth);
                                if (vi == leadVoice) {
                                    dacStepRing[static_cast<std::size_t>(dacWrite)] = static_cast<float>(zoh);
                                    dacSmoothRing[static_cast<std::size_t>(dacWrite)] = static_cast<float>(smooth);
                                    dacWrite = (dacWrite + 1) % kTelemetryDacPts;
                                }
                            }
                            double y = v.left.filter(x, run.drive);
                            double yr = v.stereo ? v.right.filter(xr, run.drive) : y;
                            if (v.sm.sub > 1.0e-4) {
                                v.subPhase += vHz[static_cast<std::size_t>(vi)] * run.subRatio / osSr;
                                v.subPhase -= std::floor(v.subPhase);
                                const double subSignal = std::sin(kTwoPi * v.subPhase) * v.sm.sub * 0.7;
                                y += subSignal;
                                yr += subSignal;
                            }
                            const double g = vAmp[static_cast<std::size_t>(vi)] * voiceTrim;
                            mixL += y * g * run.panL;
                            mixR += yr * g * run.panR;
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
            tv.ampEnv = static_cast<float>(v.ampEnv.level());
            const SampleData* s = sourceAt(v.srcIndex);
            const double len = s ? static_cast<double>(std::max(1, s->length)) : 1.0;
            const bool scanTable = s && s->scan() && playMode == PlayMode::wavescan;
            if (scanTable) {
                const double framePos = v.sm.scanFrame / static_cast<double>(kScanFrames);
                tv.playhead = static_cast<float>(framePos + v.scanPhase / static_cast<double>(kScanFrames));
                tv.windowStart = static_cast<float>(framePos);
                tv.windowEnd = static_cast<float>(framePos + 1.0 / static_cast<double>(kScanFrames));
            } else {
                const auto& cell = cells[static_cast<std::size_t>(i)];
                const double head = v.stereo && !cell.starting ? cell.position : v.pos;
                tv.playhead = static_cast<float>(std::clamp(head / len, 0.0, 1.0));
                tv.windowStart = static_cast<float>(std::clamp(v.winA / len, 0.0, 1.0));
                tv.windowEnd = static_cast<float>(std::clamp(v.winB / len, 0.0, 1.0));
            }
            tv.frame = static_cast<float>(v.sm.scanFrame / static_cast<double>(kScanFrames - 1));
            tv.slice = playMode == PlayMode::slice ? v.slice : -1;
            tv.source = v.srcIndex;
            if (v.active)
                ++activeCount;
        }
        // The newest voice: the slice it plays and its grains, where each reads and how loud.
        telemetry.leadSlice = -1;
        telemetry.leadEngine = SampleEngine::classic;
        telemetry.leadPitch = 1.0;
        telemetry.leadRate = sampleRate;
        telemetry.leadReverse = telemetry.leadLoop = telemetry.leadPingPong = false;
        telemetry.grainCount = 0;
        for (int g = 0; g < stretch::kGrainSlots; ++g) {
            telemetry.grainAt[static_cast<std::size_t>(g)] = -1.0f;
            telemetry.grainLevel[static_cast<std::size_t>(g)] = 0.0f;
        }
        telemetryLead = -1;
        std::uint64_t newest = 0;
        for (int i = 0; i < kMaxVoices; ++i) {
            const auto& v = voices[static_cast<std::size_t>(i)];
            if (v.active && !v.choked && v.age >= newest) {
                newest = v.age;
                telemetryLead = i;
            }
        }
        telemetry.leadVoice = telemetryLead;
        telemetry.bpm = static_cast<float>(bpm);
        if (telemetryLead >= 0) {
            const auto& v = voices[static_cast<std::size_t>(telemetryLead)];
            telemetry.leadSlice = playMode == PlayMode::slice ? v.slice : -1;
            const SampleData* s = sourceAt(v.srcIndex);
            const double len = s ? static_cast<double>(std::max(1, s->length)) : 1.0;
            if (v.stereo && s != nullptr)
                cells[static_cast<std::size_t>(telemetryLead)].report(v.engine, len, telemetry, modParams);
            for (int g = 0; g < stretch::kGrainSlots; ++g) {
                const auto& gr = v.grains[static_cast<std::size_t>(g)];
                if (!gr.active)
                    continue;
                telemetry.grainAt[static_cast<std::size_t>(g)] = static_cast<float>(std::clamp(gr.pos / len, 0.0, 1.0));
                telemetry.grainLevel[static_cast<std::size_t>(g)] = static_cast<float>(
                    stretch::window(gr.age, gr.len, gr.in, gr.out) * gr.cut * (gr.tail ? v.tailGain : 1.0));
            }
        }
        telemetry.activeVoices = activeCount;
        telemetry.active = (activeCount > 0) || (blockPeakL > 1.0e-4f) || (blockPeakR > 1.0e-4f);
        telemetry.sampleRate = static_cast<float>(sampleRate);
        telemetry.filterRate = static_cast<float>(osSr);
        telemetry.oversampling = activeOs;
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
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }

void Engine::setNonRealtime(bool offline) noexcept HBA_NONBLOCKING { impl_->offline = offline; }

void Engine::setOversamplingOverride(int factor) noexcept HBA_NONBLOCKING {
    impl_->osOverride.store(factor, std::memory_order_relaxed);
}

int Engine::latencyForOversampling(int factor) noexcept HBA_NONBLOCKING {
    // The decimator's measured delay rounded: 1.77 samples at 2x and 2.35 at 4x.
    return factor >= 2 ? 2 : 0;
}

void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->modCurves = curves; }
void Engine::setTuning(const hba::dsp::TuningTable& table) noexcept HBA_NONBLOCKING { impl_->tuning = table; }
const hba::dsp::TuningTable& Engine::tuning() const noexcept HBA_NONBLOCKING { return impl_->tuning; }
void Engine::setNoteParams(const Params& params) noexcept HBA_NONBLOCKING { impl_->syncNoteParams(params); }

void Engine::setUserSample(std::shared_ptr<const SampleData> data, std::uint32_t generation) noexcept {
    impl_->importSeconds.store(data != nullptr ? secondsOf(*data) : SourceSeconds{}, std::memory_order_relaxed);
    auto& writer = impl_->imports;
    writer.writable() = {std::move(data), generation};
    writer.publish();
    // Only the producer releases a source, including the previous unread publication.
    writer.writable().data.reset();
}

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

void Engine::allNotesOff(int member) noexcept HBA_NONBLOCKING { impl_->releaseAllNotes(true, member); }
void Engine::setSustain(bool down, int member) noexcept HBA_NONBLOCKING { impl_->applySustain(down, member); }

void Engine::setMemberBendRange(float semitones) noexcept HBA_NONBLOCKING {
    impl_->memberBendRangeSt = std::clamp(semitones, 1.0f, 96.0f);
}

void Engine::setChannelPitchBend(int channel, float semitones) noexcept HBA_NONBLOCKING {
    impl_->chBendSt[static_cast<std::size_t>(std::clamp(channel, 1, 16))] = std::clamp(semitones, -96.0f, 96.0f);
}

void Engine::setChannelPressure(int channel, float norm01) noexcept HBA_NONBLOCKING {
    impl_->chPress[static_cast<std::size_t>(std::clamp(channel, 1, 16))] = std::clamp(norm01, 0.0f, 1.0f);
}

void Engine::setChannelSlide(int channel, float normMinus1To1) noexcept HBA_NONBLOCKING {
    impl_->chSlide[static_cast<std::size_t>(std::clamp(channel, 1, 16))] = std::clamp(normMinus1To1, -1.0f, 1.0f);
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
    // release or raise the delay's feedback after the host has asked.
    const auto [low, high] = Matrix::ends(params, routes);
    const auto most = [&](ParamId id) noexcept {
        return std::max(static_cast<double>(low[id]), static_cast<double>(high[id]));
    };
    const double relSec = std::clamp(most(ParamId::ampRelease), 10.0, 10000.0) * 0.001;
    double tail = 0.0;
    if (most(ParamId::delayMix) > 0.01) {
        const double fb = std::clamp(most(ParamId::delayFeedback), 0.0, 0.95);
        const double bpm = impl_->lastBpm.load(std::memory_order_relaxed);
        const double delaySec =
            kDelayDivQuarters[static_cast<std::size_t>(std::clamp(params.choice(ParamId::delayDiv), 0, 8))] *
            (60.0 / bpm);
        const double repeats = fb > 0.0 ? 1.0 + std::ceil(-3.0 / std::log10(fb)) : 1.0;
        tail = std::max(tail, delaySec * repeats);
    }
    if (most(ParamId::roomMix) > 0.01)
        tail = std::max(tail, ShimmerRoom::decaySeconds(most(ParamId::roomSize)) * (1.0 + most(ParamId::roomShimmer)));
    return relSec + impl_->hitSeconds(params, low, high) + tail + 0.05;
}

const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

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
