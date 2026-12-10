// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/studio_voices.h"

#include "lg/song.h"
#include "lg/voice_presets.h"

#include <dt/engine.h>
#include <dt/kick.h>
#include <dt/preset.h>
#include <ln/engine.h>
#include <ln/preset.h>
#include <sb/engine.h>
#include <sb/preset.h>
#include <tg/engine.h>
#include <tg/manifold.h>
#include <tg/preset.h>

#include <hba/dsp/limiter.h>
#include <hba/dsp/random.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace lg {

namespace {

constexpr int kOversampling = 2; // the lowest factor every instrument accepts
constexpr int kVoices = tg::kVoiceCount;
constexpr int kMaxHeld = 16;
// Torus Glide plays one root note and spreads its five voices over the scene matrix. While no key is held its root
// glides to C2 + Root Key, so with Root Key C and the root held at C2 a release tail never bends: every pitch comes
// from the matrix instead.
constexpr int kRoot = 36;
constexpr float kQuiet = 1e-7f; // a source this quiet for half a second sleeps until its next note

// Each voice's level, matched by RMS to the built-in keys synth playing the same notes (VoicesTests "level" keeps them
// within 3 dB).
constexpr std::array<float, kRoleCount> kRoleTrim{0.74f, 0.24f, 0.325f, 0.085f}; // chords, bass, melody, arp
constexpr std::array<float, 3> kDrumTrim{0.11f, 0.11f, 0.075f}; // kick (felt tap), hat (tick), clap (rim)

// A studio instrument's output on its way to the mix: scratch buffers, optional HPF/LPF bus separation, a delay that
// lines its latency up with the slowest instrument's, and an idle switch so a silent part costs nothing.
struct Source {
    std::vector<float> left, right, lineL, lineR;
    int delay = 0;
    int linePos = 0;
    int quiet = 0;
    int sleepAfter = 24000;
    bool awake = false;
    float trim = 1.0f;
    bool useHp = false;
    bool useLp = false;
    hba::dsp::SvfCoefs hpCoefs_{}, lpCoefs_{};
    hba::dsp::SvfState hpL_, hpR_, lpL_, lpR_;

    void prepare(int maxBlock, int delaySamples, int sleepSamples, float gain, double sr = 48000.0, double hpHz = 0.0,
                 double lpHz = 0.0) {
        left.assign(static_cast<std::size_t>(maxBlock), 0.0f);
        right.assign(left.size(), 0.0f);
        delay = std::max(0, delaySamples);
        lineL.assign(static_cast<std::size_t>(std::max(1, delay)), 0.0f);
        lineR.assign(lineL.size(), 0.0f);
        sleepAfter = sleepSamples;
        trim = gain;
        useHp = hpHz > 0.0;
        useLp = lpHz > 0.0;
        if (useHp)
            hpCoefs_ = hba::dsp::SvfCoefs::make(std::min(hpHz, 0.42 * sr), 0.707, sr);
        if (useLp)
            lpCoefs_ = hba::dsp::SvfCoefs::make(std::min(lpHz, 0.42 * sr), 0.707, sr);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        std::fill(lineL.begin(), lineL.end(), 0.0f);
        std::fill(lineR.begin(), lineR.end(), 0.0f);
        hpL_.reset();
        hpR_.reset();
        lpL_.reset();
        lpR_.reset();
        linePos = 0;
        quiet = 0;
        awake = false;
    }

    void wake() noexcept HBA_NONBLOCKING {
        awake = true;
        quiet = 0;
    }

    // After the instrument wrote `n` samples into left/right: filter, delay, add to the mix, and go to sleep once the
    // instrument has been silent long enough (never while it holds a note).
    void finish(float* mixL, float* mixR, int n, bool holding) noexcept HBA_NONBLOCKING {
        float peak = 0.0f;
        for (int i = 0; i < n; ++i) {
            const auto k = static_cast<std::size_t>(i);
            double dl = left[k], dr = right[k];
            if (useHp) {
                dl = hpL_.highpass(hpCoefs_, dl);
                dr = hpR_.highpass(hpCoefs_, dr);
            }
            if (useLp) {
                dl = lpL_.lowpass(lpCoefs_, dl);
                dr = lpR_.lowpass(lpCoefs_, dr);
            }
            float l = static_cast<float>(dl), r = static_cast<float>(dr);
            peak = std::max(peak, std::max(std::abs(l), std::abs(r)));
            if (delay > 0) {
                const auto p = static_cast<std::size_t>(linePos);
                std::swap(l, lineL[p]);
                std::swap(r, lineR[p]);
                linePos = linePos + 1 == delay ? 0 : linePos + 1;
            }
            mixL[i] += l * trim;
            mixR[i] += r * trim;
        }
        quiet = peak < kQuiet && !holding ? quiet + n : 0;
        if (quiet >= sleepAfter)
            awake = false;
    }
};

struct Held {
    int pitch = 0;
    std::uint32_t order = 0;
};

// The notes a part is holding, newest last-in.
struct HeldNotes {
    std::array<Held, kMaxHeld> notes{};
    int count = 0;
    std::uint32_t clock = 0;

    void add(int pitch) noexcept HBA_NONBLOCKING {
        remove(pitch);
        if (count == kMaxHeld)
            removeAt(oldest());
        notes[static_cast<std::size_t>(count++)] = {pitch, ++clock};
    }
    void remove(int pitch) noexcept HBA_NONBLOCKING {
        for (int i = 0; i < count; ++i)
            if (notes[static_cast<std::size_t>(i)].pitch == pitch) {
                removeAt(i);
                return;
            }
    }
    void removeAt(int index) noexcept HBA_NONBLOCKING {
        notes[static_cast<std::size_t>(index)] = notes[static_cast<std::size_t>(--count)];
    }
    int oldest() const noexcept HBA_NONBLOCKING {
        int best = 0;
        for (int i = 1; i < count; ++i)
            if (notes[static_cast<std::size_t>(i)].order < notes[static_cast<std::size_t>(best)].order)
                best = i;
        return best;
    }
    int newestPitch() const noexcept HBA_NONBLOCKING {
        int best = 0;
        for (int i = 1; i < count; ++i)
            if (notes[static_cast<std::size_t>(i)].order > notes[static_cast<std::size_t>(best)].order)
                best = i;
        return notes[static_cast<std::size_t>(best)].pitch;
    }
    // The held pitches, lowest first. Returns how many.
    int sorted(std::array<int, kMaxHeld>& out) const noexcept HBA_NONBLOCKING {
        for (int i = 0; i < count; ++i) {
            const int p = notes[static_cast<std::size_t>(i)].pitch;
            int j = i;
            for (; j > 0 && out[static_cast<std::size_t>(j - 1)] > p; --j)
                out[static_cast<std::size_t>(j)] = out[static_cast<std::size_t>(j - 1)];
            out[static_cast<std::size_t>(j)] = p;
        }
        return count;
    }
};

// Keeps at most five of the held chord notes (lowest first): the bass and the top always stay; inner notes that
// double a pitch class go first, then the inner note crowding its neighbours most.
int chooseChordNotes(std::array<int, kMaxHeld>& notes, int count) noexcept HBA_NONBLOCKING {
    const auto at = [&notes](int i) noexcept HBA_NONBLOCKING { return notes[static_cast<std::size_t>(i)]; };
    while (count > kVoices) {
        int drop = -1;
        for (int i = 1; i < count - 1 && drop < 0; ++i)
            for (int j = 0; j < count; ++j)
                if (j != i && (at(i) - at(j)) % 12 == 0) {
                    drop = i;
                    break;
                }
        if (drop < 0) {
            int tightest = 1000;
            for (int i = 1; i < count - 1; ++i) {
                const int gap = std::min(at(i) - at(i - 1), at(i + 1) - at(i));
                if (gap < tightest) {
                    tightest = gap;
                    drop = i;
                }
            }
        }
        for (int i = drop; i < count - 1; ++i)
            notes[static_cast<std::size_t>(i)] = at(i + 1);
        --count;
    }
    return count;
}

// A Torus Glide instance whose pitches all come from its scene matrix (every scene the same, so nothing morphs).
struct GlidePart {
    bool chordal = true; // chords: the held notes spread over the voices. Otherwise a lead: the newest note in unison.
    tg::Engine engine;
    tg::Params params = tg::Params::defaults();
    tg::SceneMatrix matrix{};
    std::array<double, kVoices> pitch{};
    HeldNotes held;
    float velocity = 0.8f;
    bool gate = false;
    bool dirty = false;
    Source out;

    void noteOn(int p, float v) noexcept HBA_NONBLOCKING {
        held.add(p);
        velocity = std::clamp(v, 0.05f, 1.0f);
        dirty = true;
        out.wake();
    }
    void noteOff(int p) noexcept HBA_NONBLOCKING {
        held.remove(p);
        dirty = true;
    }
    void releaseAll() noexcept HBA_NONBLOCKING {
        held.count = 0;
        dirty = true;
    }

    // Applies the note changes since the last render. Done lazily so a chord change, whose note-offs and note-ons
    // share a sample, is voiced once from the finished chord rather than through every half-changed set.
    void settle() noexcept HBA_NONBLOCKING {
        if (!dirty)
            return;
        dirty = false;
        if (held.count == 0) {
            if (gate)
                engine.noteOff(kRoot);
            gate = false;
            return;
        }
        std::array<double, kVoices> target{};
        if (chordal)
            voiceChord(target);
        else {
            constexpr std::array<double, kVoices> kUnison{0.0, -0.02, 0.02, -0.01, 0.01};
            const double p = held.newestPitch();
            for (int v = 0; v < kVoices; ++v)
                pitch[static_cast<std::size_t>(v)] = p + kUnison[static_cast<std::size_t>(v)];
        }
        for (auto& scene : matrix.offsets)
            for (int v = 0; v < kVoices; ++v)
                scene[static_cast<std::size_t>(v)] =
                    static_cast<float>(std::clamp(pitch[static_cast<std::size_t>(v)], 12.0, 120.0) - kRoot);
        matrix.isCustom = true;
        engine.setSceneMatrix(matrix);
        engine.noteOn(kRoot, velocity); // opens the gate, or refreshes the velocity while it is open
        gate = true;
    }

    void voiceChord(std::array<double, kVoices>& target) noexcept HBA_NONBLOCKING {
        std::array<int, kMaxHeld> notes{};
        const int m = chooseChordNotes(notes, held.sorted(notes));
        // Fewer notes than voices: double the top, then the bottom, a few cents apart so the doubles chorus.
        for (int k = 0; k < kVoices; ++k) {
            if (k < m) {
                target[static_cast<std::size_t>(k)] = notes[static_cast<std::size_t>(k)];
                continue;
            }
            const int d = k - m;
            const int from = d % 2 == 0 ? m - 1 - (d / 2) % m : (d / 2) % m;
            const double detune = (d % 2 == 0 ? 0.07 : -0.07) * (1 + d / 2); // semitones
            target[static_cast<std::size_t>(k)] = notes[static_cast<std::size_t>(from)] + detune;
        }
        std::array<bool, kVoices> voiceDone{}, targetDone{};
        const auto assign = [&](int v, int t) noexcept HBA_NONBLOCKING {
            pitch[static_cast<std::size_t>(v)] = target[static_cast<std::size_t>(t)];
            voiceDone[static_cast<std::size_t>(v)] = true;
            targetDone[static_cast<std::size_t>(t)] = true;
        };
        if (!engine.telemetry().sounding) {
            // After silence: the lowest note in the middle, then outwards left and right as the chord climbs.
            constexpr std::array<int, kVoices> kSpread{0, 3, 4, 1, 2};
            for (int k = 1; k < kVoices; ++k)
                for (int j = k; j > 0 && target[static_cast<std::size_t>(j - 1)] > target[static_cast<std::size_t>(j)];
                     --j)
                    std::swap(target[static_cast<std::size_t>(j - 1)], target[static_cast<std::size_t>(j)]);
            for (int k = 0; k < kVoices; ++k)
                assign(kSpread[static_cast<std::size_t>(k)], k);
            return;
        }
        // While the last chord still rings (held or in its tail): voices keep the notes that stay and the rest move
        // as little as they can, so no voice sweeps far under an audible tail.
        for (int v = 0; v < kVoices; ++v)
            for (int t = 0; t < kVoices; ++t)
                if (!targetDone[static_cast<std::size_t>(t)] && !voiceDone[static_cast<std::size_t>(v)] &&
                    std::abs(pitch[static_cast<std::size_t>(v)] - target[static_cast<std::size_t>(t)]) < 1e-6)
                    assign(v, t);
        for (;;) {
            int bv = -1, bt = -1;
            double best = 1e9;
            for (int v = 0; v < kVoices; ++v)
                for (int t = 0; t < kVoices; ++t) {
                    if (voiceDone[static_cast<std::size_t>(v)] || targetDone[static_cast<std::size_t>(t)])
                        continue;
                    const double d = std::abs(pitch[static_cast<std::size_t>(v)] - target[static_cast<std::size_t>(t)]);
                    if (d < best) {
                        best = d;
                        bv = v;
                        bt = t;
                    }
                }
            if (bv < 0)
                break;
            assign(bv, bt);
        }
    }
};

// A subtle, dry studio woodblock tick for the quarter-note metronome click.
class WoodTick {
  public:
    static constexpr double kDecaySeconds = 0.0095;
    static constexpr double kSilentEnv = 1e-6;
    // A hit's envelope starts at most at unity; the knock decays faster and stops with it.
    static double tailSeconds() noexcept { return kDecaySeconds * -std::log(kSilentEnv); }

    void prepare(double sampleRate) {
        sr_ = sampleRate;
        wood_ = hba::dsp::SvfCoefs::make(std::min(1450.0, 0.40 * sr_), 1.8, sr_);
        reset();
    }
    void reset() noexcept HBA_NONBLOCKING {
        env_ = 0.0;
        knockEnv_ = 0.0;
        phase_ = 0.0;
        woodL_.reset();
        woodR_.reset();
    }
    void hit(float velocity) noexcept HBA_NONBLOCKING {
        const double v = std::clamp(static_cast<double>(velocity), 0.0, 1.0);
        env_ = std::max(env_, v);
        knockEnv_ = std::max(knockEnv_, v);
        phase_ = 0.0;
        decay_ = std::exp(-1.0 / (kDecaySeconds * sr_));
        knockDecay_ = std::exp(-1.0 / (0.003 * sr_));
    }
    bool active() const noexcept HBA_NONBLOCKING { return env_ > kSilentEnv; }
    void render(float* left, float* right, int n) noexcept HBA_NONBLOCKING {
        const double inc = 1180.0 / sr_;
        for (int i = 0; i < n; ++i) {
            if (env_ < kSilentEnv) {
                left[i] = right[i] = 0.0f;
                continue;
            }
            const double body = std::sin(hba::dsp::kTwoPi * phase_);
            phase_ += inc;
            if (phase_ >= 1.0)
                phase_ -= 1.0;
            const double noise = noise_.nextBipolar();
            const double knockL = woodL_.bandpass(wood_, noise) * 0.35 * knockEnv_;
            const double knockR = woodR_.bandpass(wood_, noise) * 0.35 * knockEnv_;
            const double sL = (body * env_ + knockL) * 0.85;
            const double sR = (body * env_ + knockR) * 0.85;
            left[i] = static_cast<float>(sL);
            right[i] = static_cast<float>(sR);
            env_ *= decay_;
            knockEnv_ *= knockDecay_;
        }
    }

  private:
    double sr_ = 48000.0;
    double env_ = 0.0;
    double knockEnv_ = 0.0;
    double decay_ = 0.999;
    double knockDecay_ = 0.99;
    double phase_ = 0.0;
    hba::dsp::SvfCoefs wood_{};
    hba::dsp::SvfState woodL_, woodR_;
    hba::dsp::XorShift32 noise_{0x6a09e667u};
};

void neutraliseGlide(tg::Params& p) noexcept {
    using tg::ParamId;
    p.set(ParamId::mode, static_cast<float>(tg::Mode::copedent));
    p.set(ParamId::rootKey, 0.0f); // C, so the idle root is C2 (kRoot)
    p.set(ParamId::morph, 0.0f);
    p.set(ParamId::morphAuto, 0.0f);
    p.set(ParamId::gravity, 0.0f); // scale wells would bend the parts' notes toward Torus Glide's own key
    p.set(ParamId::stagger, 0.0f);
    p.set(ParamId::glideMs, 0.0f); // snap pitches cleanly without unintended portamento swoops
    p.set(ParamId::anchorSub, 0.0f);
    p.set(ParamId::keySwitch, 0.0f);
    p.set(ParamId::retrig, 0.0f);
    p.set(ParamId::rissetGate, 0.0f);
    p.set(ParamId::mpeOut, 0.0f);
    p.set(ParamId::padTouch, 0.0f);
    p.set(ParamId::padHold, 0.0f);
    p.set(ParamId::bypass, 0.0f);
    p.set(ParamId::subAnchor, 0.0f); // the bass part owns the sub
}

} // namespace

struct StudioVoices::Impl {
    double sampleRate = 48000.0;
    int maxBlock = 512;
    bool ready = false;
    int latency = 0;
    std::atomic<double> tail{0.0}; // seconds; written by prepare(), read by the host from any thread

    GlidePart chords, melody;

    ln::Engine bass;
    ln::Params bassParams = ln::Params::defaults();
    HeldNotes bassHeld; // only to keep the bass awake while it holds a note; Lineage keeps its own note stack
    Source bassOut;

    sb::Engine arp;
    sb::Params arpParams = sb::Params::defaults();
    Source arpOut;

    dt::Engine kick;
    dt::Params kickParams = dt::Params::defaults();
    Source kickOut;

    sb::Engine clap;
    sb::Params clapParams = sb::Params::defaults();
    Source clapOut;

    WoodTick hat;
    Source hatOut;

    std::vector<float> mixL, mixR;

    void renderChunk(float* left, float* right, int n, float gain, double bpm, double beat,
                     bool playing) noexcept HBA_NONBLOCKING {
        std::fill(mixL.begin(), mixL.begin() + n, 0.0f);
        std::fill(mixR.begin(), mixR.begin() + n, 0.0f);
        float* ml = mixL.data();
        float* mr = mixR.data();
        const tg::Transport tgClock{bpm, beat, playing};
        GlidePart* const parts[] = {&chords, &melody};
        for (GlidePart* part : parts) {
            auto& o = part->out;
            if (!o.awake)
                continue;
            part->engine.process(part->params, tgClock, o.left.data(), o.right.data(), n);
            o.finish(ml, mr, n, part->gate);
        }
        if (bassOut.awake) {
            bass.process(bassParams, {bpm, beat, playing}, bassOut.left.data(), bassOut.right.data(), n);
            bassOut.finish(ml, mr, n, bassHeld.count > 0);
        }
        if (arpOut.awake) {
            arp.process(arpParams, arpOut.left.data(), arpOut.right.data(), n);
            arpOut.finish(ml, mr, n, false);
        }
        if (kickOut.awake) {
            kick.process(kickParams, {bpm, beat, playing}, kickOut.left.data(), kickOut.right.data(), n);
            kickOut.finish(ml, mr, n, false);
        }
        if (clapOut.awake) {
            clap.process(clapParams, clapOut.left.data(), clapOut.right.data(), n);
            clapOut.finish(ml, mr, n, false);
        }
        if (hatOut.awake) {
            hat.render(hatOut.left.data(), hatOut.right.data(), n);
            hatOut.finish(ml, mr, n, hat.active());
        }
        const double g = static_cast<double>(gain);
        for (int i = 0; i < n; ++i) {
            left[i] += static_cast<float>(hba::dsp::softClip(static_cast<double>(ml[i]) * g));
            right[i] += static_cast<float>(hba::dsp::softClip(static_cast<double>(mr[i]) * g));
        }
    }
};

StudioVoices::StudioVoices() : impl_(std::make_unique<Impl>()) {}

StudioVoices::~StudioVoices() = default;

void StudioVoices::prepare(double sampleRate, int maxBlockSize) {
    auto& m = *impl_;
    m.ready = false;
    m.sampleRate = sampleRate > 1000.0 ? sampleRate : 48000.0;
    m.maxBlock = std::clamp(maxBlockSize, 16, 8192);
    const double sr = m.sampleRate;
    const int block = m.maxBlock;

    m.chords.chordal = true;
    m.melody.chordal = false;
    bool loaded = true;
    for (auto [part, json] :
         {std::pair{&m.chords, voice_presets::chords()}, std::pair{&m.melody, voice_presets::melody()}}) {
        const auto preset = tg::parsePresetJson(json);
        loaded = loaded && preset.has_value();
        part->params = preset ? preset->params : tg::Params::defaults();
        neutraliseGlide(part->params);
        if (part->chordal) {
            // Warm, focused organ/keys bed: dry enough that stabs and bridges never smear together.
            part->params.set(tg::ParamId::space, 0.08f);
            part->params.set(tg::ParamId::drive, 0.06f);
            part->params.set(tg::ParamId::detune, 3.5f);
            part->params.set(tg::ParamId::width, 0.52f);
            part->params.set(tg::ParamId::filterHz, 2100.0f);
            part->params.set(tg::ParamId::filterRes, 0.08f);
            part->params.set(tg::ParamId::attackMs, 13.8155f);  // to 90%: a 6 ms time constant
            part->params.set(tg::ParamId::releaseMs, 656.237f); // to -60 dB: a 95 ms time constant
        } else {
            // Crisp, centered glass-bell lead that floats clearly above the chord bed.
            part->params.set(tg::ParamId::space, 0.10f);
            part->params.set(tg::ParamId::drive, 0.06f);
            part->params.set(tg::ParamId::detune, 2.0f);
            part->params.set(tg::ParamId::width, 0.18f);
            part->params.set(tg::ParamId::filterHz, 4600.0f);
            part->params.set(tg::ParamId::filterRes, 0.08f);
            part->params.set(tg::ParamId::attackMs, 9.21034f);  // to 90%: a 4 ms time constant
            part->params.set(tg::ParamId::releaseMs, 725.314f); // to -60 dB: a 105 ms time constant
        }
        part->engine.prepare(sr, block, kOversampling);
        part->engine.setRoutes({}); // every pitch from the scene matrix, nothing moving it
        if (preset)
            part->engine.setModCurves(preset->curves);
    }

    const auto bass = ln::parsePreset(voice_presets::bass());
    loaded = loaded && bass.has_value();
    m.bassParams = bass ? bass->params : ln::Params::defaults();
    m.bassParams[ln::ParamId::glideMode] = static_cast<float>(ln::GlideMode::legato); // slide only between tied notes
    m.bassParams[ln::ParamId::playMode] = static_cast<float>(ln::PlayMode::mono);
    m.bassParams[ln::ParamId::genMix] = 0.0f; // no Strata print to play
    m.bassParams[ln::ParamId::padTouch] = 0.0f;
    m.bassParams[ln::ParamId::padHold] = 0.0f;
    m.bassParams[ln::ParamId::width] = 0.04f; // mono-focused low end so bass never swims into the chords
    m.bassParams[ln::ParamId::detune] = 3.0f;
    m.bassParams[ln::ParamId::unison] = 0.14f;
    m.bassParams[ln::ParamId::glide] = 16.0f;
    m.bassParams[ln::ParamId::filt1Hz] = 360.0f;
    m.bassParams[ln::ParamId::filt2Hz] = 720.0f;
    m.bassParams[ln::ParamId::drive] = 0.18f;
    m.bassParams[ln::ParamId::release] = 52.0f;
    m.bassParams[ln::ParamId::motion] = 0.0f;
    for (int mod = 0; mod < ln::kModCount; ++mod)
        m.bassParams[ln::modParam(mod, ln::ModField::on)] = 0.0f;
    m.bass.prepare(sr, block, kOversampling);
    if (bass)
        m.bass.setModCurves(bass->curves);
    m.bass.setRoutes(ln::ModRoutes{});

    const auto arp = sb::parsePresetJson(voice_presets::arp());
    loaded = loaded && arp.has_value();
    m.arpParams = arp ? arp->params : sb::Params::defaults();
    m.arpParams.set(sb::ParamId::keyTrack, static_cast<float>(sb::KeyTrackMode::chromatic));
    m.arpParams.set(sb::ParamId::chokeMode, static_cast<float>(sb::ChokeMode::poly4));
    m.arpParams.set(sb::ParamId::humanize, 0.0f);
    // Pure harmonic chromatic pluck (kalimba/marimba): no pitch-drop sweep, minimal inharmonic shell, dry and crisp.
    m.arpParams.set(sb::ParamId::pitchDrop, 0.0f);
    // (Strike Body's percentages are 0..1, its decays the time to -60 dB: kLn1000 time constants.)
    m.arpParams.set(sb::ParamId::bodyLevel, 0.88f);
    m.arpParams.set(sb::ParamId::bodyFm, 0.16f);
    m.arpParams.set(sb::ParamId::bodyFmRatio, 2.0f);
    m.arpParams.set(sb::ParamId::bodyDecay, static_cast<float>(125.0 * sb::kLn1000));
    m.arpParams.set(sb::ParamId::shellLevel, 0.14f);
    m.arpParams.set(sb::ParamId::shellDecay, static_cast<float>(50.0 * sb::kLn1000));
    m.arpParams.set(sb::ParamId::shellDamp, 0.68f);
    m.arpParams.set(sb::ParamId::wireLevel, 0.0f);
    m.arpParams.set(sb::ParamId::clickAmt, 0.14f);
    m.arpParams.set(sb::ParamId::roomAmt, 0.06f);
    m.arpParams.set(sb::ParamId::drive, 0.04f);
    m.arpParams.set(sb::ParamId::disperserAmt, 0.0f);
    m.arp.prepare(sr, block, kOversampling);

    const auto clap = sb::parsePresetJson(voice_presets::clap());
    loaded = loaded && clap.has_value();
    m.clapParams = clap ? clap->params : sb::Params::defaults();
    m.clapParams.set(sb::ParamId::keyTrack, static_cast<float>(sb::KeyTrackMode::kitMap));
    m.clapParams.set(sb::ParamId::humanize, 0.0f);
    // Dry wooden rim-click downbeat accent for the subtle metronome.
    m.clapParams.set(sb::ParamId::wireLevel, 0.0f);
    m.clapParams.set(sb::ParamId::roomAmt, 0.0f);
    m.clapParams.set(sb::ParamId::drive, 0.0f);
    m.clapParams.set(sb::ParamId::disperserAmt, 0.0f);
    m.clapParams.set(sb::ParamId::bodyLevel, 0.28f);
    m.clapParams.set(sb::ParamId::bodyDecay, static_cast<float>(22.0 * sb::kLn1000));
    m.clapParams.set(sb::ParamId::shellLevel, 0.65f);
    m.clapParams.set(sb::ParamId::shellDecay, static_cast<float>(24.0 * sb::kLn1000));
    m.clapParams.set(sb::ParamId::shellDamp, 0.75f);
    m.clapParams.set(sb::ParamId::clickAmt, 0.36f);
    m.clap.prepare(sr, block, kOversampling);

    const auto kick = dt::parsePreset(voice_presets::kick());
    loaded = loaded && kick.has_value();
    m.kickParams = kick ? kick->params : dt::Params::defaults();
    m.kickParams[dt::ParamId::seqRun] = 0.0f;
    m.kickParams[dt::ParamId::refBassMode] = static_cast<float>(dt::RefBassMode::off);
    m.kickParams[dt::ParamId::humanize] = 0.0f;
    // Soft, tight damped felt tap on bar 1 (not a pounding club kick).
    m.kickParams[dt::ParamId::lengthMs] = 68.0f;
    m.kickParams[dt::ParamId::punchAmt] = 0.22f;
    m.kickParams[dt::ParamId::drive] = 0.0f;
    m.kickParams[dt::ParamId::clickAmt] = 0.14f;
    m.kick.prepare(sr, block, kOversampling);
    if (kick)
        m.kick.setPatch(kick->patch());

    m.hat.prepare(sr);

    // Line every instrument up behind the slowest look-ahead, with per-bus EQ carving clear lanes for each part.
    const int tgLatency = std::max(m.chords.engine.latencySamples(), m.melody.engine.latencySamples());
    m.latency = std::max(
        {tgLatency, m.bass.latencySamples(), m.arp.latencySamples(), m.kick.latencySamples(), m.clap.latencySamples()});
    const int sleep = static_cast<int>(sr * 0.5);
    m.chords.out.prepare(block, m.latency - m.chords.engine.latencySamples(), sleep, kRoleTrim[0], sr, 160.0, 3800.0);
    m.bassOut.prepare(block, m.latency - m.bass.latencySamples(), sleep, kRoleTrim[1], sr, 0.0, 650.0);
    m.melody.out.prepare(block, m.latency - m.melody.engine.latencySamples(), sleep, kRoleTrim[2], sr, 260.0, 0.0);
    m.arpOut.prepare(block, m.latency - m.arp.latencySamples(), sleep, kRoleTrim[3], sr, 340.0, 0.0);
    m.kickOut.prepare(block, m.latency - m.kick.latencySamples(), sleep, kDrumTrim[0], sr, 0.0, 500.0);
    m.hatOut.prepare(block, m.latency, sleep, kDrumTrim[1], sr, 300.0, 0.0);
    m.clapOut.prepare(block, m.latency - m.clap.latencySamples(), sleep, kDrumTrim[2], sr, 400.0, 0.0);
    m.mixL.assign(static_cast<std::size_t>(block), 0.0f);
    m.mixR.assign(m.mixL.size(), 0.0f);

    // How long each instrument rings after its last note-off or hit, as it is set up above.
    const auto glideTail = [](const tg::Params& p) {
        return -std::log(tg::Engine::kSilentEnvelope) * tg::manifold::releaseTau(p[tg::ParamId::releaseMs]) +
               tg::Engine::spaceDrainSeconds(p[tg::ParamId::space]);
    };
    // Lineage's amp envelope: a one-pole at Release (at least 5 ms) that stops below 1e-5.
    const double bassTail = -std::log(1e-5) * std::max(0.005, m.bassParams[ln::ParamId::release] * 0.001);
    // A Datum hit ends at its length (the longest slot doubles it; Zero-X adds up to 15 ms), and Datum allows its
    // filters 45 ms after that.
    const double kickTail = dt::kick::hitLengthSec(m.kickParams[dt::ParamId::lengthMs], 2.0, 1.0, 0.0) + 0.015 + 0.045;
    const double longest = std::max({glideTail(m.chords.params), glideTail(m.melody.params), bassTail,
                                     sb::Engine::tailSeconds(m.arpParams), sb::Engine::tailSeconds(m.clapParams),
                                     kickTail, WoodTick::tailSeconds()});
    m.tail.store(longest + static_cast<double>(m.latency) / sr, std::memory_order_relaxed);

    m.ready = loaded;
    reset();
}

void StudioVoices::reset() noexcept HBA_NONBLOCKING {
    auto& m = *impl_;
    GlidePart* const parts[] = {&m.chords, &m.melody};
    for (GlidePart* part : parts) {
        part->engine.reset();
        part->held.count = 0;
        part->gate = false;
        part->dirty = false;
        part->out.reset();
    }
    m.bass.reset();
    m.bassHeld.count = 0;
    m.arp.reset();
    m.kick.reset();
    m.clap.reset();
    m.hat.reset();
    Source* const sources[] = {&m.bassOut, &m.arpOut, &m.kickOut, &m.clapOut, &m.hatOut};
    for (Source* s : sources)
        s->reset();
}

int StudioVoices::latencySamples() const noexcept HBA_NONBLOCKING { return impl_->latency; }

double StudioVoices::tailSeconds() const noexcept { return impl_->tail.load(std::memory_order_relaxed); }

bool StudioVoices::presetsLoaded() const noexcept HBA_NONBLOCKING { return impl_->ready; }

void StudioVoices::noteOn(int role, int pitch, float velocity) noexcept HBA_NONBLOCKING {
    auto& m = *impl_;
    const int p = std::clamp(pitch, 0, 127);
    const float v = std::clamp(velocity, 0.0f, 1.0f);
    switch (role) {
    case 0:
        m.chords.noteOn(p, v);
        break;
    case 1:
        m.bass.noteOn(p, v);
        m.bassHeld.add(p);
        m.bassOut.wake();
        break;
    case 2:
        m.melody.noteOn(p, v);
        break;
    case 3:
        m.arp.noteOn(p, v, m.arpParams);
        m.arpOut.wake();
        break;
    default:
        break;
    }
}

void StudioVoices::noteOff(int role, int pitch) noexcept HBA_NONBLOCKING {
    auto& m = *impl_;
    const int p = std::clamp(pitch, 0, 127);
    switch (role) {
    case 0:
        m.chords.noteOff(p);
        break;
    case 1:
        m.bass.noteOff(p);
        m.bassHeld.remove(p);
        break;
    case 2:
        m.melody.noteOff(p);
        break;
    default: // the arp's plucks ring out on their own
        break;
    }
}

void StudioVoices::drum(int kind, float velocity) noexcept HBA_NONBLOCKING {
    auto& m = *impl_;
    const float v = std::clamp(velocity, 0.0f, 1.0f);
    switch (kind) {
    case 0:
        m.kick.triggerSlot(0, v);
        m.kickOut.wake();
        break;
    case 1:
        m.hat.hit(v);
        m.hatOut.wake();
        break;
    case 2:
        m.clap.noteOn(36, v, m.clapParams); // C1: the main hit in Kit Map
        m.clapOut.wake();
        break;
    default:
        break;
    }
}

void StudioVoices::releaseAll() noexcept HBA_NONBLOCKING {
    auto& m = *impl_;
    m.chords.releaseAll();
    m.melody.releaseAll();
    m.bass.allNotesOff();
    m.bassHeld.count = 0;
}

void StudioVoices::render(float* left, float* right, int count, float gain, double bpm, double beat,
                          bool playing) noexcept HBA_NONBLOCKING {
    auto& m = *impl_;
    if (!m.ready || left == nullptr || right == nullptr || count <= 0)
        return;
    m.chords.settle();
    m.melody.settle();
    const double beatsPerSample = std::clamp(bpm, 20.0, 400.0) / 60.0 / m.sampleRate;
    for (int done = 0; done < count;) {
        const int n = std::min(count - done, m.maxBlock);
        m.renderChunk(left + done, right + done, n, gain, bpm, beat + done * beatsPerSample, playing);
        done += n;
    }
}

} // namespace lg
