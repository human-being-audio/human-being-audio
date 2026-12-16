// SPDX-License-Identifier: AGPL-3.0-or-later
#include "kd/sampler.h"
#include "kd/hit_level.h"
#include "convert.h"
#include "interim_grains.h"
#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/sample_exchange.h>

#include <limits>
#include <numbers>

namespace kd {
Pattern defaultPattern(bool b) {
    Pattern p;
    auto set = [&](std::size_t pad, std::initializer_list<int> steps, std::uint8_t velocity) {
        for (auto t : steps)
            p.steps[pad][static_cast<std::size_t>(t)] = velocity;
    };
    set(0, {0, 6, 10}, 127);
    set(1, {4, 12}, 121);
    set(2, {12}, 76);
    set(3, {0, 4, 8, 12}, 66);
    set(3, {2, 6, 10}, 94);
    set(4, {14}, 89);
    set(5, {15}, 102);
    set(6, {3, 11}, 58);
    set(7, {7}, 50);
    set(8, {9}, 54);
    if (b) {
        set(0, {13}, 104);
        set(1, {15}, 44);
        set(5, {15}, 0);
        set(6, {15}, 66);
        set(8, {14}, 62);
    }
    return p;
}
bool validBeat(const Beat& b) {
    if (!(b.chain >= Chain::a && b.chain <= Chain::aaab))
        return false;
    for (const auto& pattern : b.patterns)
        for (const auto& row : pattern.steps)
            if (std::ranges::any_of(row, [](auto v) { return v > 127; }))
                return false;
    return true;
}
Labels defaultLabels() {
    Labels labels{};
    for (std::size_t i = 0; i < kPads; ++i)
        labels[i] = static_cast<std::uint8_t>(i < kFlex ? i : kOtherDrum);
    return labels;
}
bool validLabels(const Labels& labels) {
    for (std::size_t i = 0; i < kPads; ++i)
        if (i < kFlex ? labels[i] != i : labels[i] >= kLabels)
            return false;
    return true;
}
bool audible(const Params& p, std::size_t pad) noexcept HBA_NONBLOCKING {
    bool solo = false;
    for (int i = 0; i < kPadCount; ++i)
        solo |= p.on(padParam(i, PadField::solo));
    const int i = static_cast<int>(pad);
    return pad < kPads && (solo ? p.on(padParam(i, PadField::solo)) : !p.on(padParam(i, PadField::mute)));
}
PadPlay PadPlay::of(const Params& p, std::size_t pad, double rate) noexcept HBA_NONBLOCKING {
    const int i = static_cast<int>(std::min(pad, kPads - 1));
    const auto v = [&](PadField f) { return static_cast<double>(p[padParam(i, f)]); };
    const double ms = rate / 1000;
    PadPlay out;
    out.gain = hba::dsp::dbToGain(v(PadField::level));
    out.pan = std::clamp(v(PadField::pan), -1.0, 1.0);
    out.tune = padTune(p, i);
    out.speed = padSpeed(p, i);
    out.start = v(PadField::start);
    out.loop = v(PadField::loop);
    out.end = v(PadField::end);
    out.fade = std::max(0.0, v(PadField::fade)) * ms;
    out.sustain = std::clamp(v(PadField::sustain), 0.0, 1.0);
    out.times = {std::max(0.0, v(PadField::attack)) * ms, std::max(0.0, v(PadField::hold)) * ms,
                 std::max(0.0, v(PadField::decay)) * ms, std::max(1.0, v(PadField::release) * ms), ms};
    out.mode = padMode(p, i);
    out.engine = padEngine(p, i);
    out.reading = readSpeed(out.engine, out.tune, out.speed);
    out.reverse = p.on(padParam(i, PadField::reverse));
    out.choke = p.choice(padParam(i, PadField::choke));
    out.bus = p.choice(padParam(i, PadField::bus));
    return out;
}
std::size_t chainFrames(Chain chain, double bpm, double rate) noexcept HBA_NONBLOCKING {
    return bpm > 0 ? static_cast<std::size_t>(std::llround(static_cast<double>(chainBars(chain)) * 240. / bpm * rate))
                   : 0;
}

namespace {
using detail::Frame;
using detail::kEndless;
using detail::PreparedClip;
using detail::Readers;
using detail::rise;
using hba::dsp::Ramp;
using Ticket = std::uint64_t;

// Classic's tape falls silent as it stops, as a playback head's signal falls with the tape's speed: below this Speed
// its gain follows Speed down to nothing, so a stopped tape holds no level. Tune alone never quietens it.
constexpr double kStopSpeed = 1. / 8;

// Where a hit plays, as every engine reads it: the clip, the region in frames in the order it plays, the pad's mode
// and its Fade, and the frames in a millisecond.
struct Span {
    const PreparedClip* clip{};
    double frames = 0, first = 0, lo = 0, hi = 0, fade = 0, ms = 48;
    PadMode mode{};
    bool reverse{};
};

// Into [Loop, End), the same distance past the loop's start, modulo its length.
double wrap(const Span& s, double at) noexcept HBA_NONBLOCKING {
    const double span = std::max(1.0, s.hi - s.lo);
    const double into = std::fmod(at - s.lo, span);
    return s.lo + (into < 0 ? into + span : into);
}

// The clip `p` frames into the order it plays, read `speed` times as fast as the file, from octave `octave`.
Frame tapeRead(const Span& s, int octave, double p, double speed) noexcept HBA_NONBLOCKING {
    const auto& c = *s.clip;
    const auto& planes = octave ? c.octaves[static_cast<std::size_t>(octave - 1)] : c.planes;
    const double from = s.reverse ? s.frames - 1 - p : p;
    const double q = std::ldexp(from, -octave), widen = std::ldexp(speed, -octave);
    const auto *l = planes.left.data(), *r = planes.right.data();
    const auto n = std::ssize(planes.left);
    return s.ms > 50 ? detail::read(detail::kWide, l, r, 0, n, q, widen)
                     : detail::read(detail::kNarrow, l, r, 0, n, q, widen);
}

// Classic: the region read as a tape at Speed x 2^(Tune / 12), its pitch and length moving together. The tape crosses
// to the octave a new speed reads from, and every seam and moved point crosses over in Fade.
class Tape {
  public:
    double head() const noexcept HBA_NONBLOCKING { return head_; }
    double headStep() const noexcept HBA_NONBLOCKING { return step_; }
    bool ending() const noexcept HBA_NONBLOCKING { return ending_; }
    void start(const Span& s, const PadPlay& p, double at, double in) noexcept HBA_NONBLOCKING {
        readers_ = {};
        wrapped_ = ending_ = false;
        head_ = at;
        step_ = p.reading.step;
        stop_.snap(stopGain(p));
        readers_.lead = readers_.spawn(octave(s), at, kEndless, in, 0);
    }
    void update(const Span& s, const PadPlay& p, int ramp) noexcept HBA_NONBLOCKING {
        step_ = p.reading.step;
        if (const double stop = stopGain(p); stop != stop_.target)
            stop_.to(stop, ramp);
        if (auto* tape = readers_.leader(); tape && tape->octave != octave(s)) {
            const double crossing = std::max(s.fade, s.ms);
            tape->cut(crossing);
            readers_.lead = readers_.spawn(octave(s), tape->pos, kEndless, crossing, 0);
        }
    }
    Frame next(const Span& s, bool& playing) noexcept HBA_NONBLOCKING {
        steer(s);
        double l = 0, r = 0;
        playing = false;
        for (auto& g : readers_.all) {
            if (!g.active)
                continue;
            if (const double w = g.gain(); w > 0) {
                const auto x = tapeRead(s, g.octave, g.pos, step_);
                l += w * x.left;
                r += w * x.right;
            }
            g.advance(step_);
            playing |= g.active;
        }
        const double stop = stop_.next();
        return {static_cast<float>(l * stop), static_cast<float>(r * stop)};
    }

  private:
    static double stopGain(const PadPlay& p) noexcept HBA_NONBLOCKING {
        const double speed = std::isfinite(p.speed) ? std::max(p.speed, 0.0) : 1.0;
        return std::min(1.0, speed / kStopSpeed);
    }
    int octave(const Span& s) const noexcept HBA_NONBLOCKING {
        return detail::octaveFor(s.clip->octaves.size(), step_);
    }
    // The old tape fades out over `crossing` frames while a new one fades in from `to`, `delay` frames later.
    void jump(const Span& s, double to, double crossing, double delay = 0) noexcept HBA_NONBLOCKING {
        wrapped_ = true;
        if (auto* tape = readers_.leader())
            tape->cut(delay > 0 ? delay : crossing);
        readers_.lead = readers_.spawn(octave(s), to, kEndless, crossing, 0, delay);
        head_ = to;
    }
    void steer(const Span& s) noexcept HBA_NONBLOCKING {
        const auto* tape = readers_.leader();
        if (!tape)
            return;
        head_ = tape->pos;
        if (ending_)
            return;
        const double fade = s.fade, lo = s.lo, hi = s.hi;
        if (s.mode != PadMode::loop) {
            if (head_ + fade * step_ >= hi) {
                ending_ = true;
                readers_.all[static_cast<std::size_t>(readers_.lead)].cut(head_ < hi ? (hi - head_) / step_ : fade);
            }
            return;
        }
        // A seam no longer than half the loop, so the new tape is never at the next seam. A seam may start the new
        // tape up to its length before the loop. A stopped tape that End passes crosses over in Fade.
        const double reach = std::min(fade * step_, .5 * (hi - lo));
        if (head_ >= hi || (wrapped_ && head_ < lo - reach - 1)) {
            // Past End: the old tape plays on past it where the file goes on.
            jump(s, wrap(s, head_), step_ > 0 ? reach / step_ : fade);
            return;
        }
        const double left = hi - head_;
        if (left <= reach) {
            if (lo >= left) // the audio before the loop meets its start as the old tape meets End
                jump(s, lo - left, left / step_);
            else if (hi + reach > s.frames) // no audio either side: through silence, keeping the period
                jump(s, lo, reach / step_, left / step_);
        }
    }
    Readers readers_;
    Ramp stop_;
    double head_ = 0, step_ = 1;
    bool wrapped_{}, ending_{};
};

// The head the cell moves for an engine behind the seam, read in chunks it splits at a loop's wrap, and the fades it
// lays over what the engine returns: in over Fade from inside the sound, out over Fade to End.
template <SampleEngine E> struct Seam {
    E engine;
    // In frames of the clip in the order it plays; `now` is the frame last played.
    double pos = 0, step = 1, pitch = 1, now = 0;
    double age = 0, in = 0;
    // Once the end fades, how long it takes and what is left of it.
    double endLen = 0, endLeft = 0;
    // The End the view is cut at, which stays while the end fades, and for a crossing after End passes a loop's head.
    double cut = 0, hold = 0;
    bool ending = false, wrapped = false;
    std::array<float, kChunk> left{}, right{};
    double from = 0, by = 0;
    int have = 0, at = 0;

    void start(const Span& s, const PadPlay& p, double head, double fadeIn,
               std::uint32_t seed) noexcept HBA_NONBLOCKING {
        pos = now = head;
        update(p);
        age = 0;
        in = fadeIn;
        endLen = endLeft = hold = 0;
        cut = s.hi;
        ending = wrapped = false;
        have = at = 0;
        engine.start(view(s), fileHead(s, pos), s.ms * 1000, seed);
    }
    void update(const PadPlay& p) noexcept HBA_NONBLOCKING {
        step = p.reading.step;
        pitch = p.reading.pitch;
    }
    Frame next(const Span& s, const typename E::Params& params, bool& playing) noexcept HBA_NONBLOCKING {
        playing = true;
        // The end starts to fade before the engine reads on, so that the view stays cut where it was.
        if (const double head = at < have ? from + at * by : pos;
            s.mode != PadMode::loop && !ending && head + s.fade * step >= s.hi) {
            ending = true;
            endLen = endLeft = head < s.hi ? (s.hi - head) / step : s.fade;
            cut = std::max(s.hi, cut);
        }
        if (at == have)
            refill(s, params);
        const auto i = static_cast<std::size_t>(at++);
        now = from + static_cast<double>(i) * by;
        double g = 1;
        if (in > 0 && age < in)
            g *= rise(age / in);
        age += 1;
        if (ending) {
            g *= endLeft > 0 ? rise(endLeft / endLen) : 0;
            endLeft -= 1;
            playing = endLeft > 0;
        }
        return {static_cast<float>(left[i] * g), static_cast<float>(right[i] * g)};
    }

  private:
    // Reversed, the clip's frame `p` into the order it plays is the file's frame N - 1 - p, read with a negative
    // step: -0 when held, so that it still reads backwards.
    SampleHead fileHead(const Span& s, double p) const noexcept HBA_NONBLOCKING {
        return s.reverse ? SampleHead{s.frames - 1 - p, -step} : SampleHead{p, step};
    }
    SampleView view(const Span& s) noexcept HBA_NONBLOCKING {
        const auto& c = *s.clip;
        SampleView v;
        v.channel = {c.planes.left.data(), c.planes.right.data()};
        v.channels = 2;
        v.rate = s.ms * 1000;
        v.levels = static_cast<int>(std::min<std::size_t>(c.octaves.size(), SampleView::kMaxLevels));
        for (std::size_t k = 0; k < static_cast<std::size_t>(v.levels); ++k)
            v.level[k] = {c.octaves[k].left.data(), c.octaves[k].right.data()};
        if (!ending && hold <= 0)
            cut = s.hi;
        const auto n = c.planes.size();
        const auto end = std::min(static_cast<std::size_t>(std::ceil(std::clamp(cut, 0.0, s.frames))), n);
        v.first = s.reverse ? n - end : 0;
        v.frames = s.reverse ? n : end;
        if (s.mode == PadMode::loop) {
            const auto first = static_cast<double>(v.first), frames = static_cast<double>(v.frames);
            v.wrap = LoopWrap::loop;
            v.loopA = std::clamp(s.reverse ? s.frames - 1 - s.hi : s.lo, first, frames);
            v.loopB = std::clamp(s.reverse ? s.frames - 1 - s.lo : s.hi, first, frames);
        }
        return v;
    }
    void refill(const Span& s, const typename E::Params& params) noexcept HBA_NONBLOCKING {
        int n = kChunk;
        if (s.mode == PadMode::loop) {
            if (pos >= s.hi || (wrapped && pos < s.lo)) {
                // End moved behind the head: what plays past it fades over the crossing that the wrap begins.
                if (cut > s.hi)
                    hold = std::max(1.0, s.fade);
                pos = wrap(s, pos);
                wrapped = true;
            }
            if (step > 0)
                n = static_cast<int>(std::clamp(std::ceil((s.hi - pos) / step), 1.0, static_cast<double>(kChunk)));
        }
        engine.render(view(s), fileHead(s, pos), s.ms * 1000, pitch, params, left.data(), right.data(), n);
        hold -= n;
        from = pos;
        by = step;
        pos += n * step;
        have = n;
        at = 0;
    }
};

// What turns a pad's file, region and speed into samples. Classic is the cell's own tape; Granular, Additive and
// Spectral play the interim grain reader behind the seam until the shared engines land.
enum class Engine : std::uint8_t { classic, grains };
Engine engineOf(const PadPlay& p) noexcept HBA_NONBLOCKING {
    return p.engine == PadEngine::classic ? Engine::classic : Engine::grains;
}

// A hit: its region, envelope, velocity and matched level around the engine that reads it. A new hit or bank crosses
// over from the millisecond the old one would have played.
struct Voice {
    Span span;
    PadPlay play;
    Engine engine{};
    Tape tape;
    Seam<detail::InterimGrains> grains;
    float velocity{};
    Ramp strength, sustain;
    Ahdsr env;
    // Whether the key that struck it is still down.
    bool held{};
    std::array<Frame, detail::kMaximumRate / 1000> tail{};
    int index{}, length{};

    const PreparedClip* clip() const noexcept HBA_NONBLOCKING { return span.clip; }
    bool active() const noexcept HBA_NONBLOCKING { return span.clip || index < length; }
    double head() const noexcept HBA_NONBLOCKING { return engine == Engine::classic ? tape.head() : grains.now; }
    double headStep() const noexcept HBA_NONBLOCKING {
        return engine == Engine::classic ? tape.headStep() : grains.step;
    }
    bool ending() const noexcept HBA_NONBLOCKING { return engine == Engine::classic ? tape.ending() : grains.ending; }
    void match(bool enabled, int ramp) noexcept HBA_NONBLOCKING {
        if (span.clip)
            strength.to(enabled ? velocity * span.clip->matchRatio : velocity, ramp);
    }
    // Where the region is now, from the rest as set and Start as hit for Classic, as set for every other engine,
    // whose head moves with it.
    void update(const PadPlay& p, int ramp, double ms) noexcept HBA_NONBLOCKING {
        play = p;
        sustain.to(p.sustain, ramp);
        if (!span.clip)
            return;
        const bool classic = engine == Engine::classic;
        const auto r = playedRegion(classic ? span.first : p.start, p.loop, p.end, span.mode == PadMode::loop,
                                    minRegionLength(span.frames));
        if (!classic) {
            grains.pos += (r.start - span.first) * span.frames;
            span.first = r.start;
        }
        span.lo = r.loop * span.frames;
        span.hi = r.end * span.frames;
        span.fade = p.fade;
        span.ms = ms;
        if (classic)
            tape.update(span, p, ramp);
        else
            grains.update(p);
    }
    void start(const PreparedClip& sound, const PadPlay& p, float v, double ms, bool matched,
               std::uint32_t seed) noexcept HBA_NONBLOCKING {
        fade(ms);
        span = {};
        span.clip = &sound;
        span.frames = static_cast<double>(sound.planes.size());
        span.mode = p.mode;
        span.reverse = p.reverse;
        engine = engineOf(p);
        span.first =
            playedRegion(p.start, p.loop, p.end, span.mode == PadMode::loop, minRegionLength(span.frames)).start;
        sustain.snap(p.sustain);
        update(p, 0, ms);
        velocity = v;
        held = true;
        strength.snap(0);
        match(matched, 0);
        env.start();
        // On a whole frame, so the file plays its own samples. From its first frame a hit is the file's own onset;
        // from inside the sound it fades in over Fade.
        const double at = std::round(span.first * span.frames), in = at > 0 ? p.fade : 0;
        if (engine == Engine::classic)
            tape.start(span, p, at, in);
        else
            grains.start(span, p, at, in, seed);
    }
    void off() noexcept HBA_NONBLOCKING {
        held = false;
        if (span.clip && span.mode != PadMode::oneShot)
            env.release();
    }
    Frame next() noexcept HBA_NONBLOCKING {
        Frame f;
        if (span.clip) {
            bool playing = false;
            const auto x =
                engine == Engine::classic ? tape.next(span, playing) : grains.next(span, grainParams(), playing);
            const double s = sustain.next();
            const auto shape = env.next(play.times, s) * strength.next();
            if (span.mode == PadMode::oneShot && !env.released()) {
                // A one shot releases from the next frame so that its release ends at End; one whose head does not
                // move never reaches End, so its key holds it.
                if (const double step = headStep(); step == 0) {
                    if (!held)
                        env.release();
                } else if (!ending()) {
                    const double left = (span.hi - head()) / step - 1;
                    if (left <= play.times.release)
                        env.release(std::max(1.0, left));
                }
            }
            f = {static_cast<float>(x.left * shape), static_cast<float>(x.right * shape)};
            if (env.done() || (!playing && span.mode != PadMode::loop))
                span.clip = nullptr;
        }
        if (index < length) {
            const auto& old = tail[static_cast<std::size_t>(index)];
            const float t = static_cast<float>(++index) / static_cast<float>(length);
            f.left = std::lerp(old.left, f.left, t);
            f.right = std::lerp(old.right, f.right, t);
        }
        return f;
    }
    detail::InterimGrains::Params grainParams() const noexcept HBA_NONBLOCKING {
        const double start = span.first * span.frames;
        return {std::max(1.0, span.fade), span.reverse ? span.frames - 1 - start : start,
                span.clip->mono.empty() ? nullptr : span.clip->mono.data()};
    }
    // Render the outgoing millisecond before a new hit or bank takes the voice.
    void fade(double ms) noexcept HBA_NONBLOCKING {
        if (!active())
            return;
        const int count = static_cast<int>(ms);
        for (int i = 0; i < count; ++i)
            tail[static_cast<std::size_t>(i)] = next();
        span.clip = nullptr;
        index = 0;
        length = count;
    }
};
// The pad's level and pan at the summing point of each bus. The ramps also cross over a change of bus.
struct Sends {
    std::array<Ramp, 2> left{}, right{};
    void route(const PadPlay& p, int frames) noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < 2; ++i) {
            const double level = static_cast<std::size_t>(p.bus) == i ? p.gain : 0.0;
            left[i].to(level * (1 - std::max(0.0, p.pan)), frames);
            right[i].to(level * (1 + std::min(0.0, p.pan)), frames);
        }
    }
};
// What an engine's randomness starts from: the pad alone, so every hit of a pad, live or printed, sounds the same and a
// hit's variety comes from the matrix's Random.
std::uint32_t seedOf(std::size_t pad) noexcept HBA_NONBLOCKING {
    return static_cast<std::uint32_t>(0x9E3779B9u * (pad + 1));
}
double busGain(const Params& p, std::size_t bus) noexcept HBA_NONBLOCKING {
    return hba::dsp::dbToGain(static_cast<double>(p[bus ? ParamId::airLevel : ParamId::bodyLevel]));
}
} // namespace

std::size_t regionFrames(const PadAudio& a, const Params& params, std::size_t pad) noexcept HBA_NONBLOCKING {
    if (pad >= kPads || !a.source || a.frames == 0)
        return 0;
    const int i = static_cast<int>(pad);
    const auto r = padRegion(params, i, static_cast<double>(a.frames));
    const double step = readSpeed(padEngine(params, i), padTune(params, i), padSpeed(params, i)).step;
    const double frames = (r.end - r.start) * static_cast<double>(a.frames) / (step > 0 ? step : 1.0);
    return static_cast<std::size_t>(std::ceil(std::min(frames, 0x1p52)));
}
std::vector<float> renderPad(const PadAudio& a, const Params& params, std::size_t pad) {
    std::vector<float> out;
    if (pad >= kPads || !a.source || a.source->planes.left.empty() || !(a.rate > 0))
        return out;
    const auto p = PadPlay::of(params, pad, a.rate);
    const double ms = a.rate / 1000;
    auto voice = std::make_unique<Voice>();
    voice->start(*a.source, p, 1, ms, params.on(ParamId::matchHits), seedOf(pad));
    // The same products in the same order as Sampler::addTo, so a settled live hit is identical.
    Sends sends;
    sends.route(p, 0);
    const auto group = static_cast<std::size_t>(p.bus);
    const auto sendL = static_cast<float>(sends.left[group].next()),
               sendR = static_cast<float>(sends.right[group].next());
    const float amount = 1.f * static_cast<float>(busGain(params, group));
    const auto keyUp = regionFrames(a, params, pad);
    // A print is at most ten minutes long.
    const auto limit = static_cast<std::size_t>(a.rate * 600);
    for (std::size_t n = 0; voice->active() && n < limit; ++n) {
        if (n == keyUp)
            voice->off();
        const auto f = voice->next();
        out.push_back((0.f + f.left * sendL) * amount);
        out.push_back((0.f + f.right * sendR) * amount);
    }
    return out;
}

namespace {
struct Controls {
    Beat beat;
    SoundKeys expected;
};
struct Bank {
    SoundKeys keys{};
    Ticket id{};
    // Only the worker changes ownership. Voices borrow pointers for the lifetime of the current bank.
    std::array<std::shared_ptr<const PreparedClip>, kPads> clips;
};
struct Converted {
    SoundKeys::value_type key{};
    double target{};
    float gain{};
    std::uint8_t label{};
    std::weak_ptr<const PreparedClip> audio;
};
enum Source : std::size_t { midi, mouse, beatClock, sources };
using Layer = std::array<Voice, kPads>;
} // namespace

struct Sampler::Impl {
    std::array<Converted, kPads> cache;
    hba::dsp::SampleExchange<Bank> banks;
    hba::dsp::SampleExchange<Controls> beats;
    detail::Resampler converter;
    std::atomic<double> rate{};
    std::atomic<Ticket> ticket{}, invalid{};
    std::atomic<unsigned> events{};
    static_assert(std::atomic<float>::is_always_lock_free);
    std::array<std::atomic<float>, kPads> position{};
    unsigned upNextBlock{};
    std::atomic<bool> playing{}, halt{};
    std::atomic<int> step{-1}, variation{-1};
    static_assert(std::atomic<double>::is_always_lock_free);
    std::atomic<double> tempo{96};
    std::array<Layer, sources> layers;
    std::array<PadPlay, kPads> plays{};
    std::array<Sends, kPads> sends;
    // Mute and solo gate what a pad plays.
    std::array<Ramp, kPads> gates{};
    std::array<Ramp, 2> buses{};
    Ramp main;
    bool matchHits = true;
    // The beat counts four bars so that every chain finds its variation. A tempo or swing change rescales
    // what is left of the sounding step, so no step is dropped or doubled.
    double ms = 48, until{}, stepLength{}, bpm = 96;
    float swing{};
    bool initial = true, clock = false;
    std::size_t tick{};
    void fade() noexcept HBA_NONBLOCKING {
        for (auto& layer : layers)
            for (auto& v : layer)
                v.fade(ms);
    }
    bool idle() const noexcept HBA_NONBLOCKING {
        for (const auto& layer : layers)
            for (const auto& v : layer)
                if (v.active())
                    return false;
        return true;
    }
    void trigger(Source source, std::size_t i, float velocity) noexcept HBA_NONBLOCKING {
        const auto& b = banks.current();
        if (i >= kPads || b.id <= invalid.load() || !b.clips[i] || !(velocity > 0 && velocity <= 1))
            return;
        if (beats.current().expected[i] != b.keys[i])
            return;
        auto& layer = layers[source];
        // A choke group silences its other pads within the same source.
        if (const auto group = plays[i].choke)
            for (std::size_t j = 0; j < kPads; ++j)
                if (j != i && plays[j].choke == group)
                    layer[j].fade(ms);
        layer[i].start(*b.clips[i], plays[i], velocity, ms, matchHits, seedOf(i));
    }
    void sound() noexcept HBA_NONBLOCKING {
        const auto& beat = beats.current().beat;
        const auto t = tick % kSteps;
        const auto v = variationAt(beat.chain, tick / kSteps);
        step = static_cast<int>(t);
        variation = static_cast<int>(v);
        tick = (tick + 1) % (kSteps * 4);
        stepLength = ms * 60000. / bpm * stepBeats(t, swing);
        until += stepLength;
        for (std::size_t i = 0; i < kPads; ++i)
            layers[beatClock][i].off();
        const auto& rows = beat.patterns[v].steps;
        for (std::size_t i = 0; i < kPads; ++i)
            if (const auto velocity = rows[i][t])
                trigger(beatClock, i, static_cast<float>(velocity) / 127.f);
    }
};
Sampler::Sampler() : impl_(std::make_unique<Impl>()) { reset(); }
Sampler::~Sampler() = default;
void Sampler::prepare(double rate) {
    if (!detail::validRate(rate))
        rate = 0;
    if (impl_->rate.exchange(rate) != rate)
        reset();
    impl_->ms = rate / 1000;
}
void Sampler::reset() noexcept HBA_NONBLOCKING {
    impl_->invalid = ++impl_->ticket;
    suspend();
}
void Sampler::suspend() noexcept HBA_NONBLOCKING {
    auto& a = *impl_;
    for (auto& layer : a.layers)
        for (auto& v : layer)
            v = Voice{};
    for (auto& pos : a.position)
        pos = -1;
    a.initial = true;
    a.events = 0;
    a.upNextBlock = 0;
    panic();
}
Ticket Sampler::request() { return ++impl_->ticket; }
bool Sampler::publish(Ticket id, const std::array<Audition, kPads>& audio, const Labels& labels, const SoundKeys& keys,
                      KitAudio* view) {
    auto& a = *impl_;
    const double target = a.rate.load();
    const auto current = [&] { return id != 0 && a.ticket.load() == id && a.invalid.load() < id; };
    if (!current() || target == 0 || !validLabels(labels))
        return false;
    auto& bank = a.banks.writable();
    bank.id = id;
    bank.keys = keys;
    for (std::size_t i = 0; i < kPads; ++i) {
        const auto& sound = audio[i];
        auto& clip = bank.clips[i];
        auto& saved = a.cache[i];
        clip.reset();
        if (sound.left.empty() && sound.right.empty())
            continue;
        const auto label = labels[i];
        if (keys[i] != SoundKeys::value_type{} && keys[i] == saved.key && saved.target == target &&
            saved.gain == sound.gain && saved.label == label) {
            clip = saved.audio.lock();
            if (clip)
                continue;
        }
        auto rendered = std::make_shared<PreparedClip>();
        if (!a.converter.decode(*rendered, sound, target, current))
            return false;
        auto& planes = rendered->planes;
        const auto frames = rendered->audio.size();
        planes.left.resize(frames);
        planes.right.resize(frames);
        rendered->mono.resize(frames);
        for (std::size_t n = 0; n < frames; ++n) {
            const auto f = rendered->audio[n];
            planes.left[n] = f.left;
            planes.right[n] = f.right;
            rendered->mono[n] = .5f * (f.left + f.right);
        }
        rendered->audio = {};
        // Down to the octave a read 256 times as fast takes: Tune and Speed at their ends, the kit's and a pad's.
        while (rendered->octaves.size() < 7 &&
               (rendered->octaves.empty() ? planes : rendered->octaves.back()).size() > 64) {
            if (!current())
                return false;
            rendered->octaves.push_back(detail::halve(rendered->octaves.empty() ? planes : rendered->octaves.back()));
        }
        // Calculate once, on the worker, from the decoded stereo source as recorded.
        if (sound.gain > 0) {
            const float ratio = matchedGain(sound, label) / sound.gain;
            if (std::isfinite(ratio))
                rendered->matchRatio = ratio;
        }
        clip = std::move(rendered);
        saved = {keys[i], target, sound.gain, label, clip};
    }
    if (!current())
        return false;
    if (view) {
        for (std::size_t i = 0; i < kPads; ++i) {
            const auto& sound = bank.clips[i];
            (*view)[i] = {sound, sound ? sound->planes.size() : 0, target, sound ? sound->matchRatio : 1.f};
        }
    }
    a.banks.publish();
    return true;
}
bool Sampler::adopt(const KitAudio& audio, const SoundKeys& keys) {
    auto& a = *impl_;
    const double target = a.rate.load();
    if (target == 0 || std::ranges::any_of(audio, [&](const PadAudio& p) { return p.source && p.rate != target; }))
        return false;
    auto& bank = a.banks.writable();
    bank.id = ++a.ticket;
    bank.keys = keys;
    for (std::size_t i = 0; i < kPads; ++i)
        bank.clips[i] = audio[i].source;
    a.banks.publish();
    return true;
}
void Sampler::controls(const Beat& b, const SoundKeys& expected) {
    if (!validBeat(b))
        return;
    impl_->beats.writable() = {b, expected};
    impl_->beats.publish();
}
void Sampler::clear() {
    impl_->invalid = ++impl_->ticket;
    stop();
}
void Sampler::preview(std::size_t i, bool down) {
    if (i >= kPads)
        return;
    // One atomic word preserves the order of a whole tap across a block boundary.
    const unsigned bit = 1u << i, up = bit << kPads;
    auto events = impl_->events.load();
    while (!impl_->events.compare_exchange_weak(events, down ? ((events & ~up) | bit) : (events | up))) {
    }
}
void Sampler::stop() {
    impl_->playing = false;
    impl_->events = 0;
    impl_->halt = true;
}
void Sampler::beat(bool play) { impl_->playing = play; }
bool Sampler::running() const { return impl_->playing; }
int Sampler::step() const { return impl_->step; }
int Sampler::variation() const { return impl_->variation; }
double Sampler::tempo() const { return impl_->tempo; }
float Sampler::position(std::size_t pad) const {
    return pad < kPads ? impl_->position[pad].load(std::memory_order_relaxed) : -1.f;
}
void Sampler::panic() noexcept HBA_NONBLOCKING {
    auto& a = *impl_;
    a.fade();
    a.playing = false;
    a.clock = false;
    a.step = a.variation = -1;
}
void Sampler::begin(const Params& played, bool offline, double hostBpm) noexcept HBA_NONBLOCKING {
    auto& a = *impl_;
    if (offline) {
        a.playing = false;
        a.clock = false;
        a.step = a.variation = -1;
        a.events = 0;
        a.upNextBlock = 0;
        for (auto source : {mouse, beatClock})
            for (auto& v : a.layers[source])
                v = Voice{};
    }
    if (a.halt.exchange(false)) {
        a.fade();
        a.clock = false;
        a.step = a.variation = -1;
    }
    if (a.banks.pull()) {
        const auto& bank = a.banks.current();
        for (auto& layer : a.layers)
            for (std::size_t i = 0; i < kPads; ++i) {
                auto& v = layer[i];
                if (v.clip() && v.clip() != bank.clips[i].get())
                    v.fade(a.ms);
            }
    }
    (void)a.beats.pull();
    const double rate = a.ms * 1000;
    const int ramp = a.initial || a.idle() ? 0 : static_cast<int>(a.ms * 3);
    const bool match = played.on(ParamId::matchHits);
    for (std::size_t i = 0; i < kPads; ++i) {
        a.plays[i] = PadPlay::of(played, i, rate);
        a.sends[i].route(a.plays[i], ramp);
        a.gates[i].to(audible(played, i) ? 1 : 0, ramp);
        for (auto& layer : a.layers) {
            layer[i].update(a.plays[i], ramp, a.ms);
            if (match != a.matchHits)
                layer[i].match(match, ramp);
        }
    }
    a.matchHits = match;
    for (std::size_t j = 0; j < 2; ++j)
        a.buses[j].to(busGain(played, j), ramp);
    {
        const double bpm = played.on(ParamId::followHost) && hostBpm > 0 ? std::clamp(hostBpm, 20., 400.)
                                                                         : static_cast<double>(played[ParamId::tempo]);
        const auto swing = std::clamp(played[ParamId::swing], 0.f, 1.f);
        a.tempo.store(bpm, std::memory_order_relaxed);
        if (a.clock && (bpm != a.bpm || swing != a.swing) && a.stepLength > 0) {
            const double next = a.ms * 60000. / bpm * stepBeats(static_cast<std::size_t>(a.step.load()), swing);
            a.until *= next / a.stepLength;
            a.stepLength = next;
        }
        a.bpm = bpm;
        a.swing = swing;
    }
    if (offline)
        return;
    const unsigned events = a.events.exchange(0);
    const unsigned downs = events & ((1u << kPads) - 1), ups = events >> kPads;
    for (std::size_t i = 0; i < kPads; ++i) {
        if (downs & (1u << i))
            a.trigger(mouse, i, 1);
        else if ((ups | a.upNextBlock) & (1u << i))
            a.layers[mouse][i].off();
    }
    a.upNextBlock = downs & ups;
    if (!a.playing && a.clock) {
        for (auto& v : a.layers[beatClock])
            v.fade(a.ms);
        a.clock = false;
        a.step = a.variation = -1;
    }
    if (a.playing && !a.clock) {
        a.clock = true;
        a.until = a.stepLength = 0;
        a.tick = 0;
    }
}
void Sampler::noteOn(std::size_t i, float velocity) noexcept HBA_NONBLOCKING { impl_->trigger(midi, i, velocity); }
void Sampler::noteOff(std::size_t i) noexcept HBA_NONBLOCKING {
    if (i < kPads)
        impl_->layers[midi][i].off();
}
void Sampler::addTo(float* l, float* r, int frames, float gain) noexcept HBA_NONBLOCKING {
    auto& a = *impl_;
    if (a.initial || a.idle())
        a.main.snap(gain);
    else if (a.main.target != gain)
        a.main.to(gain, static_cast<int>(a.ms * 3));
    a.initial = false;
    if (!a.clock && a.idle())
        return;
    for (int n = 0; n < frames; ++n) {
        if (a.clock) {
            if (a.until <= 0)
                a.sound();
            --a.until;
        }
        std::array<Frame, 2> groups{};
        for (std::size_t i = 0; i < kPads; ++i) {
            Frame f;
            for (auto& layer : a.layers) {
                auto& v = layer[i];
                if (!v.active())
                    continue;
                const auto sample = v.next();
                f.left += sample.left;
                f.right += sample.right;
            }
            const auto gate = static_cast<float>(a.gates[i].next());
            f.left *= gate;
            f.right *= gate;
            auto& s = a.sends[i];
            for (std::size_t j = 0; j < 2; ++j) {
                groups[j].left += f.left * static_cast<float>(s.left[j].next());
                groups[j].right += f.right * static_cast<float>(s.right[j].next());
            }
        }
        const float level = static_cast<float>(a.main.next());
        for (std::size_t j = 0; j < 2; ++j) {
            const float amount = level * static_cast<float>(a.buses[j].next());
            l[n] += groups[j].left * amount;
            r[n] += groups[j].right * amount;
        }
    }
    // Where the newest hit reads: the one with the least of its region played.
    for (std::size_t i = 0; i < kPads; ++i) {
        float where = -1;
        double youngest = kEndless;
        for (const auto& layer : a.layers) {
            const auto& v = layer[i];
            if (!v.clip())
                continue;
            const double played = v.head() - v.span.first * v.span.frames;
            if (played < youngest) {
                youngest = played;
                where = static_cast<float>(v.head() / v.span.frames);
            }
        }
        a.position[i].store(where, std::memory_order_relaxed);
    }
}
} // namespace kd
