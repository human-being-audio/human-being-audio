// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cn/engine.h"

#include "audition.h"
#include "cn/dsp_law.h"
#include "finger_field.h"
#include "mover.h"

#include <hba/core/test_signals.h>
#include <hba/dsp/control.h>
#include <hba/dsp/denormals.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/note_stack.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/stft.h>
#include <hba/dsp/tilt.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>

namespace cn {

namespace {
using Stft = hba::dsp::StereoStft<law::kMaxFft>;

// dbToGain of the last level it was asked for. The played levels change once a control tick, and are read every
// sample: the gain is made again only for a level it was not just made for, bit for bit.
class GainOf {
  public:
    double of(double db) noexcept HBA_NONBLOCKING {
        const auto bits = std::bit_cast<std::uint64_t>(db);
        if (!made_ || bits != db_) {
            gain_ = hba::dsp::dbToGain(db);
            db_ = bits;
            made_ = true;
        }
        return gain_;
    }

  private:
    double gain_ = 1.0;
    std::uint64_t db_ = 0;
    bool made_ = false;
};

constexpr double kSmoothSeconds = 0.02;
constexpr double kEchoGlideSeconds = 0.08;
constexpr double kEnvAttackSeconds = 0.005;
constexpr double kEnvReleaseSeconds = 0.25;
// Notes let go within this long of each other are one chord let go: it stays the target whole.
constexpr double kChordReleaseSeconds = 0.1;
// The echo loop is quiet below this, and its STFT can rest.
constexpr float kQuiet = 1.0e-7f;

double finiteOr(double v, double fallback) noexcept HBA_NONBLOCKING { return std::isfinite(v) ? v : fallback; }

// Unity up to full scale, then a smooth knee toward 2: only a loop pushed past full scale ever reaches it.
float loopSafe(float x) noexcept HBA_NONBLOCKING {
    const float a = std::abs(x);
    if (!(a <= 1.0f))
        return std::isfinite(x) ? std::copysign(1.0f + std::tanh(a - 1.0f), x) : 0.0f;
    return x;
}

// The echo's tone for one pass at `hz`: a straight line in log frequency from 100 Hz to 10 kHz whose ends are
// `tiltDb` apart, the louder end at unity, so no pass ever gains.
float echoTiltGain(double hz, double tiltDb) noexcept HBA_NONBLOCKING {
    return static_cast<float>(hba::dsp::dbToGain(law::echoTiltDb(hz, tiltDb)));
}
} // namespace

struct Engine::Impl {
    double sr = 48000.0;
    double dt = 1.0 / 48000.0;
    int n = 2048;
    int hop = 512;
    int bins = 1025;
    double binHz = 48000.0 / 2048.0;
    double lastBpm = 172.0;

    Stft main;
    Stft echo;
    detail::PartialMover mover;
    detail::PartialMover echoMover;
    detail::ToneListener listener;
    detail::AuditionSynth audition;
    law::Tones tones;
    detail::FingerField field;
    law::Tones fingerTones;
    bool expressive = false;
    law::Tones scTones;
    std::vector<float> echoTiltTable;
    double echoTiltDb = std::numeric_limits<double>::quiet_NaN();
    double echoTiltWanted = 0.0;
    std::array<std::pair<int, int>, kSpectrumBins> bands{};
    std::vector<float> specPower; // spectrum()'s per-bin stereo power (L^2 + R^2)

    struct TonesKey {
        int target = -1;
        int root = -1;
        int notes = -1;
        int octave = -1;
        std::uint16_t custom = 0;
        std::uint32_t oddBits = 0;
        std::uint16_t heldClasses = 0;
        int heldLowest = -1;
        std::uint64_t bendBits = 0;
        bool guard = false;
        std::uint32_t guardHzBits = 0;
        bool operator==(const TonesKey&) const = default;
    };
    TonesKey tonesKey_{};
    bool tonesCached_ = false;

    // The echo loop: what goes round is written here and read back an echo's time, less the STFT's latency, later.
    std::vector<float> loopL, loopR;
    int loopSize = 1;
    int loopWrite = 0;
    double echoDelay = 1.0;
    double echoDelayTarget = 1.0;
    int quietSamples = 0;

    std::vector<float> dryL, dryR;
    int dryPos = 0;

    hba::dsp::TiltCoefs tiltCoefs{}, tiltTarget{};
    hba::dsp::TiltState tiltL, tiltR;
    double tiltDb = std::numeric_limits<double>::quiet_NaN();
    hba::dsp::Limiter limiter;

    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    ModConfigs modCfg{};
    hba::dsp::LaneClock tickClock{};
    hba::core::ModPlayback<Motion> modPlayback{};
    ModSourceValues sources{};
    Matrix::Sends sends{};
    Params played = Params::defaults();
    // The same matrix with Env as the sound comes in: the main frame moves what comes in, a window before it is
    // heard, so its destinations follow an attack from the frame that holds it. Everything after it (the echo, the
    // mix, the output) hears Env as the sound is heard.
    Params frame = Params::defaults();
    int controlCountdown = 0;
    double freeSeconds = 0.0;
    double freePpq = 0.0;
    double noteAgeSeconds = 0.0;
    double noteAgeQuarters = 0.0;
    double releaseNotePpq = -1.0;
    std::uint32_t noteSeed = 1u;
    double auditionBeat = 0.0;

    std::array<int, 128> presses{}; // how many times each key is down: a pitch can be held on two channels
    int keysDown = 0;
    // The notes keys and fingers struck, in one order. One let go stays until followHeld() finds it on top.
    hba::dsp::NoteStack strikes;
    std::uint16_t latchClasses = 0;
    int latchLowest = -1;
    double releaseWait = -1.0;   // seconds since a note was let go while others stay down; -1 while none is
    std::uint32_t targetSet = 0; // the target as its own settings make it (targetSetOf), last control block
    int lastNote = 60;
    bool noteGate = false;
    double bend = 0.0;
    double wheel = 0.0;
    double aftertouch = 0.0;

    bool primed = false;
    double smMix = 1.0, smOut = 1.0, smWidth = 1.0, smSend = 0.0, smFeedback = 0.0, smPing = 0.0, smCeiling = 1.0;
    GainOf outGain, ceilingGain;
    double smDuck = 1.0;
    double env = 0.0;
    double envIn = 0.0;
    double smoothCoef = 1.0;
    double echoGlideCoef = 1.0;
    double attackCoef = 1.0;
    double releaseCoef = 1.0;

    TelemetrySnapshot telemetry{};

    void prepare(double sampleRate) {
        sr = std::isfinite(sampleRate) && sampleRate > 1000.0 ? sampleRate : 48000.0;
        dt = 1.0 / sr;
        n = law::fftSizeFor(sr);
        hop = n / 4;
        bins = n / 2 + 1;
        binHz = sr / n;
        main.prepare(n);
        echo.prepare(n);
        mover.prepare(n, sr);
        echoMover.prepare(n, sr);
        listener.prepare(n, sr);
        audition.prepare(sr);
        echoTiltTable.assign(static_cast<std::size_t>(bins), 1.0f);
        specPower.assign(static_cast<std::size_t>(bins), 0.0f);
        tonesCached_ = false;
        echoTiltDb = std::numeric_limits<double>::quiet_NaN();
        echoTiltWanted = 0.0;
        tiltDb = std::numeric_limits<double>::quiet_NaN();
        loopSize = static_cast<int>(std::ceil(kMaxEchoSeconds * sr)) + 4;
        loopL.assign(static_cast<std::size_t>(loopSize), 0.0f);
        loopR.assign(static_cast<std::size_t>(loopSize), 0.0f);
        dryL.assign(static_cast<std::size_t>(n), 0.0f);
        dryR.assign(static_cast<std::size_t>(n), 0.0f);
        limiter.prepare(sr);
        smoothCoef = hba::dsp::onePoleCoef(kSmoothSeconds, dt);
        echoGlideCoef = hba::dsp::onePoleCoef(kEchoGlideSeconds, dt);
        attackCoef = hba::dsp::onePoleCoef(kEnvAttackSeconds, dt);
        releaseCoef = hba::dsp::onePoleCoef(kEnvReleaseSeconds, dt);

        const double lo = std::log2(static_cast<double>(kPictureLowHz));
        const double hi = std::log2(static_cast<double>(kPictureHighHz));
        for (int b = 0; b < kSpectrumBins; ++b) {
            const double f0 = std::exp2(lo + (hi - lo) * b / kSpectrumBins);
            const double f1 = std::exp2(lo + (hi - lo) * (b + 1) / kSpectrumBins);
            const int k0 = std::clamp(static_cast<int>(std::lround(f0 / binHz)), 1, bins - 2);
            const int k1 = std::clamp(static_cast<int>(std::lround(f1 / binHz)), k0, bins - 2);
            bands[static_cast<std::size_t>(b)] = {k0, k1};
        }
        reset();
    }

    // What is buffered: the analysis, the echo, the delayed dry and the limiter. The notes held stay held.
    void clearAudio() noexcept HBA_NONBLOCKING {
        main.reset();
        echo.reset();
        mover.reset();
        echoMover.reset();
        listener.reset();
        audition.reset();
        for (auto& x : loopL)
            x = 0.0f;
        for (auto& x : loopR)
            x = 0.0f;
        for (auto& x : dryL)
            x = 0.0f;
        for (auto& x : dryR)
            x = 0.0f;
        loopWrite = 0;
        dryPos = 0;
        quietSamples = std::numeric_limits<int>::max() / 2;
        tiltL.reset();
        tiltR.reset();
        limiter.reset();
        tones.count = 0;
        expressive = false;
        scTones.count = 0;
        tonesCached_ = false;
        primed = false;
        env = 0.0;
        envIn = 0.0;
    }

    void reset() noexcept HBA_NONBLOCKING {
        clearAudio();
        controlCountdown = 0;
        freeSeconds = 0.0;
        modPlayback = {};
        freePpq = 0.0;
        noteAgeSeconds = 0.0;
        noteAgeQuarters = 0.0;
        releaseNotePpq = -1.0;
        noteSeed = 1u;
        auditionBeat = 0.0;
        presses = {};
        keysDown = 0;
        strikes.clear();
        field = {};
        bend = wheel = aftertouch = 0.0;
        latchClasses = 0;
        latchLowest = -1;
        releaseWait = -1.0;
        targetSet = 0;
        noteGate = false;
        for (auto& x : sends)
            x = 0.0;
        for (auto& x : sources)
            x = 0.0;
        telemetry = TelemetrySnapshot{};
        telemetry.sampleRate = static_cast<float>(sr);
        telemetry.fftSize = n;
    }

    int latency() const noexcept HBA_NONBLOCKING { return n + limiter.latency(); }

    // The chord MIDI Notes kept is let go, unless a key is still down.
    void letGo() noexcept HBA_NONBLOCKING {
        if (keysDown > 0)
            return;
        latchClasses = 0;
        latchLowest = -1;
        releaseWait = -1.0;
    }

    // The target is the notes still held.
    void latchHeld() noexcept HBA_NONBLOCKING {
        latchClasses = 0;
        latchLowest = 128;
        for (int k = 0; k < 128; ++k)
            if (presses[static_cast<std::size_t>(k)] > 0) {
                latchClasses = static_cast<std::uint16_t>(latchClasses | (1u << static_cast<unsigned>(k % 12)));
                latchLowest = std::min(latchLowest, k);
            }
        releaseWait = -1.0;
    }

    // Key is the last note struck of those still held, by a key or a finger. Once all are let go it stays.
    void followHeld() noexcept HBA_NONBLOCKING {
        while (!strikes.empty()) {
            const int note = strikes.top();
            if (presses[static_cast<std::size_t>(note)] > 0 || field.holds(note)) {
                lastNote = note;
                return;
            }
            strikes.remove(note);
        }
    }

    bool followsNotes() const noexcept HBA_NONBLOCKING { return played.flag(ParamId::follow) && latchLowest >= 0; }
    law::Held fallback() const noexcept HBA_NONBLOCKING {
        return followsNotes() ? law::Held{latchClasses, latchLowest} : law::Held{};
    }

    law::Held heldTarget() const noexcept HBA_NONBLOCKING {
        return expressive && field.held.lowest >= 0 ? field.held : fallback();
    }

    // The target's tones for this frame.
    void buildTones(const Stft::FrameBuffers& fb) noexcept HBA_NONBLOCKING {
        const double top = std::min(0.46 * sr, 20000.0);
        const auto target = static_cast<Target>(frame.choice(ParamId::target));
        if (target == Target::sidechain) {
            tonesCached_ = false;
            if (fb.hasSidechain)
                listener.listen(fb.scReL, fb.scImL, fb.scReR, fb.scImR, frame[ParamId::focus], scTones);
            else
                scTones.count = 0;
            const auto bendRatio = static_cast<float>(std::exp2(bend / 12.0));
            tones.count = 0;
            for (int i = 0; i < scTones.count; ++i)
                tones.add(scTones.tone[static_cast<std::size_t>(i)].hz * bendRatio,
                          scTones.tone[static_cast<std::size_t>(i)].weight);
            if (frame.flag(ParamId::guard))
                law::keepAboveGuard(tones, static_cast<double>(frame[ParamId::guardHz]), sr);
            return;
        }
        const law::Held heldNow = heldTarget();
        const TonesKey key{
            frame.choice(ParamId::target),
            frame.choice(ParamId::root),
            frame.choice(ParamId::notes),
            frame.choice(ParamId::octave),
            law::customSet(frame[ParamId::customNotes]),
            std::bit_cast<std::uint32_t>(frame[ParamId::odd]),
            heldNow.classes,
            heldNow.lowest,
            std::bit_cast<std::uint64_t>(bend),
            frame.flag(ParamId::guard),
            std::bit_cast<std::uint32_t>(frame[ParamId::guardHz]),
        };
        if (tonesCached_ && key == tonesKey_)
            return;
        law::targetTones(frame, heldNow, bend, top, tones);
        if (key.guard)
            law::keepAboveGuard(tones, static_cast<double>(frame[ParamId::guardHz]), sr);
        tonesKey_ = key;
        tonesCached_ = true;
    }

    int guardBin(const Params& q) const noexcept HBA_NONBLOCKING {
        if (!q.flag(ParamId::guard))
            return 0;
        return law::guardSplitBin(static_cast<double>(q[ParamId::guardHz]), sr);
    }

    void spectrum(const Stft::FrameBuffers& fb, std::array<float, kSpectrumBins>& out) noexcept HBA_NONBLOCKING {
        // A full-scale sine's peak bin under a Hann window of n points holds n/4. A sine between bins reads up to
        // 1.4 dB less there, so a band whose loudest bin is a peak reads the sine that makes it: the offset from the
        // ratio of the two largest bins, and the level the Hann kernel loses at that offset put back.
        const double scale = 20.0 * std::log10(4.0 / n);
        // Compute each bin's power once and compare power directly (sqrt(0.5 * double(p)) is strictly monotone on
        // non-negative float), taking sqrt only on each band's peak and its two neighbours.
        const int lowest = std::max(bands.front().first - 1, 0);
        const int highest = std::min(bands.back().second + 1, bins - 1);
        const float* __restrict reL = fb.reL;
        const float* __restrict imL = fb.imL;
        const float* __restrict reR = fb.reR;
        const float* __restrict imR = fb.imR;
        float* __restrict pw = specPower.data();
        for (int k = lowest; k <= highest; ++k)
            pw[k] = reL[k] * reL[k] + imL[k] * imL[k] + reR[k] * reR[k] + imR[k] * imR[k];
        const auto magnitude = [pw](int k) { return std::sqrt(0.5 * static_cast<double>(pw[k])); };
        for (std::size_t b = 0; b < out.size(); ++b) {
            int top = bands[b].first;
            float topP = pw[top];
            for (int k = bands[b].first + 1; k <= bands[b].second; ++k) {
                const float p = pw[k];
                const bool louder = p > topP;
                topP = louder ? p : topP;
                top = louder ? k : top;
            }
            double a = magnitude(top);
            if (top > 1 && top < bins - 2) {
                const double lo = magnitude(top - 1);
                const double hi = magnitude(top + 1);
                const double beside = std::max(lo, hi);
                if (lo <= a && hi <= a && a > 0.0) {
                    const double delta = std::clamp((2.0 * beside - a) / (a + beside), 0.0, 0.5);
                    if (delta > 1.0e-6)
                        a *= hba::dsp::kPi * delta * (1.0 - delta * delta) / std::sin(hba::dsp::kPi * delta);
                }
            }
            out[b] = static_cast<float>(20.0 * std::log10(a + 1.0e-30) + scale);
        }
    }

    // Finger motion changes every hop. Leave the ordinary target intact so the last lift can return to it.
    const law::Tones& playedTones() const noexcept HBA_NONBLOCKING { return expressive ? fingerTones : tones; }

    void mainFrame(Stft::FrameBuffers& fb) noexcept HBA_NONBLOCKING {
        spectrum(fb, telemetry.spectrumIn);
        const double strength = field.advance(hop / sr);
        expressive = frame.flag(ParamId::follow) && strength > 0 &&
                     static_cast<Target>(frame.choice(ParamId::target)) != Target::sidechain;
        if (expressive) {
            field.build(frame, fallback(), bend, std::min(0.46 * sr, 20000.0), strength, fingerTones);
            if (frame.flag(ParamId::guard))
                law::keepAboveGuard(fingerTones, static_cast<double>(frame[ParamId::guardHz]), sr);
        } else {
            buildTones(fb);
        }
        detail::MoveSettings s;
        s.tones = &playedTones();
        s.expressive = expressive;
        s.morph = frame[ParamId::morph];
        s.glideSec = static_cast<double>(frame[ParamId::glide]) * 0.001;
        s.reach = frame[ParamId::reach];
        s.focus = frame[ParamId::focus];
        s.shiftSt = frame[ParamId::shift];
        s.stretch = frame[ParamId::stretch];
        s.pivotHz = law::pivotHz(frame, heldTarget());
        s.formant = frame[ParamId::formant];
        s.detuneCents = frame[ParamId::detune];
        s.texture = frame[ParamId::texture];
        s.stack = frame[ParamId::stack];
        s.voicing = frame.choice(ParamId::voicing);
        s.stackOctaves = frame.choice(ParamId::stackRegister) - 1;
        s.spread = frame[ParamId::spread];
        s.bloomSec = static_cast<double>(frame[ParamId::bloom]) * 0.001;
        s.strumSec = static_cast<double>(frame[ParamId::strum]) * 0.001;
        s.driftCents = frame[ParamId::drift];
        s.shadeDb = frame[ParamId::shade];
        s.hold = frame.flag(ParamId::hold);
        s.guardBin = guardBin(frame);
        s.belowGuard = 1.0f;
        mover.process(fb.reL, fb.imL, fb.reR, fb.imR, s);
        spectrum(fb, telemetry.spectrumOut);
    }

    void echoFrame(Stft::FrameBuffers& fb) noexcept HBA_NONBLOCKING {
        const double resolve = std::clamp(static_cast<double>(played[ParamId::resolve]), 0.0, 1.0);
        detail::MoveSettings s;
        s.tones = &playedTones();
        s.morph = resolve;
        s.glideSec = 0.0;
        s.reach = played[ParamId::reach];
        s.focus = played[ParamId::focus];
        s.shiftSt = played[ParamId::climb];
        s.pivotHz = law::pivotHz(played, heldTarget());
        // As the repeats resolve, what is not a partial falls away faster than the partials.
        s.texture = 1.0 - 0.8 * resolve;
        s.guardBin = guardBin(played);
        s.belowGuard = 0.0f;
        // The table touches every bin, so it is rebuilt where it is read: once an echo frame, at most.
        if (echoTiltWanted != echoTiltDb) {
            echoTiltDb = echoTiltWanted;
            for (int k = 0; k < bins; ++k)
                echoTiltTable[static_cast<std::size_t>(k)] = echoTiltGain(k * binHz, echoTiltDb);
        }
        s.binGain = echoTiltTable.data();
        echoMover.process(fb.reL, fb.imL, fb.reR, fb.imR, s);
    }

    // The target as its own settings make it, one number that changes whenever one of them does.
    static std::uint32_t targetSetOf(const Params& p) noexcept HBA_NONBLOCKING {
        const auto choice = [&p](ParamId id) { return static_cast<std::uint32_t>(std::max(p.choice(id), 0)); };
        return ((((choice(ParamId::target) * 12u + choice(ParamId::root)) * 32u + choice(ParamId::notes)) * 8u +
                 choice(ParamId::octave)) *
                    4096u +
                law::customSet(p[ParamId::customNotes])) +
               1u;
    }

    void updateControl(const Params& base) noexcept HBA_NONBLOCKING {
        // Setting the target by hand (on the Field, its keys, a chooser, the host) lets go of the chord MIDI Notes
        // kept: what the player sets is what plays, until the next note. Keys still down keep theirs.
        if (const std::uint32_t set = targetSetOf(base); set != targetSet) {
            if (targetSet != 0)
                letGo();
            targetSet = set;
        }
        tickClock.freeSec = freeSeconds;
        tickClock.noteSec = noteAgeSeconds;
        tickClock.hostPpq = freePpq;
        tickClock.notePpq = noteAgeQuarters;
        tickClock.releasePpq = noteGate ? -1.0 : releaseNotePpq;
        tickClock.seed = noteSeed;

        sources[static_cast<std::size_t>(ModSource::off)] = 0.0;
        sources[static_cast<std::size_t>(ModSource::env)] = std::clamp(2.0 * env, 0.0, 1.0);
        sources[static_cast<std::size_t>(ModSource::key)] =
            std::clamp((lastNote - kKeyRootMidi) / kKeySpanSemitones, -1.0, 1.0);
        sources[static_cast<std::size_t>(ModSource::bend)] = std::clamp(bend / 2.0, -1.0, 1.0);
        sources[static_cast<std::size_t>(ModSource::wheel)] = wheel;
        sources[static_cast<std::size_t>(ModSource::pressure)] = aftertouch;
        for (int k = 0; k < kMacroCount; ++k)
            sources[static_cast<std::size_t>(macroSource(k))] = static_cast<double>(base[macroParam(k)]);

        double motion = 1.0;
        modCfg = runModulators(base, routes, curves, tickClock, sources, motion, modPlayback);
        played = playedParams(base, modSums(routes, sources, sends));
        ModSourceValues comingIn = sources;
        comingIn[static_cast<std::size_t>(ModSource::env)] = std::clamp(2.0 * envIn, 0.0, 1.0);
        frame = playedParams(base, modSums(routes, comingIn));
        for (int m = 0; m < kModCount; ++m) {
            const ParamId speed = modParam(m, ModField::speed);
            played[speed] = static_cast<float>(hba::dsp::laneSpeedStep(static_cast<double>(played[speed])));
        }

        // Tilt's coefficients glide sample by sample toward these (a step in them would click), and its filter runs
        // at every setting, 0 dB included, so its state is never stale when it moves off 0.
        const double tilt = std::clamp(finiteOr(played[ParamId::tilt], 0.0), -12.0, 12.0);
        if (tilt != tiltDb) {
            const bool first = std::isnan(tiltDb);
            tiltDb = tilt;
            tiltTarget = hba::dsp::TiltCoefs::make(tilt, sr);
            if (first)
                tiltCoefs = tiltTarget;
        }
        echoTiltWanted = std::clamp(finiteOr(played[ParamId::echoTilt], 0.0), -12.0, 12.0);
        const double seconds = law::playedEchoSeconds(played.choice(ParamId::echoTime), lastBpm, sr);
        echoDelayTarget = std::clamp(seconds * sr - n, 1.0, static_cast<double>(loopSize - 3));
    }

    // The echo loop for one sample: the echoes out, and what goes round written back in.
    void echoSample(double yL, double yR, double& outL, double& outR) noexcept HBA_NONBLOCKING {
        const bool sending = smSend > 1.0e-6;
        if (!sending && quietSamples > loopSize + 2 * n) {
            loopL[static_cast<std::size_t>(loopWrite)] = 0.0f;
            loopR[static_cast<std::size_t>(loopWrite)] = 0.0f;
            loopWrite = loopWrite + 1 == loopSize ? 0 : loopWrite + 1;
            outL = outR = 0.0;
            return;
        }
        echoDelay += echoGlideCoef * (echoDelayTarget - echoDelay);
        double read = static_cast<double>(loopWrite) - echoDelay;
        while (read < 0.0)
            read += loopSize;
        const int i0 = std::min(static_cast<int>(read), loopSize - 1);
        const int i1 = i0 + 1 == loopSize ? 0 : i0 + 1;
        const auto fr = static_cast<float>(read - i0);
        const float inL = loopL[static_cast<std::size_t>(i0)] +
                          fr * (loopL[static_cast<std::size_t>(i1)] - loopL[static_cast<std::size_t>(i0)]);
        const float inR = loopR[static_cast<std::size_t>(i0)] +
                          fr * (loopR[static_cast<std::size_t>(i1)] - loopR[static_cast<std::size_t>(i0)]);
        float eL = 0.0f;
        float eR = 0.0f;
        echo.processSample(inL, inR, 0.0f, 0.0f, false, eL, eR,
                           [this](Stft::FrameBuffers& fb) noexcept HBA_NONBLOCKING { echoFrame(fb); });

        const double p = smPing;
        const double mono = (yL + yR) * 0.7071067811865476;
        const double injectL = (1.0 - p) * yL + p * mono;
        const double injectR = (1.0 - p) * yR;
        const double crossL = (1.0 - p) * eL + p * eR;
        const double crossR = (1.0 - p) * eR + p * eL;
        const float wL = loopSafe(static_cast<float>(smSend * injectL + smFeedback * crossL));
        const float wR = loopSafe(static_cast<float>(smSend * injectR + smFeedback * crossR));
        loopL[static_cast<std::size_t>(loopWrite)] = wL;
        loopR[static_cast<std::size_t>(loopWrite)] = wR;
        loopWrite = loopWrite + 1 == loopSize ? 0 : loopWrite + 1;
        const bool quiet =
            std::abs(wL) < kQuiet && std::abs(wR) < kQuiet && std::abs(eL) < kQuiet && std::abs(eR) < kQuiet;
        quietSamples = quiet ? std::min(quietSamples + 1, std::numeric_limits<int>::max() / 2) : 0;
        if (!sending && quietSamples > loopSize + 2 * n) {
            echo.reset();
            echoMover.reset();
        }
        outL = eL;
        outR = eR;
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) { impl_->prepare(48000.0); }
Engine::~Engine() = default;

void Engine::prepare(double sampleRate, int /*maxBlockSize*/) { impl_->prepare(sampleRate); }
void Engine::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Engine::clearAudio() noexcept HBA_NONBLOCKING { impl_->clearAudio(); }
void Engine::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING { impl_->routes = routes; }
void Engine::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }

void Engine::setFingers(const hba::dsp::ExpressiveChord& chord) noexcept HBA_NONBLOCKING {
    auto& d = *impl_;
    if (const int struck = d.field.update(chord); struck >= 0) {
        d.strikes.push(struck);
        d.lastNote = struck;
        d.noteGate = true;
        d.noteAgeSeconds = d.noteAgeQuarters = 0;
        ++d.noteSeed;
        return;
    }
    d.followHeld();
    if (!chord.active() && d.keysDown == 0 && d.noteGate) {
        d.noteGate = false;
        d.releaseNotePpq = d.noteAgeQuarters;
    }
}

void Engine::noteOn(int midiNote) noexcept HBA_NONBLOCKING {
    auto& d = *impl_;
    const int note = std::clamp(midiNote, 0, 127);
    if (d.keysDown == 0) {
        d.latchClasses = 0;
        d.latchLowest = note;
        d.releaseWait = -1.0;
    } else if (d.releaseWait >= 0.0) {
        d.latchHeld(); // legato: what was let go leaves before the new note joins
    }
    if (d.presses[static_cast<std::size_t>(note)]++ == 0)
        ++d.keysDown;
    d.strikes.push(note);
    d.latchClasses = static_cast<std::uint16_t>(d.latchClasses | (1u << static_cast<unsigned>(note % 12)));
    d.latchLowest = std::min(d.latchLowest, note);
    d.lastNote = note;
    d.noteGate = true;
    d.noteAgeSeconds = 0.0;
    d.noteAgeQuarters = 0.0;
    ++d.noteSeed;
}

void Engine::noteOff(int midiNote) noexcept HBA_NONBLOCKING {
    auto& d = *impl_;
    const int note = std::clamp(midiNote, 0, 127);
    int& presses = d.presses[static_cast<std::size_t>(note)];
    if (presses > 0 && --presses == 0) {
        --d.keysDown;
        d.followHeld();
        // While others stay down the target becomes what they hold, once kChordReleaseSeconds shows this is not
        // a chord being let go; a chord let go stays.
        d.releaseWait = d.keysDown == 0 ? -1.0 : 0.0;
    }
    if (d.keysDown == 0 && d.noteGate && !d.field.chord.active()) {
        d.noteGate = false;
        d.releaseNotePpq = d.noteAgeQuarters;
    }
}

void Engine::pitchBend(float semitones) noexcept HBA_NONBLOCKING {
    impl_->bend = std::isfinite(semitones) ? std::clamp(static_cast<double>(semitones), -48.0, 48.0) : 0.0;
}
void Engine::setModWheel(float norm01) noexcept HBA_NONBLOCKING {
    impl_->wheel = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.0;
}
void Engine::setAftertouch(float norm01) noexcept HBA_NONBLOCKING {
    impl_->aftertouch = std::isfinite(norm01) ? std::clamp(static_cast<double>(norm01), 0.0, 1.0) : 0.0;
}
void Engine::letGoOfHeld() noexcept HBA_NONBLOCKING { impl_->letGo(); }

void Engine::allNotesOff() noexcept HBA_NONBLOCKING {
    auto& d = *impl_;
    d.presses = {};
    d.keysDown = 0;
    d.strikes.clear();
    d.field = {};
    d.releaseWait = -1.0;
    if (d.noteGate) {
        d.noteGate = false;
        d.releaseNotePpq = d.noteAgeQuarters;
    }
}

int Engine::latencySamples() const noexcept HBA_NONBLOCKING { return impl_->latency(); }
int Engine::fftSize() const noexcept HBA_NONBLOCKING { return impl_->n; }
double Engine::sampleRate() const noexcept HBA_NONBLOCKING { return impl_->sr; }
const TelemetrySnapshot& Engine::telemetry() const noexcept HBA_NONBLOCKING { return impl_->telemetry; }

double Engine::tailSeconds(const Params& params, const ModRoutes& routes) const noexcept {
    if (params.flag(ParamId::hold) || params.choice(ParamId::audition) != static_cast<int>(AuditionLoop::off))
        return std::numeric_limits<double>::infinity();
    const auto reach = [&](ParamId id, bool highest) {
        const double base = static_cast<double>(params[id]);
        const auto dest = modDestFor(id);
        if (!dest)
            return base;
        const auto [low, high] = hba::core::modSumBounds(routes, *dest, kModSources);
        return hba::core::applyModulation(modDestInfo(*dest), base, highest ? high : low);
    };
    const auto& d = *impl_;
    const double base = static_cast<double>(d.latency() + d.n) / d.sr + 0.1;
    if (reach(ParamId::echo, true) <= 1.0e-6)
        return base;
    const double echoSec = law::playedEchoSeconds(params.choice(ParamId::echoTime), d.lastBpm, d.sr);
    const double feedback = std::clamp(reach(ParamId::feedback, true), 0.0, 0.9);
    if (feedback < 1.0e-4)
        return base + echoSec;
    // Repeats until -90 dBFS from a loop that may start 12 dB hot.
    const double repeats = std::ceil(std::log(hba::dsp::dbToGain(-102.0)) / std::log(feedback));
    return base + echoSec * (1.0 + repeats);
}

void Engine::process(const Params& params, const Transport& transport, float* left, float* right, int numSamples,
                     const float* scLeft, const float* scRight) noexcept HBA_NONBLOCKING {
    hba::dsp::ScopedFlushDenormals noDenormals;
    auto& d = *impl_;
    if (left == nullptr || right == nullptr || numSamples <= 0)
        return;

    const double bpm = std::clamp(finiteOr(transport.bpm, 120.0), 20.0, 999.0);
    d.lastBpm = bpm;
    const double qStep = bpm / 60.0 * d.dt;
    const auto loop = static_cast<AuditionLoop>(params.choice(ParamId::audition));
    const bool useSc = static_cast<Target>(params.choice(ParamId::target)) == Target::sidechain && scLeft != nullptr;
    const float* const scR = scRight != nullptr ? scRight : scLeft;
    const double limitAmount = params.flag(ParamId::limit) ? 1.0 : 0.0;

    double inPeakL = 0.0, inPeakR = 0.0, outPeakL = 0.0, outPeakR = 0.0, echoPeak = 0.0;
    double minLimGain = 1.0;

    for (int i = 0; i < numSamples; ++i) {
        if (transport.playing)
            d.freePpq = transport.ppq + qStep * static_cast<double>(i);
        if (d.controlCountdown <= 0) {
            d.updateControl(params);
            d.controlCountdown = kControlInterval;
        }
        --d.controlCountdown;
        d.freeSeconds += d.dt;
        if (!transport.playing)
            d.freePpq += qStep;
        d.noteAgeSeconds += d.dt;
        d.noteAgeQuarters += qStep;
        if (d.releaseWait >= 0.0 && (d.releaseWait += d.dt) >= kChordReleaseSeconds)
            d.latchHeld();

        const Params& p = d.played;
        const double mix = std::clamp(finiteOr(p[ParamId::mix], 1.0), 0.0, 1.0);
        const double out = d.outGain.of(std::clamp(finiteOr(p[ParamId::outputGain], 0.0), -24.0, 12.0));
        const double width = std::clamp(finiteOr(p[ParamId::width], 1.0), 0.0, 2.0);
        const double send = std::clamp(finiteOr(p[ParamId::echo], 0.0), 0.0, 1.0);
        const double feedback = std::clamp(finiteOr(p[ParamId::feedback], 0.0), 0.0, 0.9);
        const double ping = std::clamp(finiteOr(p[ParamId::pingPong], 0.0), 0.0, 1.0);
        const double ceiling = d.ceilingGain.of(std::clamp(finiteOr(p[ParamId::ceiling], -0.3), -12.0, 0.0));
        if (!d.primed) {
            d.primed = true;
            d.smMix = mix;
            d.smOut = out;
            d.smWidth = width;
            d.smSend = send;
            d.smFeedback = feedback;
            d.smPing = ping;
            d.smCeiling = ceiling;
            d.echoDelay = d.echoDelayTarget;
        }
        const double a = d.smoothCoef;
        d.smMix += a * (mix - d.smMix);
        d.smOut += a * (out - d.smOut);
        d.smWidth += a * (width - d.smWidth);
        d.smSend += a * (send - d.smSend);
        d.smFeedback += a * (feedback - d.smFeedback);
        d.smPing += a * (ping - d.smPing);
        d.smCeiling += a * (ceiling - d.smCeiling);

        float xL = left[i];
        float xR = right[i];
        if (loop != AuditionLoop::off) {
            const double beat = transport.playing ? transport.ppq + qStep * static_cast<double>(i) : d.auditionBeat;
            d.audition.processSample(loop, beat, bpm, xL, xR);
            d.auditionBeat += qStep;
        }
        if (!std::isfinite(xL))
            xL = 0.0f;
        if (!std::isfinite(xR))
            xR = 0.0f;
        inPeakL = std::max(inPeakL, static_cast<double>(std::abs(xL)));
        inPeakR = std::max(inPeakR, static_cast<double>(std::abs(xR)));
        const double levelIn = std::max(std::abs(static_cast<double>(xL)), std::abs(static_cast<double>(xR)));
        d.envIn += (levelIn > d.envIn ? d.attackCoef : d.releaseCoef) * (levelIn - d.envIn);
        // The dry as it is heard (the latency later): Duck, and Env everywhere after the main frame, follow the
        // sound, not 85 ms ahead.
        const auto dp = static_cast<std::size_t>(d.dryPos);
        const double dryL = d.dryL[dp];
        const double dryR = d.dryR[dp];
        d.dryL[dp] = xL;
        d.dryR[dp] = xR;
        d.dryPos = d.dryPos + 1 == d.n ? 0 : d.dryPos + 1;
        const double level = std::max(std::abs(dryL), std::abs(dryR));
        d.env += (level > d.env ? d.attackCoef : d.releaseCoef) * (level - d.env);

        const float sL = useSc ? scLeft[i] : 0.0f;
        const float sR = useSc ? scR[i] : 0.0f;
        float yL = 0.0f;
        float yR = 0.0f;
        d.main.processSample(xL, xR, sL, sR, useSc, yL, yR,
                             [&d](Stft::FrameBuffers& fb) noexcept HBA_NONBLOCKING { d.mainFrame(fb); });

        double eL = 0.0;
        double eR = 0.0;
        d.echoSample(yL, yR, eL, eR);
        const double duckTarget =
            1.0 - std::clamp(static_cast<double>(p[ParamId::duck]), 0.0, 1.0) * 0.9 * std::min(1.0, 4.0 * d.env);
        d.smDuck += a * (duckTarget - d.smDuck);
        echoPeak = std::max(echoPeak, std::max(std::abs(eL), std::abs(eR)));

        double wL = static_cast<double>(yL) + d.smDuck * eL;
        double wR = static_cast<double>(yR) + d.smDuck * eR;
        d.tiltCoefs.g += a * (d.tiltTarget.g - d.tiltCoefs.g);
        d.tiltCoefs.lowGain += a * (d.tiltTarget.lowGain - d.tiltCoefs.lowGain);
        d.tiltCoefs.highGain += a * (d.tiltTarget.highGain - d.tiltCoefs.highGain);
        wL = d.tiltL.process(d.tiltCoefs, wL);
        wR = d.tiltR.process(d.tiltCoefs, wR);
        if (d.smWidth != 1.0) {
            const double mid = 0.5 * (wL + wR);
            const double side = 0.5 * (wL - wR) * d.smWidth;
            wL = mid + side;
            wR = mid - side;
        }

        double oL = (dryL + d.smMix * (wL - dryL)) * d.smOut;
        double oR = (dryR + d.smMix * (wR - dryR)) * d.smOut;
        d.limiter.process(oL, oR, d.smCeiling, limitAmount);
        minLimGain = std::min(minLimGain, d.limiter.gain());
        left[i] = static_cast<float>(oL);
        right[i] = static_cast<float>(oR);
        outPeakL = std::max(outPeakL, std::abs(oL));
        outPeakR = std::max(outPeakR, std::abs(oR));
    }

    auto& t = d.telemetry;
    t.sampleRate = static_cast<float>(d.sr);
    t.bpm = static_cast<float>(bpm);
    t.fftSize = d.n;
    t.latency = d.latency();
    t.active = std::max(outPeakL, outPeakR) > 1.0e-4;
    t.toneCount = 0;
    const auto& targets = d.playedTones();
    for (int k = 0; k < targets.count && t.toneCount < kShownTones; ++k) {
        const auto& tone = targets.tone[static_cast<std::size_t>(k)];
        t.tone[static_cast<std::size_t>(t.toneCount++)] = {tone.hz, tone.weight};
    }
    t.classes = law::targetClasses(d.played, d.heldTarget());
    t.expressive = d.expressive;
    t.heldClasses = d.heldTarget().classes;
    t.lowestHeld = d.heldTarget().lowest;
    t.bendSemitones = static_cast<float>(d.bend);
    t.arcCount = std::min(d.mover.arcCount(), kShownArcs);
    // A full-scale sine on both sides leaves a Hann lobe of 3 (n/4)^2 in energy.
    const auto arcScale = static_cast<float>(4.0 / (static_cast<double>(d.n) * std::sqrt(3.0)));
    for (int k = 0; k < t.arcCount; ++k) {
        const auto& arc = d.mover.arc(k);
        t.arc[static_cast<std::size_t>(k)] = {arc.fromHz, arc.towardHz, arc.playedHz, arc.level * arcScale};
    }
    t.tonalShare = d.mover.tonalShare();
    t.echoLevel = static_cast<float>(echoPeak);
    t.duckGain = static_cast<float>(d.smDuck);
    t.echoSeconds = static_cast<float>((d.echoDelayTarget + d.n) / d.sr);
    t.inPeakL = static_cast<float>(inPeakL);
    t.inPeakR = static_cast<float>(inPeakR);
    t.outPeakL = static_cast<float>(outPeakL);
    t.outPeakR = static_cast<float>(outPeakR);
    t.gainReductionDb = minLimGain < 0.9999 ? static_cast<float>(-hba::dsp::gainToDb(minLimGain)) : 0.0f;

    for (std::size_t idx = 0; idx < t.played.size(); ++idx) {
        const auto id = static_cast<ParamId>(idx);
        const auto dest = modDestFor(id);
        const double value = static_cast<double>(d.played[id]);
        t.played[idx] = static_cast<float>(dest ? hba::core::displayValue(modDestInfo(*dest), value) : value);
    }
    for (std::size_t s = 0; s < kModSourceCount; ++s)
        t.source[s] = static_cast<float>(d.sources[s]);
    for (std::size_t slot = 0; slot < kModSlotCount; ++slot)
        t.route[slot] = static_cast<float>(d.sends[slot]);
    for (int m = 0; m < kModCount; ++m) {
        const auto idx = static_cast<std::size_t>(m);
        const auto time = hba::dsp::resolveLaneTime(d.modCfg, m);
        t.modTime[idx] = time;
        t.modPhase[idx] = static_cast<float>(hba::dsp::resolveLanePhase(d.modCfg, m, d.tickClock));
        t.modValue[idx] = static_cast<float>(d.sources[static_cast<std::size_t>(modulatorSource(m))]);
        t.modClock[idx] = time.mode == ModMode::freeRun      ? d.tickClock.freeSec
                          : time.mode == ModMode::freeRetrig ? d.tickClock.noteSec
                          : time.mode == ModMode::sync       ? d.tickClock.hostPpq
                                                             : d.tickClock.notePpq;
    }
}

void Engine::renderAuditionStem(AuditionLoop loop, double sampleRate, double bpm, int numSamples,
                                std::vector<float>& outLeft, std::vector<float>& outRight) {
    const int len = std::max(numSamples, 0);
    outLeft.assign(static_cast<std::size_t>(len), 0.0f);
    outRight.assign(static_cast<std::size_t>(len), 0.0f);
    if (loop == AuditionLoop::off)
        return;
    detail::AuditionSynth synth;
    synth.prepare(sampleRate);
    const double qStep = std::clamp(bpm, 20.0, 999.0) / 60.0 / std::max(sampleRate, 1000.0);
    for (int i = 0; i < len; ++i)
        synth.processSample(loop, qStep * i, bpm, outLeft[static_cast<std::size_t>(i)],
                            outRight[static_cast<std::size_t>(i)]);
}

void renderOffline(const Params& params, const ModRoutes& routes, const ModCurves& curves, double sampleRate,
                   double bpm, const std::vector<float>& inLeft, const std::vector<float>& inRight,
                   const std::vector<float>* scLeft, const std::vector<float>* scRight,
                   const std::vector<RenderNote>& notes, int tailSamples, std::vector<float>& outLeft,
                   std::vector<float>& outRight) {
    auto engine = std::make_unique<Engine>();
    constexpr int kBlock = 512;
    engine->prepare(sampleRate, kBlock);
    engine->setRoutes(routes);
    engine->setModCurves(curves);
    const int latency = engine->latencySamples();
    const int inLen = static_cast<int>(std::min(inLeft.size(), inRight.size()));
    const int outLen = inLen + std::max(tailSamples, 0);
    const int total = outLen + latency;
    std::vector<float> l(static_cast<std::size_t>(total), 0.0f);
    std::vector<float> r(static_cast<std::size_t>(total), 0.0f);
    std::copy_n(inLeft.begin(), inLen, l.begin());
    std::copy_n(inRight.begin(), inLen, r.begin());
    std::vector<float> sl(static_cast<std::size_t>(total), 0.0f);
    std::vector<float> sr(static_cast<std::size_t>(total), 0.0f);
    const bool sidechain = scLeft != nullptr && !scLeft->empty();
    if (sidechain) {
        const auto& right = scRight != nullptr && !scRight->empty() ? *scRight : *scLeft;
        std::copy_n(scLeft->begin(), std::min(scLeft->size(), sl.size()), sl.begin());
        std::copy_n(right.begin(), std::min(right.size(), sr.size()), sr.begin());
    }

    Transport transport{bpm, 0.0, true};
    const double qStep = bpm / 60.0 / sampleRate;
    int pos = 0;
    while (pos < total) {
        int next = std::min(total, pos + kBlock);
        for (const auto& note : notes) {
            if (note.start > pos && note.start < next)
                next = note.start;
            const int end = note.start + note.length;
            if (end > pos && end < next)
                next = end;
        }
        for (const auto& note : notes)
            if (note.start + note.length == pos)
                engine->noteOff(note.note);
        for (const auto& note : notes)
            if (note.start == pos)
                engine->noteOn(note.note);
        transport.ppq = qStep * pos;
        engine->process(params, transport, l.data() + pos, r.data() + pos, next - pos,
                        sidechain ? sl.data() + pos : nullptr, sidechain ? sr.data() + pos : nullptr);
        pos = next;
    }
    outLeft.assign(l.begin() + latency, l.begin() + latency + outLen);
    outRight.assign(r.begin() + latency, r.begin() + latency + outLen);
}

void renderPrint(const Params& params, const ModRoutes& routes, const ModCurves& curves, std::vector<float>& outLeft,
                 std::vector<float>& outRight) {
    constexpr double kBpm = 128.0;
    const int frames = static_cast<int>(std::lround(4.0 * 60.0 / kBpm * kPrintRate));
    const auto mix = hba::core::testSignal(hba::core::TestSource::mix, frames, kPrintRate, kBpm);
    std::vector<float> l(static_cast<std::size_t>(frames)), r(static_cast<std::size_t>(frames));
    for (std::size_t i = 0; i < l.size(); ++i) {
        l[i] = mix[2 * i];
        r[i] = mix[2 * i + 1];
    }
    Params p = params;
    p[ParamId::audition] = 0.0f;
    renderOffline(p, routes, curves, kPrintRate, kBpm, l, r, nullptr, nullptr, {}, 0, outLeft, outRight);
}

} // namespace cn
