// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "kd/sampler.h"
#include "kd/hit_level.h"
#include "band_read.h"
#include "convert.h"
#include "seam.h"
#include <hba/core/motion.h>
#include <hba/dsp/grain_engine.h>
#include <hba/dsp/partial_engine.h>
#include <hba/dsp/spectral_engine.h>
#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/sample_exchange.h>

#include <limits>
#include <numbers>

namespace kd {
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
    out.output = std::clamp(p.choice(padParam(i, PadField::output)), 0, kOutputCount - 1);
    for (std::size_t f = 0; f < out.rows.size(); ++f)
        out.rows[f] = p[padParam(i, padField(static_cast<hba::core::SampleField>(f)))];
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

// A ramp moves on only when what it aims at does, so a value held still is reached exactly. Asked for no frames it is
// there at once, though it was still gliding toward the same value when its pad fell silent.
void aim(Ramp& ramp, double target, int frames) noexcept HBA_NONBLOCKING {
    if (frames <= 0 || target != ramp.target)
        ramp.to(target, frames);
}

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

// The End a hit's reads are cut at, in the order it plays. It follows End out at once and in only `hold` frames after
// End last moved in, so that what reads past the new End fades over its crossing first; while the end fades it stays.
struct EndCut {
    double at = 0, hold = 0, last = 0;
    void start(double hi) noexcept HBA_NONBLOCKING {
        at = last = hi;
        hold = 0;
    }
    void follow(double hi, double crossing) noexcept HBA_NONBLOCKING {
        if (hi < last)
            hold = crossing;
        last = hi;
        if (hi >= at || hold <= 0)
            at = hi;
    }
    void keep(double hi) noexcept HBA_NONBLOCKING { at = std::max(hi, at); }
    // The first frame past it, in the order the clip plays.
    std::size_t end(const Span& s) const noexcept HBA_NONBLOCKING {
        return std::min(static_cast<std::size_t>(std::ceil(std::clamp(at, 0.0, s.frames))), s.clip->planes.size());
    }
};

// The clip `p` frames into the order it plays, read `speed` times as fast as the file, from octave `octave`, taking
// none of it from `end` on. In a loop, a tap past End takes what follows End as the loop's start: the file's value a
// loop's length back, read as the shared reader reads a tap its loop carries (with `seam`, kept in `cache`), so a
// loop that ends between frames is as seamless as the file while every read keeps Classic's own kernel.
Frame tapeRead(const Span& s, const hba::dsp::SampleReader::Table* seam, detail::CarryCache& cache, std::size_t end,
               int octave, double p, double speed) noexcept HBA_NONBLOCKING {
    const auto& c = *s.clip;
    const auto n = std::ssize(c.planes.left);
    const auto e = static_cast<std::ptrdiff_t>(end);
    const detail::Bounds bounds = s.reverse ? detail::Bounds{n - e, n} : detail::Bounds{0, e};
    const double from = s.reverse ? s.frames - 1 - p : p;
    detail::Carry carry;
    if (s.mode == PadMode::loop && p >= s.lo && p < s.hi)
        carry = {.by = s.reverse ? s.hi - s.lo : s.lo - s.hi,
                 .past = s.reverse ? detail::Carry::below : detail::Carry::above,
                 .seam = seam,
                 .cache = &cache};
    return s.ms > 50 ? detail::readClip(detail::kWide, c.planes, c.octaves, octave, bounds, from, speed, carry)
                     : detail::readClip(detail::kNarrow, c.planes, c.octaves, octave, bounds, from, speed, carry);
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
        carried_.clear();
        wrapped_ = ending_ = false;
        head_ = at;
        step_ = p.reading.step;
        stop_.snap(stopGain(p));
        cut_.start(s.hi);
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
    Frame next(const Span& s, const hba::dsp::SampleReader::Table* seam, bool& playing) noexcept HBA_NONBLOCKING {
        // What still reads past a new End is a crossing: over Fade, or between octaves at least a millisecond.
        if (!ending_)
            cut_.follow(s.hi, std::max(1.0, std::max(s.fade, s.ms)));
        steer(s);
        const auto end = cut_.end(s);
        cut_.hold -= 1;
        double l = 0, r = 0;
        playing = false;
        for (auto& g : readers_.all) {
            if (!g.active)
                continue;
            if (const double w = g.gain(); w > 0) {
                const auto x = tapeRead(s, seam, carried_, end, g.octave, g.pos, step_);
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
                cut_.keep(hi);
                readers_.all[static_cast<std::size_t>(readers_.lead)].cut(head_ < hi ? (hi - head_) / step_ : fade);
            }
            return;
        }
        // A seam no longer than half the loop, so the new tape is never at the next seam. A seam may start the new
        // tape up to its length before the loop. A stopped tape that End passes crosses over in Fade.
        const double reach = std::min(fade * step_, .5 * (hi - lo));
        if (head_ >= hi || (wrapped_ && head_ < lo - reach - 1)) {
            // End moved in behind the head: the old tape plays on through the frames it gave up, which the cut keeps
            // for the crossing.
            jump(s, wrap(s, head_), step_ > 0 ? reach / step_ : fade);
            return;
        }
        const double left = hi - head_;
        if (left <= reach) {
            if (lo >= left) // the audio before the loop meets its start as the old tape meets End
                jump(s, lo - left, left / step_);
            else // nothing past End sounds, and too little comes before the loop: through silence, keeping the period
                jump(s, lo, reach / step_, left / step_);
        }
    }
    Readers readers_;
    Ramp stop_;
    EndCut cut_;
    detail::CarryCache carried_;
    double head_ = 0, step_ = 1;
    bool wrapped_{}, ending_{};
};

// The head the cell moves for an engine behind the seam, read in chunks it splits at a loop's wrap, and the fades it
// lays over what the engine returns: in over Fade from inside the sound, out over Fade to End.
struct Seam {
    // In frames of the clip in the order it plays; `now` is the frame last played.
    double pos = 0, step = 1, pitch = 1, now = 0;
    double age = 0, in = 0;
    // Once the end fades, how long it takes and what is left of it.
    double endLen = 0, endLeft = 0;
    // The End the view is cut at.
    EndCut cut;
    bool ending = false, wrapped = false;
    std::array<float, kChunk> left{}, right{};
    double from = 0, by = 0;
    int have = 0, at = 0;

    template <SampleEngine E>
    void start(E& engine, const Span& s, const PadPlay& p, double head, double fadeIn,
               std::uint32_t seed) noexcept HBA_NONBLOCKING {
        pos = now = head;
        update(p);
        age = 0;
        in = fadeIn;
        endLen = endLeft = 0;
        cut.start(s.hi);
        ending = wrapped = false;
        have = at = 0;
        engine.start(viewOf(engine, s), fileHead(s, pos), s.ms * 1000, seed);
    }
    void update(const PadPlay& p) noexcept HBA_NONBLOCKING {
        step = p.reading.step;
        pitch = p.reading.pitch;
    }
    template <SampleEngine E>
    Frame next(E& engine, const Span& s, const typename E::Params& params, bool& playing) noexcept HBA_NONBLOCKING {
        playing = true;
        // The end starts to fade before the engine reads on, so that the view stays cut where it was.
        if (const double head = at < have ? from + at * by : pos;
            s.mode != PadMode::loop && !ending && head + s.fade * step >= s.hi) {
            ending = true;
            cut.keep(s.hi);
            // An End moved to just ahead of the head leaves less than a Fade before it, but the view reads on to the
            // last one.
            endLen = endLeft = head < s.hi ? std::min(s.fade, (cut.at - head) / step) : s.fade;
        }
        if (at == have)
            refill(engine, s, params);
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
    // Reversed, the clip's frame `p` into the order it plays is the file's frame N - 1 - p, read with a negative
    // step: -0 when held, so that it still reads backwards.
    SampleHead fileHead(const Span& s, double p) const noexcept HBA_NONBLOCKING {
        return s.reverse ? SampleHead{s.frames - 1 - p, -step} : SampleHead{p, step};
    }

  private:
    SampleView view(const Span& s) noexcept HBA_NONBLOCKING {
        const auto& c = *s.clip;
        SampleView v;
        v.channel = {c.planes.left.data(), c.planes.right.data()};
        v.channels = 2;
        v.rate = s.ms * 1000;
        v.levels = static_cast<int>(std::min<std::size_t>(c.octaves.size(), SampleView::kMaxLevels));
        for (std::size_t k = 0; k < static_cast<std::size_t>(v.levels); ++k)
            v.level[k] = {c.octaves[k].left.data(), c.octaves[k].right.data()};
        if (!ending)
            cut.follow(s.hi, std::max(1.0, s.fade));
        const auto n = c.planes.size();
        const auto end = cut.end(s);
        v.first = s.reverse ? n - end : 0;
        v.frames = s.reverse ? n : end;
        if (s.mode == PadMode::loop) {
            const auto first = static_cast<double>(v.first), frames = static_cast<double>(v.frames);
            v.wrap = LoopWrap::loop;
            v.loopA = std::clamp(s.reverse ? s.frames - s.hi : s.lo, first, frames);
            v.loopB = std::clamp(s.reverse ? s.frames - s.lo : s.hi, first, frames);
        }
        return v;
    }
    // The engines read a mono file as one channel, and Additive reads the clip's model beside it once the worker has
    // made it. Every engine reads the octave levels, which halve() makes within the shared reader's reach of a bound.
    template <SampleEngine E> typename EngineView<E>::type viewOf(const E&, const Span& s) noexcept HBA_NONBLOCKING {
        SampleView v = view(s);
        v.channels = s.clip->channels;
        if constexpr (std::is_same_v<E, hba::dsp::PartialEngine>)
            return {s.clip->partials.ready.load(std::memory_order_acquire), v};
        else
            return v;
    }
    template <SampleEngine E>
    void refill(E& engine, const Span& s, const typename E::Params& params) noexcept HBA_NONBLOCKING {
        int n = kChunk;
        if (s.mode == PadMode::loop) {
            // Reversed, the engine's loop is the file's frames [N - End, N - Loop), those [Loop, End) play, and the
            // head's frame p is the file's N - 1 - p: in that loop from a frame before Loop to a frame before End.
            const double back = s.reverse ? 1 : 0;
            if (pos >= s.hi - back || (wrapped && pos < s.lo - back)) {
                pos = wrap(s, pos + back) - back;
                wrapped = true;
            }
            if (step > 0)
                n = static_cast<int>(
                    std::clamp(std::ceil((s.hi - back - pos) / step), 1.0, static_cast<double>(kChunk)));
        }
        engine.render(viewOf(engine, s), fileHead(s, pos), s.ms * 1000, pitch, params, left.data(), right.data(), n);
        cut.hold -= n;
        from = pos;
        by = step;
        pos += n * step;
        have = n;
        at = 0;
    }
};

// What turns a pad's file, region and speed into samples: Classic is the cell's own tape; the rest sit behind the
// seam.
enum class Engine : std::uint8_t { classic, granular, additive, spectral };
Engine engineOf(const PadPlay& p) noexcept HBA_NONBLOCKING {
    switch (p.engine) {
    case PadEngine::granular:
        return Engine::granular;
    case PadEngine::additive:
        return Engine::additive;
    case PadEngine::spectral:
        return Engine::spectral;
    case PadEngine::classic:
        break;
    }
    return Engine::classic;
}
using hba::core::SampleField;
double row(const PadPlay& p, SampleField f) noexcept HBA_NONBLOCKING {
    return static_cast<double>(p.rows[static_cast<std::size_t>(f)]);
}
// Granular's rows as the engine reads them: Taps is a choice of one to eight streams, Taper one of the windows in
// grain_law.h's order.
hba::dsp::GrainEngine::Params grainParams(const PadPlay& p) noexcept HBA_NONBLOCKING {
    return {.size = row(p, SampleField::size),
            .density = row(p, SampleField::density),
            .jitter = row(p, SampleField::jitter),
            .spread = row(p, SampleField::spread),
            .smooth = row(p, SampleField::smooth),
            .spacing = row(p, SampleField::spacing),
            .taps = 1 + static_cast<int>(std::lround(row(p, SampleField::taps))),
            .taper = static_cast<hba::dsp::GrainTaper>(std::clamp(
                static_cast<int>(std::lround(row(p, SampleField::taper))), 0, hba::dsp::kGrainTaperCount - 1)),
            .budget = p.budget};
}
hba::dsp::SpectralEngine::Params spectralParams(const PadPlay& p) noexcept HBA_NONBLOCKING {
    return {.fill = row(p, SampleField::fill),
            .blur = row(p, SampleField::blur),
            .sift = row(p, SampleField::sift),
            .low = row(p, SampleField::low),
            .high = row(p, SampleField::high),
            .comb = row(p, SampleField::comb),
            .formant = row(p, SampleField::formant)};
}
hba::dsp::PartialParams partialParams(const PadPlay& p) noexcept HBA_NONBLOCKING {
    const auto f = [&](SampleField field) noexcept HBA_NONBLOCKING { return static_cast<float>(row(p, field)); };
    return {.partials = f(SampleField::partials),
            .wobble = f(SampleField::wobble),
            .oddEven = f(SampleField::oddEven),
            .inharmonic = f(SampleField::inharmonic),
            .shift = f(SampleField::shift),
            .noise = f(SampleField::noise),
            .formant = f(SampleField::formant)};
}

// The engines behind the seam, sized off the audio thread for the rate the sampler plays at.
struct Engines {
    hba::dsp::GrainEngine granular;
    hba::dsp::PartialEngine additive;
    hba::dsp::SpectralEngine spectral;
    // The shared reader's kernels, which Classic reads a loop's seam with (tapeRead).
    const hba::dsp::SampleReader::Table* seam = nullptr;
    void prepare(double rate) {
        seam = &hba::dsp::SampleReader::sharedTable();
        granular.prepare(rate);
        additive.prepare(rate);
        spectral.prepare(rate);
    }
};

// Only a MIDI hit owns a finger. Its controls are applied after the pad matrix, before the sample engine.
// This lets a beat strike the same pad without following the finger or removing its bend.
struct Touch {
    double bend{}, pressure{}, slide{};
    void apply(PadPlay& p) const noexcept HBA_NONBLOCKING {
        p.tune = std::clamp(p.tune + bend, -48., 48.);
        p.reading = readSpeed(p.engine, p.tune, p.speed);
        const auto move = [&](SampleField field, double by, double lo, double hi) noexcept HBA_NONBLOCKING {
            auto& value = p.rows[static_cast<std::size_t>(field)];
            value = static_cast<float>(std::clamp(static_cast<double>(value) + by, lo, hi));
        };
        switch (p.engine) {
        case PadEngine::granular: {
            // Zoom from wide grains to short ones as the finger moves across the pad's region.
            const double size = row(p, SampleField::size);
            move(SampleField::size, size * (std::exp2(-1.5 * slide) - 1), 2, 250);
            move(SampleField::density, pressure * 3, 1, 10);
            move(SampleField::spread, pressure * .35, 0, 1);
            p.start = std::clamp(p.start + (.3 * slide) * std::max(0., p.end - p.start), 0., p.end);
            break;
        }
        case PadEngine::spectral:
            move(SampleField::formant, 6 * slide, -24, 24);
            move(SampleField::blur, .42 * pressure, 0, 1);
            break;
        case PadEngine::additive:
            move(SampleField::oddEven, .55 * slide, -1, 1);
            move(SampleField::formant, 4 * slide, -24, 24);
            move(SampleField::wobble, -.68 * pressure, 0, 1);
            break;
        case PadEngine::classic:
            break;
        }
    }
};

struct Channel {
    Touch touch{};
    bool pedal{};
};

struct Finger {
    int channel{};
    bool down{}, sustained{};
    float poly{}, lift{};
    Touch current{};

    void move(const std::array<Channel, 17>& channels, double alpha) noexcept HBA_NONBLOCKING {
        if (!down)
            return; // The pedal holds the sound where the finger left it, even on channel reuse.
        const auto& master = channels[1].touch;
        const auto& member = channels[channel == 1 ? 0u : static_cast<std::size_t>(channel)].touch;
        current.bend += alpha * (master.bend + member.bend - current.bend);
        current.slide += alpha * (std::clamp(master.slide + member.slide, -1., 1.) - current.slide);
        current.pressure += alpha * (std::max(std::max(master.pressure, member.pressure), static_cast<double>(poly)) -
                                     current.pressure);
    }
};

// A hit: its region, envelope, velocity and matched level around the engine that reads it. A new hit or bank crosses
// over from the millisecond the old one would have played.
struct Voice {
    Span span;
    PadPlay play;
    Engine engine{};
    Tape tape;
    Seam seam;
    Engines engines;
    float velocity{};
    Ramp force, tilt;
    Frame low{};
    float pole{};
    void colour(const Touch& touch, int ramp) noexcept HBA_NONBLOCKING {
        aim(force, touch.pressure, ramp);
        aim(tilt, touch.slide, ramp);
    }
    // Pressure rounds the peaks, bringing detail forward by at most 2 dB. Classic's tape keeps its
    // playback speed under Slide: shade the attack on one side of centre, lift its edge on the other.
    Frame coloured(Frame frame) noexcept HBA_NONBLOCKING {
        const auto push = static_cast<float>(force.next());
        const auto slide = static_cast<float>(tilt.next());
        const auto shape = [&](float x, float& memory) noexcept HBA_NONBLOCKING {
            if (engine == Engine::classic) {
                memory += pole * (x - memory);
                x += (slide < 0 ? .84f : .28f) * slide * (x - memory);
            }
            return x * (1 + .25f * push) / (1 + push * std::abs(x));
        };
        return {shape(frame.left, low.left), shape(frame.right, low.right)};
    }
    Ramp strength, sustain;
    Ahdsr env;
    // Whether the key that struck it is still down.
    bool held{};
    std::array<Frame, detail::kMaximumRate / 1000> tail{};
    int index{}, length{};

    const PreparedClip* clip() const noexcept HBA_NONBLOCKING { return span.clip; }
    bool active() const noexcept HBA_NONBLOCKING { return span.clip || index < length; }
    double head() const noexcept HBA_NONBLOCKING { return engine == Engine::classic ? tape.head() : seam.now; }
    // The frame the head reads, on the file as it lies.
    double onFile() const noexcept HBA_NONBLOCKING { return span.reverse ? span.frames - 1 - head() : head(); }
    double headStep() const noexcept HBA_NONBLOCKING { return engine == Engine::classic ? tape.headStep() : seam.step; }
    bool ending() const noexcept HBA_NONBLOCKING { return engine == Engine::classic ? tape.ending() : seam.ending; }
    bool granular() const noexcept HBA_NONBLOCKING { return engine == Engine::granular; }
    bool spectral() const noexcept HBA_NONBLOCKING { return engine == Engine::spectral; }
    // Silent and empty, as made, keeping what its engines were sized with.
    void clear() noexcept HBA_NONBLOCKING {
        span = {};
        play = {};
        engine = {};
        tape = {};
        seam = {};
        velocity = 0;
        force = tilt = {};
        pole = 0;
        strength = {};
        sustain = {};
        env = {};
        held = false;
        index = length = 0;
    }
    void match(bool enabled, int ramp) noexcept HBA_NONBLOCKING {
        if (span.clip)
            strength.to(enabled ? velocity * span.clip->matchRatio : velocity, ramp);
    }
    // Where the region is now, from the rest as set and Start as hit for Classic, as set for every other engine,
    // whose head moves with it.
    void update(const PadPlay& set, int ramp, double ms) noexcept HBA_NONBLOCKING {
        play = set;
        if (engine == Engine::classic && set.engine != PadEngine::classic) {
            play.engine = PadEngine::classic;
            play.reading = readSpeed(PadEngine::classic, set.tune, set.speed);
        }
        const PadPlay& p = play;
        aim(sustain, p.sustain, ramp);
        if (!span.clip)
            return;
        const bool classic = engine == Engine::classic;
        const auto r = playedRegion(classic ? span.first : p.start, p.loop, p.end, span.mode == PadMode::loop,
                                    minRegionLength(span.frames));
        if (!classic) {
            seam.pos += (r.start - span.first) * span.frames;
            span.first = r.start;
        }
        span.lo = r.loop * span.frames;
        span.hi = r.end * span.frames;
        span.fade = p.fade;
        span.ms = ms;
        if (classic)
            tape.update(span, p, ramp);
        else
            seam.update(p);
    }
    void start(const PreparedClip& sound, const PadPlay& p, float v, double ms, bool matched, std::uint32_t seed,
               const Touch* touch) noexcept HBA_NONBLOCKING {
        fade(ms);
        low = {};
        pole = touch ? static_cast<float>(1 - std::exp(-2 * std::numbers::pi * .85 / ms)) : 0;
        colour(touch ? *touch : Touch{}, 0);
        span = {};
        span.clip = &sound;
        span.frames = static_cast<double>(sound.planes.size());
        span.mode = p.mode;
        span.reverse = p.reverse;
        // Until the clip's model is made an Additive hit plays Classic, the whole hit, so no note changes engine.
        engine = engineOf(p);
        if (engine == Engine::additive && !sound.partials.ready.load(std::memory_order_acquire))
            engine = Engine::classic;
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
        switch (engine) {
        case Engine::classic:
            tape.start(span, play, at, in);
            break;
        case Engine::granular:
            seam.start(engines.granular, span, p, at, in, seed);
            break;
        case Engine::additive:
            seam.start(engines.additive, span, p, at, in, seed);
            break;
        case Engine::spectral:
            seam.start(engines.spectral, span, p, at, in, seed);
            break;
        }
    }
    void off(float lift = 0) noexcept HBA_NONBLOCKING {
        held = false;
        if (span.clip && span.mode != PadMode::oneShot)
            env.release(lift > 0 ? play.times.release * std::exp2(-2.0 * lift) : 0);
    }
    Frame next() noexcept HBA_NONBLOCKING {
        Frame f;
        if (span.clip) {
            bool playing = false;
            auto x = sample(playing);
            if (pole > 0)
                x = coloured(x);
            const double s = sustain.next();
            const auto shape = env.next(play.times, s) * strength.next();
            if (span.mode == PadMode::oneShot && !env.released()) {
                // A one shot releases from the next frame so that its release ends at End, though never while its
                // attack rises, which would fall from nearly nothing (kd::envelope::oneShot); one whose head does
                // not move never reaches End, so its key holds it.
                if (const double step = headStep(); step == 0) {
                    if (!held)
                        env.release();
                } else if (!ending() && env.stage() != Ahdsr::Stage::attack) {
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
    Frame sample(bool& playing) noexcept HBA_NONBLOCKING {
        switch (engine) {
        case Engine::classic:
            break;
        case Engine::granular:
            return seam.next(engines.granular, span, grainParams(play), playing);
        case Engine::additive:
            return seam.next(engines.additive, span, partialParams(play), playing);
        case Engine::spectral:
            return seam.next(engines.spectral, span, spectralParams(play), playing);
        }
        return tape.next(span, engines.seam, playing);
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
// The pad's level and pan at the summing point of each bus, and its output-bus crossfade ramps.
// The ramps cross over changes of Body/Air bus and changes of Main/aux stereo output without clicks.
struct Sends {
    std::array<Ramp, 2> left{}, right{};
    std::array<Ramp, kOutputCount> outs{};
    // The one output the pad plays through, -1 while it crosses over between two.
    int settled = 0;
    Sends() noexcept { outs[0].snap(1.0); }
    void resetOutputs() noexcept HBA_NONBLOCKING {
        for (auto& o : outs)
            o.snap(0.0);
        outs[0].snap(1.0);
        settled = 0;
    }
    void route(const PadPlay& p, int frames) noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < 2; ++i) {
            const double level = static_cast<std::size_t>(p.bus) == i ? p.gain : 0.0;
            aim(left[i], level * (1 - std::max(0.0, p.pan)), frames);
            aim(right[i], level * (1 + std::min(0.0, p.pan)), frames);
        }
        const auto target = static_cast<std::size_t>(std::clamp(p.output, 0, kOutputCount - 1));
        if (settled == static_cast<int>(target))
            return;
        for (std::size_t o = 0; o < outs.size(); ++o)
            aim(outs[o], o == target ? 1.0 : 0.0, frames);
        settle();
    }
    // Settled, every output's ramp rests at 0 or 1, so none has to move on.
    void settle() noexcept HBA_NONBLOCKING {
        settled = -1;
        int only = -1;
        for (std::size_t o = 0; o < outs.size(); ++o) {
            if (outs[o].value != outs[o].target)
                return;
            if (outs[o].target > 0.0)
                only = static_cast<int>(o);
        }
        settled = only;
    }
};
// A pad's hit `hit` since the matrix's Random restarted, hashed with `salt`: its engine's seed and its Random draw, so
// a hit and its print draw the same numbers and successive hits new ones.
std::uint32_t hitHash(std::size_t pad, std::uint32_t hit, std::uint32_t salt) noexcept HBA_NONBLOCKING {
    return hba::dsp::laneHash(hba::dsp::laneHash(static_cast<std::uint32_t>(pad) * 0x9E3779B9u + salt) + hit);
}
// A bus's level and the output's, whose lowest step is silence.
double busGain(const Params& p, std::size_t bus) noexcept HBA_NONBLOCKING {
    return outputGain(p) * hba::dsp::dbToGain(static_cast<double>(p[bus ? ParamId::airLevel : ParamId::bodyLevel]));
}
// What a print plays: the kit as set and routed, but at the output's unity.
Params printed(const Params& params) noexcept {
    auto set = params;
    set[ParamId::level] = 0;
    return set;
}
ModRoutes printedRoutes(ModRoutes routes) noexcept {
    for (auto& route : routes)
        if (route.dest == modDestFor(ParamId::level))
            route = {};
    return routes;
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
std::vector<float> padPeaks(const PadAudio& a, std::size_t bins) {
    if (!a.source || bins == 0)
        return {};
    const auto& planes = a.source->planes;
    const std::size_t frames = planes.size();
    if (frames == 0)
        return {};
    std::vector<float> out(2 * bins);
    for (std::size_t b = 0; b < bins; ++b) {
        const std::size_t from = b * frames / bins, to = std::max(from + 1, (b + 1) * frames / bins);
        float lo = 0, hi = 0;
        for (std::size_t n = from; n < to && n < frames; ++n) {
            const float l = planes.left[n], r = planes.right.empty() ? l : planes.right[n];
            lo = std::min({lo, l, r});
            hi = std::max({hi, l, r});
        }
        out[2 * b] = lo;
        out[2 * b + 1] = hi;
    }
    return out;
}
namespace {
// The clip at the rate it plays, one channel for a mono file: what its model is made from and read against.
hba::dsp::SampleView fileView(const PreparedClip& c, double rate) noexcept {
    hba::dsp::SampleView v;
    v.channel = {c.planes.left.data(), c.planes.right.data()};
    v.channels = c.channels;
    v.rate = rate;
    v.frames = c.planes.size();
    return v;
}
} // namespace
bool analysePartials(const PadAudio& a, const std::function<bool()>& cancelled) {
    if (!a.source || a.source->partials.ready.load(std::memory_order_acquire))
        return true;
    const auto& c = *a.source;
    auto& slot = c.partials;
    const std::lock_guard making(slot.making);
    if (slot.ready.load(std::memory_order_acquire))
        return true;
    // The analysis asks once a frame, about one every kHopSeconds of the file, which is all it says of how far it is.
    const double seconds =
        std::min(static_cast<double>(c.planes.size()) / a.rate, hba::dsp::partial::kMaxAnalysedSeconds);
    const double frames = std::max(1.0, seconds / hba::dsp::partial::analysis::kHopSeconds);
    double asked = 0;
    auto model = std::make_unique<hba::dsp::PartialModel>();
    slot.progress.store(0, std::memory_order_relaxed);
    const auto result = hba::dsp::analysePartials(fileView(c, a.rate), *model, [&] {
        slot.progress.store(static_cast<float>(std::min(.99, ++asked / frames)), std::memory_order_relaxed);
        return cancelled && cancelled();
    });
    if (result == hba::dsp::PartialAnalysis::cancelled) {
        slot.progress.store(0, std::memory_order_relaxed);
        return false;
    }
    slot.made = std::move(model);
    slot.ready.store(slot.made.get(), std::memory_order_release);
    slot.progress.store(1, std::memory_order_relaxed);
    return true;
}
bool measureSpectrum(const PadAudio& a, const std::function<bool()>& cancelled) {
    if (!a.source || a.source->spectrum.ready.load(std::memory_order_acquire))
        return true;
    const auto& c = *a.source;
    auto& slot = c.spectrum;
    const std::lock_guard making(slot.making);
    if (slot.ready.load(std::memory_order_acquire))
        return true;
    if (cancelled && cancelled())
        return false;
    auto db = std::make_unique<hba::dsp::hit::Cells>();
    if (!c.planes.left.empty() && a.rate > 0) {
        hba::dsp::hit::Cells power{};
        hba::dsp::hit::measure(c.planes.left, c.planes.right, a.rate, static_cast<double>(c.planes.size()) / a.rate,
                               power, nullptr);
        hba::dsp::hit::toDb(power, static_cast<double>(*std::ranges::max_element(power)), *db);
    } else {
        db->fill(hba::dsp::hit::kFloorDb);
    }
    slot.made = std::move(db);
    slot.ready.store(slot.made.get(), std::memory_order_release);
    return true;
}
std::shared_ptr<const hba::dsp::hit::Cells> padSpectrum(const PadAudio& a) {
    if (!a.source)
        return nullptr;
    const auto* made = a.source->spectrum.ready.load(std::memory_order_acquire);
    return made ? std::shared_ptr<const hba::dsp::hit::Cells>(a.source, made) : nullptr;
}
float partialProgress(const PadAudio& a) noexcept {
    if (!a.source)
        return 0;
    return a.source->partials.ready.load(std::memory_order_acquire)
               ? 1.f
               : a.source->partials.progress.load(std::memory_order_relaxed);
}
PartialTracks partialTracks(const PadAudio& a, const std::array<float, hba::core::kSampleFieldCount>& rows,
                            int columns) {
    PartialTracks out;
    if (!a.source || columns <= 0)
        return out;
    const auto& c = *a.source;
    const auto* model = c.partials.ready.load(std::memory_order_acquire);
    out.progress = model ? 1.f : c.partials.progress.load(std::memory_order_relaxed);
    if (!model || model->slots <= 0)
        return out;
    PadPlay p;
    p.rows = rows;
    auto params = partialParams(p);
    params.partials = static_cast<float>(hba::dsp::kPartialLimit);
    params.shift = 0;
    const hba::dsp::PartialView view{model, fileView(c, a.rate)};
    const auto slots = static_cast<std::size_t>(model->slots);
    const auto width = static_cast<std::size_t>(columns);
    out.hz.assign(slots, std::vector<float>(width));
    out.level.assign(slots, std::vector<float>(width));
    std::vector<hba::dsp::PartialPoint> points(slots);
    float loudest = 0;
    for (std::size_t k = 0; k < width; ++k) {
        const double at = (static_cast<double>(k) + .5) / static_cast<double>(width) * static_cast<double>(a.frames);
        const int n = hba::dsp::partialPicture(view, at, params, 1.0, a.rate, points.data(), model->slots);
        for (int j = 0; j < n; ++j) {
            const auto& point = points[static_cast<std::size_t>(j)];
            const auto slot = static_cast<std::size_t>(point.slot);
            const float level = std::max(point.levelL, point.levelR);
            out.hz[slot][k] = point.hz;
            out.level[slot][k] = level;
            loudest = std::max(loudest, level);
        }
    }
    // Slots no column sounds in say nothing to the picture.
    while (!out.hz.empty() && std::ranges::all_of(out.hz.back(), [](float hz) { return !(hz > 0); })) {
        out.hz.pop_back();
        out.level.pop_back();
    }
    if (loudest > 0)
        for (auto& track : out.level)
            for (auto& level : track)
                level /= loudest;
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

// A pad's view of the matrix's sources: its own last hit (velocity, Random and the clock its Motion modulators restart
// on) and every source as it reads them.
struct PadMod {
    ModSourceValues sources{};
    ModConfigs live{};
    hba::dsp::LaneClock clock{};
    hba::core::ModPlayback<MotionTraits> modPlayback{};
    double velocity = 0, random = 0;
    std::uint32_t hits = 0;
    // The source whose voice holds its newest hit, -1 before any.
    int layer = -1;
};

struct Sampler::Impl {
    std::array<Converted, kPads> cache;
    hba::dsp::SampleExchange<Bank> banks;
    hba::dsp::SampleExchange<Controls> beats;
    detail::Resampler converter;
    std::atomic<double> rate{};
    // The rate every voice's engines are sized for; 0 until a valid prepare.
    double sized{};
    std::atomic<Ticket> ticket{}, invalid{};
    std::atomic<unsigned> events{};
    static_assert(std::atomic<float>::is_always_lock_free);
    std::array<std::atomic<float>, kPads> pressed{};
    std::array<std::atomic<float>, kPads> position{};
    unsigned upNextBlock{};
    // Armed by Play; `loose` asks an armed beat to play on its own clock while a host it follows is stopped.
    std::atomic<bool> armed{}, loose{}, halt{}, restart{};
    std::atomic<int> step{-1}, variation{-1};
    static_assert(std::atomic<double>::is_always_lock_free);
    std::atomic<double> tempo{96};
    std::array<Layer, sources> layers;
    std::array<Channel, 17> channels{};
    std::array<Finger, kPads> fingers{};
    std::array<PadPlay, kPads> plays{};
    std::array<Sends, kPads> sends;
    // Mute and solo gate what a pad plays.
    std::array<Ramp, kPads> gates{};
    std::array<Ramp, 2> buses{};
    Ramp main;
    bool matchHits = true, deadline = true;
    // The beat counts four bars so that every chain finds its variation. On its own clock a tempo or swing change
    // rescales what is left of the sounding step, so no step is dropped or doubled.
    double ms = 48, until{}, stepLength{}, stepAt = -1, bpm = 96;
    float swing{};
    bool initial = true, clock = false;
    // Locked to the host, the beat's next step starts at `nextPpq` on the host's clock, and each block places it from
    // the host's own position, so a host's tempo ramps never leave it drifting. `free`: armed and following a stopped
    // host, it plays on its own clock because Play started it so.
    bool following = false, locked = false, free = false;
    double nextPpq = 0;
    // A step this share of a frame or less from a frame is on it: rounding set the two apart.
    static constexpr double kSameFrame = 1e-6;
    static double onFrame(double frames) noexcept HBA_NONBLOCKING {
        const double whole = std::round(frames);
        return std::abs(frames - whole) < kSameFrame ? whole : frames;
    }
    std::size_t tick{};

    // The matrix. Every kTick frames (counted from the first hit out of silence, so a print meets the same ticks as
    // the live hit) the sources move, the routes are summed and every pad's values are read again; a hit reads its
    // own at once.
    static constexpr int kTick = 32;
    ModRoutes routes{};
    float wheel = 0.0f;
    ModCurves curves = defaultModCurves();
    // Whether any route sounds, and whether one reads a source each pad has its own value of.
    bool routed = false, padRoutes = false, modRoutes = false;
    std::array<PadMod, kPads> mods{};
    PadMod none;
    int last = -1, untilTick = 0;
    Params set{}, played{};
    ModSends lastSends{};
    // Frames played; the kit's clock in quarter notes (the host's while it runs) and a free clock in seconds; and the
    // frame they were last moved to.
    double now = 0, ppq = 0, freeSec = 0, moved = 0, hostStart = 0, hostPpq = 0, hostBpm = 0;
    bool hostPlaying = false;
    std::array<float, kPads> peak{};
    Report report{};
    hba::dsp::GrainEngine::Report grainReport{};
    hba::dsp::SpectralEngine::Report spectralReport{};
    // Pads set to Additive whose clips have no model yet, and to Spectral whose clips have no measured spectrum, a bit
    // each, for the worker; each clip is asked for once a bank.
    std::atomic<std::uint32_t> partialAsks{}, spectrumAsks{};
    std::array<const PreparedClip*, kPads> askedPartials{}, askedSpectra{};

    PadMod& view() noexcept HBA_NONBLOCKING { return last >= 0 ? mods[static_cast<std::size_t>(last)] : none; }
    bool sounding(std::size_t i) const noexcept HBA_NONBLOCKING {
        for (const auto& layer : layers)
            if (layer[i].active())
                return true;
        return false;
    }
    double envOf(std::size_t i) const noexcept HBA_NONBLOCKING {
        const auto& m = mods[i];
        if (m.layer < 0)
            return 0;
        const auto& v = layers[static_cast<std::size_t>(m.layer)][i];
        return v.clip() ? v.env.value() : 0;
    }
    // The clocks moved on to `now`.
    void advance() noexcept HBA_NONBLOCKING {
        const double hz = ms * 1000, frames = now - moved;
        moved = now;
        if (!(frames > 0))
            return;
        const double quarters = frames * bpm / 60 / hz, seconds = frames / hz;
        ppq = hostPlaying ? hostPpq + (now - hostStart) * hostBpm / 60 / hz : ppq + quarters;
        freeSec += seconds;
        for (auto& m : mods) {
            m.clock.notePpq += quarters;
            m.clock.noteSec += seconds;
        }
    }
    // A pad's sources now, the Motion modulators run on its clock, and the routes summed for it.
    ModSums run(PadMod& m, double env, ModSends* sent) noexcept HBA_NONBLOCKING {
        auto& src = m.sources;
        for (int k = 0; k < kMacroCount; ++k)
            src[static_cast<std::size_t>(macroSource(k))] =
                std::clamp(static_cast<double>(set[macroParam(k)]), 0.0, 1.0);
        src[static_cast<std::size_t>(ModSource::wheel)] = wheel;
        src[static_cast<std::size_t>(ModSource::vel)] = m.velocity;
        src[static_cast<std::size_t>(ModSource::rnd)] = m.random;
        src[static_cast<std::size_t>(ModSource::env)] = env;
        m.clock.hostPpq = ppq;
        m.clock.freeSec = freeSec;
        m.live = hba::core::runModulators<MotionTraits>(set, routes, curves, m.clock, src, &m.modPlayback);
        return sent ? Matrix::sums(routes, src, *sent) : Matrix::sums(routes, src);
    }
    // The values the pad hit last plays, the kit's own included: the routes summed for its view of the sources.
    void playLast(double env) noexcept HBA_NONBLOCKING {
        const auto sums = run(view(), env, &lastSends);
        played = routed ? Matrix::apply(set, sums) : set;
    }
    // Whether each pad needs the routes summed for its own view of the sources: a route reads a source only a pad has,
    // or a Motion modulator that restarts on each pad's hits.
    bool eachPad() const noexcept HBA_NONBLOCKING {
        if (!routed)
            return false;
        if (padRoutes)
            return true;
        if (!modRoutes)
            return false;
        for (int m = 0; m < kModCount; ++m) {
            const auto mode = static_cast<ModMode>(set.choice(modParam(m, ModField::mode)));
            if (mode == ModMode::retrig || mode == ModMode::oneShot || mode == ModMode::freeRetrig)
                return true;
        }
        return false;
    }
    PadPlay playOf(std::size_t i, bool own) noexcept HBA_NONBLOCKING {
        const double hz = ms * 1000;
        PadPlay out;
        if (!own) {
            out = PadPlay::of(played, i, hz);
        } else {
            const auto sums = run(mods[i], envOf(i), nullptr);
            Params mine = played;
            for (int f = 0; f < kPadFieldCount; ++f) {
                const auto id = padParam(static_cast<int>(i), static_cast<PadField>(f));
                if (modDestFor(id))
                    mine[id] = static_cast<float>(Matrix::moved(set, sums, id));
            }
            out = PadPlay::of(mine, i, hz);
        }
        out.budget = deadline;
        return out;
    }
    // A control tick: every pad's values read again through the routes, and the kit's tempo and swing.
    void control(int ramp) noexcept HBA_NONBLOCKING {
        advance();
        playLast(last >= 0 ? envOf(static_cast<std::size_t>(last)) : 0.0);
        const bool each = eachPad();
        const bool match = set.on(ParamId::matchHits);
        for (std::size_t i = 0; i < kPads; ++i) {
            plays[i] = playOf(i, each && static_cast<int>(i) != last && sounding(i));
            sends[i].route(plays[i], ramp);
            aim(gates[i], audible(set, i) ? 1 : 0, ramp);
            for (auto& layer : layers) {
                auto& finger = fingers[i];
                if (&layer == &layers[midi] && finger.channel && layer[i].clip()) {
                    // Four milliseconds of smoothing at any sample rate, independent of host block size.
                    finger.move(channels, 1 - std::exp(-kTick / (4 * ms)));
                    auto voice = plays[i];
                    finger.current.apply(voice);
                    layer[i].colour(finger.current, static_cast<int>(ms));
                    layer[i].update(voice, ramp, ms);
                } else
                    layer[i].update(plays[i], ramp, ms);
                if (match != matchHits)
                    layer[i].match(match, ramp);
            }
        }
        matchHits = match;
        for (std::size_t j = 0; j < 2; ++j)
            aim(buses[j], busGain(played, j), ramp);
        retime(bpm, std::clamp(played[ParamId::swing], 0.f, 1.f));
    }
    // The beat at a new tempo or swing. On its own clock, what is left of the sounding step is rescaled. Locked to the
    // host, a new swing moves the next step to its place on the host's grid. A step that puts behind the host sounds on
    // the next frame: late once, as leaving it out would lose a hit the player set. Tempo moves at the block it
    // arrives in, swing at the tick its routes move it.
    void retime(double beat, float shuffle) noexcept HBA_NONBLOCKING {
        tempo.store(beat, std::memory_order_relaxed);
        if (clock && (beat != bpm || shuffle != swing)) {
            const double quarter = ms * 60000. / beat;
            const double next = quarter * stepBeats(static_cast<std::size_t>(step.load()), shuffle);
            if (locked && shuffle != swing) {
                // Only the second step of a pair swings.
                if (tick % 2) {
                    const double place = std::floor(nextPpq / .5) * .5 + stepBeats(0, shuffle);
                    until = onFrame(until + (place - nextPpq) * quarter);
                    nextPpq = place;
                }
            } else if (stepLength > 0)
                until *= next / stepLength;
            if (stepLength > 0)
                stepLength = next;
        }
        bpm = beat;
        swing = shuffle;
    }
    int ramp() const noexcept HBA_NONBLOCKING { return initial || idle() ? 0 : static_cast<int>(ms * 3); }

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
    void trigger(Source source, std::size_t i, float velocity, int channel = 0) noexcept HBA_NONBLOCKING {
        const auto& b = banks.current();
        if (i >= kPads || b.id <= invalid.load() || !b.clips[i] || !(velocity > 0 && velocity <= 1))
            return;
        if (beats.current().expected[i] != b.keys[i])
            return;
        const bool silent = idle(), quiet = !sounding(i);
        if (silent)
            untilTick = 0;
        advance();
        auto& m = mods[i];
        if (last != static_cast<int>(i) && (quiet || !eachPad()))
            m.modPlayback = view().modPlayback;
        const auto hit = m.hits++;
        m.velocity = velocity;
        m.random = static_cast<double>(hitHash(i, hit, 2)) / 2147483647.5 - 1;
        m.clock.notePpq = m.clock.noteSec = 0;
        m.clock.releasePpq = -1;
        m.clock.seed = hitHash(i, hit, 1);
        m.layer = static_cast<int>(source);
        last = static_cast<int>(i);
        // The hit reads its values at once, from its own velocity and Random, its envelope at rest.
        playLast(0);
        plays[i] = PadPlay::of(played, i, ms * 1000);
        plays[i].budget = deadline;
        sends[i].route(plays[i], quiet ? 0 : ramp());
        auto& layer = layers[source];
        // A choke group silences its other pads within the same source.
        if (const auto group = set.choice(padParam(static_cast<int>(i), PadField::choke)))
            for (std::size_t j = 0; j < kPads; ++j)
                if (j != i && set.choice(padParam(static_cast<int>(j), PadField::choke)) == group)
                    layer[j].fade(ms);
        auto voice = plays[i];
        if (source == midi) {
            auto& finger = fingers[i];
            finger = {.channel = channel, .down = channel != 0};
            if (channel) {
                finger.move(channels, 1);
                finger.current.apply(voice);
            }
        }
        layer[i].start(*b.clips[i], voice, velocity, ms, matchHits, m.clock.seed,
                       channel ? &fingers[i].current : nullptr);
    }
    // A key up: the voice it struck releases, and the pad's Motion modulators with it when that was its newest hit.
    void up(Source source, std::size_t i) noexcept HBA_NONBLOCKING {
        layers[source][i].off(source == midi ? fingers[i].lift : 0.f);
        auto& m = mods[i];
        if (m.layer == static_cast<int>(source) && m.clock.releasePpq < 0) {
            advance();
            m.clock.releasePpq = m.clock.notePpq;
        }
    }
    // The matrix's Random restarts, and every pad's count of hits with it.
    void restartHits() noexcept HBA_NONBLOCKING {
        for (auto& m : mods)
            m.hits = 0;
    }
    void sound() noexcept HBA_NONBLOCKING {
        const auto& beat = beats.current().beat;
        const auto t = tick % kSteps;
        const auto v = variationAt(beat.chain, tick / kSteps);
        step = static_cast<int>(t);
        variation = static_cast<int>(v);
        tick = (tick + 1) % (kSteps * 4);
        stepAt = now;
        stepLength = ms * 60000. / bpm * stepBeats(t, swing);
        until += stepLength;
        nextPpq += stepBeats(t, swing);
        for (std::size_t i = 0; i < kPads; ++i)
            up(beatClock, i);
        const auto& rows = beat.patterns[v].steps;
        for (std::size_t i = 0; i < kPads; ++i)
            if (const auto velocity = rows[i][t])
                trigger(beatClock, i, static_cast<float>(velocity) / 127.f);
    }
    // The first step at or after `at` on the host's clock, sixteen to a bar of four quarter notes counted from its
    // zero, becomes the next to sound. This frame is the first after a step less than a frame behind it. One already
    // under way when the host starts or jumps is not played.
    void align(double at) noexcept HBA_NONBLOCKING {
        const double behind = (1 - kSameFrame) * bpm / (ms * 60000.);
        const double pair = std::floor(at / .5), first = pair * .5, second = first + stepBeats(0, swing);
        auto index = static_cast<std::int64_t>(pair) * 2;
        nextPpq = first;
        if (at >= second + behind) {
            index += 2;
            nextPpq = first + .5;
        } else if (at >= first + behind) {
            index += 1;
            nextPpq = second;
        }
        constexpr auto steps = static_cast<std::int64_t>(kSteps * 4);
        tick = static_cast<std::size_t>((index % steps + steps) % steps);
        stepLength = 0;
    }
    // Locked to the host, the frames until the next step from where the host is now, below zero for a step the host
    // passed after the last block's last frame, which sounds at once. A host outside `from` to `reach`, all it can have
    // played since that block, jumped (a loop, a locate) and places the beat again.
    void follow(double at, double from, double reach) noexcept HBA_NONBLOCKING {
        if (!locked || at < from || at > reach)
            align(at);
        until = onFrame((nextPpq - at) * ms * 60000. / bpm);
    }
    void askAnalyses(bool pulled) noexcept HBA_NONBLOCKING {
        const auto& b = banks.current();
        for (std::size_t i = 0; i < kPads; ++i) {
            if (pulled)
                askedPartials[i] = askedSpectra[i] = nullptr;
            const auto* clip = b.clips[i].get();
            if (!clip)
                continue;
            const auto engine = padEngine(set, static_cast<int>(i));
            if (engine == PadEngine::additive && clip != askedPartials[i] &&
                !clip->partials.ready.load(std::memory_order_acquire)) {
                askedPartials[i] = clip;
                partialAsks.fetch_or(1u << i, std::memory_order_relaxed);
            }
            if (engine == PadEngine::spectral && clip != askedSpectra[i] &&
                !clip->spectrum.ready.load(std::memory_order_acquire)) {
                askedSpectra[i] = clip;
                spectrumAsks.fetch_or(1u << i, std::memory_order_relaxed);
            }
        }
    }
    // The grains the pad's voice plays, where they read on the file as it lies: the engine reads a reversed pad's
    // file backwards, so its grains' positions are the file's own.
    void reportGrains(std::size_t i, const Voice& v) noexcept HBA_NONBLOCKING {
        static_assert(static_cast<std::size_t>(hba::dsp::kGrainMaxTaps) == kReportTaps);
        v.engines.granular.report(grainReport);
        const auto n = std::min(static_cast<std::size_t>(std::max(0, grainReport.count)), kReportGrains);
        // The engine tells where a grain reads next and what it has left from there, but its gain and age at the
        // sample it sounded last: one sample's read back (the pitch the seam plays, the clip being at the output's
        // rate), all four tell of the same sample, from which a picture draws the window whole.
        const double frames = v.span.frames, hz = ms * 1000, read = (v.span.reverse ? -1 : 1) * v.seam.pitch;
        for (std::size_t k = 0; k < n; ++k) {
            const auto& g = grainReport.grains[k];
            report.grains[i][k] = {.at = static_cast<float>((g.position - read) / frames),
                                   .seconds = static_cast<float>((g.span + read) / hz),
                                   .level = g.level,
                                   .age = g.age,
                                   .taper = static_cast<std::uint8_t>(g.taper),
                                   .tap = g.tap};
        }
        report.grainCount[i] = static_cast<std::uint8_t>(n);
        // Each tap's share of the Density the voice plays, held to the engine's range: the voice's own, which a route
        // from its hit's velocity or Random moves apart from the kit's.
        const double asked =
            std::clamp(row(v.play, SampleField::density), hba::dsp::kGrainDensityMin, hba::dsp::kGrainDensityMax);
        for (std::size_t k = 0; k < kReportTaps; ++k)
            report.tapShare[i][k] = static_cast<float>(
                hba::dsp::grainTapShare(static_cast<double>(grainReport.density[k]), asked, grainReport.waiting[k]));
    }
    // The newest frame the pad's voice sounds, band by band.
    void reportSpectrum(std::size_t i, const Voice& v) noexcept HBA_NONBLOCKING {
        static_assert(static_cast<std::size_t>(hba::dsp::SpectralEngine::kReportBands) == kReportBands);
        v.engines.spectral.report(spectralReport);
        report.spectralLevel[i] = spectralReport.level;
        report.spectralLive[i] = true;
    }
    void fillReport() noexcept HBA_NONBLOCKING {
        auto& t = report;
        for (std::size_t i = 0; i < t.played.size(); ++i) {
            const auto id = static_cast<ParamId>(i);
            const auto dest = modDestFor(id);
            const double value = static_cast<double>(played[id]);
            t.played[i] = static_cast<float>(dest ? hba::core::displayValue(modDestInfo(*dest), value) : value);
        }
        const auto& v = view();
        for (std::size_t s = 0; s < t.source.size(); ++s)
            t.source[s] = static_cast<float>(v.sources[s]);
        t.route = lastSends;
        for (int m = 0; m < kModCount; ++m) {
            const auto mi = static_cast<std::size_t>(m);
            const auto time = hba::dsp::resolveLaneTime(v.live, m);
            t.modTime[mi] = time;
            t.modPhase[mi] = static_cast<float>(hba::dsp::resolveLanePhase(v.live, m, v.clock));
            t.modSend[mi] = static_cast<float>(v.sources[static_cast<std::size_t>(modulatorSource(m))]);
            t.modClock[mi] = time.mode == ModMode::freeRun      ? v.clock.freeSec
                             : time.mode == ModMode::freeRetrig ? v.clock.noteSec
                             : time.mode == ModMode::sync       ? v.clock.hostPpq
                                                                : v.clock.notePpq;
        }
        for (std::size_t i = 0; i < kPads; ++i) {
            t.padPosition[i] = position[i].load(std::memory_order_relaxed);
            t.padLevel[i] = peak[i];
            peak[i] = 0;
        }
        t.lastPad = last;
        t.step = step.load(std::memory_order_relaxed);
        t.variation = variation.load(std::memory_order_relaxed);
        t.bpm = bpm;
        t.ppq = ppq;
        t.playing = clock;
        t.armed = armed.load(std::memory_order_relaxed);
        t.withHost = clock && locked;
        t.sounding = clock || !idle();
        t.hostPlaying = hostPlaying;
    }
    void addToImpl(float* l, float* r, int frames, float gain, const AuxOutputs* aux) noexcept HBA_NONBLOCKING;
};
Sampler::Sampler() : impl_(std::make_unique<Impl>()) { reset(); }
Sampler::~Sampler() = default;
void Sampler::prepare(double rate) {
    auto& a = *impl_;
    if (!detail::validRate(rate))
        rate = 0;
    if (a.rate.exchange(rate) != rate)
        reset();
    a.ms = rate / 1000;
    // Granular's attack tracks grow with the rate. A host that prepares again at the rate it had keeps them; one at a
    // new rate has every voice silenced above before they are made again.
    if (rate > 0 && rate != a.sized) {
        for (auto& layer : a.layers)
            for (auto& v : layer)
                v.engines.prepare(rate);
        a.sized = rate;
    }
}
void Sampler::reset() noexcept HBA_NONBLOCKING {
    impl_->invalid = ++impl_->ticket;
    suspend();
}
void Sampler::suspend() noexcept HBA_NONBLOCKING {
    auto& a = *impl_;
    a.channels = {};
    a.fingers = {};
    for (auto& layer : a.layers)
        for (auto& v : layer)
            v.clear();
    for (auto& pos : a.position)
        pos = -1;
    for (auto& s : a.sends)
        s.resetOutputs();
    a.initial = true;
    a.events = 0;
    a.upNextBlock = 0;
    a.restartHits();
    // A host preparing again keeps the beat armed.
    a.clock = a.locked = a.free = false;
    a.step = a.variation = -1;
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
        rendered->channels = sound.right.empty() || std::ranges::equal(sound.left, sound.right) ? 1 : 2;
        auto& planes = rendered->planes;
        const auto frames = rendered->audio.size();
        planes.left.resize(frames);
        planes.right.resize(frames);
        for (std::size_t n = 0; n < frames; ++n) {
            const auto f = rendered->audio[n];
            planes.left[n] = f.left;
            planes.right[n] = f.right;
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
    a.restart = true;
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
    impl_->events = 0;
    impl_->halt = true;
}
void Sampler::preview(std::size_t i, bool down, float velocity) {
    if (i >= kPads)
        return;
    if (down)
        impl_->pressed[i].store(std::isfinite(velocity) ? std::clamp(velocity, 0.f, 1.f) : 1.f,
                                std::memory_order_relaxed);
    // One atomic word preserves the order of a whole tap across a block boundary.
    const unsigned bit = 1u << i, up = bit << kPads;
    auto events = impl_->events.load();
    while (!impl_->events.compare_exchange_weak(events, down ? ((events & ~up) | bit) : (events | up))) {
    }
}
void Sampler::stop() {
    impl_->armed = false;
    impl_->events = 0;
    impl_->halt = true;
}
void Sampler::beat(bool play) {
    impl_->loose = play;
    impl_->armed = play;
}
void Sampler::arm(bool armed) {
    impl_->loose = false;
    impl_->armed = armed;
}
bool Sampler::running() const { return impl_->armed; }
int Sampler::step() const { return impl_->step; }
int Sampler::variation() const { return impl_->variation; }
double Sampler::tempo() const { return impl_->tempo; }
double Sampler::stepStart() const { return impl_->stepAt; }
float Sampler::position(std::size_t pad) const {
    return pad < kPads ? impl_->position[pad].load(std::memory_order_relaxed) : -1.f;
}
// Hosts send CC 120 and 123 when their transport stops, so a beat following the host stays armed for its next start;
// one playing on its own clock stops.
void Sampler::panic() noexcept HBA_NONBLOCKING {
    auto& a = *impl_;
    a.channels = {};
    a.fingers = {};
    a.fade();
    if (!a.following)
        a.armed = false;
    a.clock = a.locked = a.free = false;
    a.step = a.variation = -1;
}
void Sampler::setDeadline(bool deadline) noexcept HBA_NONBLOCKING { impl_->deadline = deadline; }
void Sampler::setRoutes(const ModRoutes& routes) noexcept HBA_NONBLOCKING {
    auto& a = *impl_;
    a.routes = routes;
    a.routed = a.padRoutes = a.modRoutes = false;
    for (const auto& r : routes) {
        if (r.source == ModSource::off || r.amount == 0)
            continue;
        a.routed = true;
        for (const auto s : {r.source, r.via}) {
            a.padRoutes |= isPadSource(s);
            a.modRoutes |= s >= ModSource::mod1 && s <= ModSource::mod4;
        }
    }
}
void Sampler::setModCurves(const ModCurves& curves) noexcept HBA_NONBLOCKING { impl_->curves = curves; }
const Report& Sampler::report() const noexcept HBA_NONBLOCKING { return impl_->report; }
AnalysisAsks Sampler::takeAnalysisAsks() {
    return {impl_->partialAsks.exchange(0, std::memory_order_relaxed),
            impl_->spectrumAsks.exchange(0, std::memory_order_relaxed)};
}
void Sampler::makeModels() {
    auto& a = *impl_;
    const auto& b = a.banks.current();
    for (std::size_t i = 0; i < kPads; ++i)
        if (const auto& clip = b.clips[i]; clip && padEngine(a.set, static_cast<int>(i)) == PadEngine::additive)
            analysePartials({clip, clip->planes.size(), a.ms * 1000});
}
bool Sampler::analysisAsked() const noexcept HBA_NONBLOCKING {
    return (impl_->partialAsks.load(std::memory_order_relaxed) | impl_->spectrumAsks.load(std::memory_order_relaxed)) !=
           0;
}
void Sampler::setWheel(float wheel, float macro1) noexcept HBA_NONBLOCKING {
    impl_->wheel = wheel;
    impl_->set[macroParam(0)] = macro1;
}
void Sampler::begin(const Params& set, bool offline, const HostClock& host) noexcept HBA_NONBLOCKING {
    auto& a = *impl_;
    if (offline) {
        a.clock = a.locked = a.free = false;
        a.step = a.variation = -1;
        a.events = 0;
        a.upNextBlock = 0;
        for (auto source : {mouse, beatClock})
            for (auto& v : a.layers[source])
                v.clear();
    }
    if (a.halt.exchange(false)) {
        a.fade();
        a.clock = a.locked = a.free = false;
        a.step = a.variation = -1;
    }
    const bool pulled = a.banks.pull();
    if (pulled) {
        const auto& bank = a.banks.current();
        for (auto& layer : a.layers)
            for (std::size_t i = 0; i < kPads; ++i) {
                auto& v = layer[i];
                if (v.clip() && v.clip() != bank.clips[i].get())
                    v.fade(a.ms);
            }
    }
    (void)a.beats.pull();
    a.advance();
    a.set = set;
    a.askAnalyses(pulled);
    if (a.restart.exchange(false))
        a.restartHits();
    // The host's clock from where it is now; its start restarts Random.
    if (host.playing && !a.hostPlaying)
        a.restartHits();
    a.hostPlaying = host.playing;
    a.hostBpm = host.bpm;
    const double from = a.hostPpq, played = a.now - a.hostStart, before = a.bpm;
    if (host.playing) {
        a.hostStart = a.now;
        a.hostPpq = a.ppq = host.ppq;
    }
    a.retime(set.on(ParamId::followHost) && host.bpm > 0 ? std::clamp(host.bpm, 20., 400.)
                                                         : static_cast<double>(set[ParamId::tempo]),
             a.swing);
    if (a.initial)
        a.control(0);
    if (offline)
        return;
    const unsigned events = a.events.exchange(0);
    const unsigned downs = events & ((1u << kPads) - 1), ups = events >> kPads;
    for (std::size_t i = 0; i < kPads; ++i) {
        if (downs & (1u << i))
            a.trigger(mouse, i, a.pressed[i].load(std::memory_order_relaxed));
        else if ((ups | a.upNextBlock) & (1u << i))
            a.up(mouse, i);
    }
    a.upNextBlock = downs & ups;
    // Armed, the beat plays on its own clock without a host to follow; following one, it plays while the host runs,
    // or while it is stopped when Play started it so, until the host starts.
    const bool armed = a.armed.load(std::memory_order_relaxed);
    a.following = set.on(ParamId::followHost) && host.present;
    if (a.loose.exchange(false) && armed)
        a.free = true;
    if (!armed || (a.following && host.playing))
        a.free = false;
    const bool run = armed && (!a.following || host.playing || a.free);
    const bool lock = run && a.following && host.playing;
    if (!run && a.clock) {
        // Disarmed, the beat's voices fade at once; the host stopping lets them release as a step ends them.
        for (std::size_t i = 0; i < kPads; ++i)
            if (armed)
                a.up(beatClock, i);
            else
                a.layers[beatClock][i].fade(a.ms);
        a.clock = false;
        a.step = a.variation = -1;
    }
    if (run && !a.clock) {
        a.clock = true;
        a.until = a.stepLength = 0;
        a.tick = 0;
        a.locked = false;
        a.restartHits();
        if (!a.hostPlaying)
            a.ppq = 0;
    }
    // Its tempo may have moved anywhere in the last block, and its position may be rounded to a frame.
    if (lock)
        a.follow(host.ppq, from, from + (played + 1) * std::max(before, a.bpm) / (a.ms * 60000.));
    a.locked = lock;
}
void Sampler::noteOn(std::size_t i, float velocity, int channel) noexcept HBA_NONBLOCKING {
    if (channel >= 0 && channel <= 16)
        impl_->trigger(midi, i, velocity, channel);
}
void Sampler::noteOff(std::size_t i, int channel, float lift) noexcept HBA_NONBLOCKING {
    auto& a = *impl_;
    if (i >= kPads || channel != a.fingers[i].channel)
        return;
    auto& f = a.fingers[i];
    if (channel) {
        if (!f.down)
            return;
        f.down = false;
        f.lift = std::clamp(lift, 0.f, 1.f);
        f.sustained = a.channels[1].pedal || a.channels[static_cast<std::size_t>(channel)].pedal;
        if (f.sustained)
            return;
    }
    a.up(midi, i);
}
void Sampler::bend(int channel, float semitones) noexcept HBA_NONBLOCKING {
    if (channel >= 1 && channel <= 16)
        impl_->channels[static_cast<std::size_t>(channel)].touch.bend = std::clamp(semitones, -48.f, 48.f);
}
void Sampler::slide(int channel, float bipolar) noexcept HBA_NONBLOCKING {
    if (channel >= 1 && channel <= 16)
        impl_->channels[static_cast<std::size_t>(channel)].touch.slide = std::clamp(bipolar, -1.f, 1.f);
}
void Sampler::pressure(int channel, float amount) noexcept HBA_NONBLOCKING {
    if (channel >= 1 && channel <= 16)
        impl_->channels[static_cast<std::size_t>(channel)].touch.pressure = std::clamp(amount, 0.f, 1.f);
}
void Sampler::pressure(int channel, std::size_t pad, float amount) noexcept HBA_NONBLOCKING {
    if (pad < kPads && impl_->fingers[pad].channel == channel)
        impl_->fingers[pad].poly = std::clamp(amount, 0.f, 1.f);
}
void Sampler::sustain(int channel, bool down) noexcept HBA_NONBLOCKING {
    if (channel < 1 || channel > 16)
        return;
    auto& a = *impl_;
    a.channels[static_cast<std::size_t>(channel)].pedal = down;
    if (!down && !a.channels[1].pedal)
        for (std::size_t i = 0; i < kPads; ++i) {
            auto& f = a.fingers[i];
            if (f.sustained && !a.channels[static_cast<std::size_t>(f.channel)].pedal) {
                f.sustained = false;
                a.up(midi, i);
            }
        }
}
void Sampler::resetControllers(int channel) noexcept HBA_NONBLOCKING {
    if (channel < 1 || channel > 16)
        return;
    impl_->channels[static_cast<std::size_t>(channel)].touch = {};
    for (auto& f : impl_->fingers)
        if (f.channel == channel)
            f.poly = 0;
    sustain(channel, false);
}
void Sampler::stopMidi(int channel) noexcept HBA_NONBLOCKING {
    auto& a = *impl_;
    if (channel < 0 || channel > 16)
        return;
    if (channel <= 1)
        a.channels = {};
    else
        a.channels[static_cast<std::size_t>(channel)] = {};
    for (std::size_t i = 0; i < kPads; ++i)
        if (channel <= 1 || a.fingers[i].channel == channel) {
            a.layers[midi][i].fade(a.ms);
            a.up(midi, i);
            a.fingers[i] = {};
        }
}
void Sampler::addTo(float* l, float* r, int frames, float gain) noexcept HBA_NONBLOCKING {
    impl_->addToImpl(l, r, frames, gain, nullptr);
}
void Sampler::addTo(float* l, float* r, int frames, float gain, const AuxOutputs& aux) noexcept HBA_NONBLOCKING {
    impl_->addToImpl(l, r, frames, gain, &aux);
}
void Sampler::Impl::addToImpl(float* l, float* r, int frames, float gain,
                              const AuxOutputs* aux) noexcept HBA_NONBLOCKING {
    auto& a = *this;
    if (a.initial || a.idle())
        a.main.snap(gain);
    else if (a.main.target != gain)
        a.main.to(gain, static_cast<int>(a.ms * 3));
    a.initial = false;
    if (!a.clock && a.idle()) {
        // At rest the sources still move, for the editor, and the next hit starts the ticks again.
        a.now += frames;
        a.control(0);
        a.untilTick = 0;
        a.fillReport();
        return;
    }
    for (int n = 0; n < frames; ++n) {
        if (a.clock) {
            if (a.until <= 0)
                a.sound();
            --a.until;
        }
        if (a.untilTick <= 0) {
            a.control(a.ramp());
            a.untilTick = Impl::kTick;
        }
        --a.untilTick;
        const float level = static_cast<float>(a.main.next());
        const std::array<float, 2> amount{level * static_cast<float>(a.buses[0].next()),
                                          level * static_cast<float>(a.buses[1].next())};
        std::array<Frame, 2> groups{};
        const auto play = [&](std::size_t output, Frame x) noexcept HBA_NONBLOCKING {
            if (output > 0 && aux != nullptr)
                if (const auto& dst = (*aux)[output - 1]; dst.left != nullptr && dst.right != nullptr) {
                    dst.left[n] += x.left;
                    dst.right[n] += x.right;
                    return;
                }
            l[n] += x.left;
            r[n] += x.right;
        };
        for (std::size_t i = 0; i < kPads; ++i) {
            Frame f;
            bool heard = false;
            for (auto& layer : a.layers) {
                auto& v = layer[i];
                if (!v.active())
                    continue;
                heard = true;
                const auto sample = v.next();
                f.left += sample.left;
                f.right += sample.right;
            }
            const auto gate = static_cast<float>(a.gates[i].next());
            // A silent pad's sends stay where they are: its next hit places them at once.
            if (!heard)
                continue;
            f.left *= gate;
            f.right *= gate;
            auto& s = a.sends[i];
            float& loudest = a.peak[i];
            Frame mix{};
            for (std::size_t j = 0; j < 2; ++j) {
                const float sl = f.left * static_cast<float>(s.left[j].next());
                const float sr = f.right * static_cast<float>(s.right[j].next());
                loudest = std::max(loudest, std::max(std::abs(sl), std::abs(sr)));
                if (s.settled == 0) {
                    groups[j].left += sl;
                    groups[j].right += sr;
                } else {
                    mix.left += sl * amount[j];
                    mix.right += sr * amount[j];
                }
            }
            if (s.settled > 0)
                play(static_cast<std::size_t>(s.settled), mix);
            else if (s.settled < 0) {
                for (std::size_t o = 0; o < s.outs.size(); ++o)
                    if (const auto w = static_cast<float>(s.outs[o].next()); w != 0.0f)
                        play(o, {mix.left * w, mix.right * w});
                s.settle();
            }
        }
        for (std::size_t j = 0; j < 2; ++j) {
            l[n] += groups[j].left * amount[j];
            r[n] += groups[j].right * amount[j];
        }
        a.now += 1;
    }
    // Where the newest hit reads: the one with the least of its region played; and its grains while Granular plays it.
    for (std::size_t i = 0; i < kPads; ++i) {
        const Voice* newest = nullptr;
        double youngest = kEndless;
        for (const auto& layer : a.layers) {
            const auto& v = layer[i];
            if (!v.clip())
                continue;
            if (const double elapsed = v.head() - v.span.first * v.span.frames; elapsed < youngest) {
                youngest = elapsed;
                newest = &v;
            }
        }
        a.report.grainCount[i] = 0;
        for (auto& share : a.report.tapShare[i])
            share = 1;
        a.report.spectralLive[i] = false;
        if (newest && newest->granular())
            a.reportGrains(i, *newest);
        if (newest && newest->spectral())
            a.reportSpectrum(i, *newest);
        a.position[i].store(newest ? static_cast<float>(newest->onFile() / newest->span.frames) : -1.f,
                            std::memory_order_relaxed);
    }
    a.fillReport();
}

namespace {
// A print plays off the audio thread, so it makes the models its Additive pads ask for before it plays them.
void makeAsked(Sampler& sampler, const KitAudio& kit, const std::function<bool()>& cancelled) {
    const auto asked = sampler.takeAnalysisAsks().partials;
    for (std::size_t i = 0; i < kPads; ++i)
        if (asked & (1u << i))
            analysePartials(kit[i], cancelled);
}
bool stopped(const std::function<bool()>& cancelled) { return cancelled && cancelled(); }
} // namespace
std::vector<float> renderPad(const PadAudio& a, const Params& params, std::size_t pad, const Modulation& mod,
                             const std::function<bool()>& cancelled) {
    std::vector<float> out;
    if (pad >= kPads || !a.source || a.source->planes.left.empty() || !(a.rate > 0))
        return out;
    Sampler sampler;
    sampler.prepare(a.rate);
    sampler.setDeadline(false);
    KitAudio kit{};
    kit[pad] = a;
    if (!sampler.adopt(kit, {}))
        return out;
    auto set = printed(params);
    for (int i = 0; i < kPadCount; ++i)
        set[padParam(i, PadField::mute)] = set[padParam(i, PadField::solo)] = 0;
    sampler.setRoutes(printedRoutes(mod.routes));
    sampler.setModCurves(mod.curves);
    sampler.setWheel(mod.wheel, set[macroParam(0)]);
    sampler.begin(set);
    makeAsked(sampler, kit, cancelled);
    sampler.noteOn(pad, 1);
    const auto keyUp = regionFrames(a, params, pad);
    // A print is at most ten minutes long.
    const auto limit = static_cast<std::size_t>(a.rate * 600);
    constexpr std::size_t block = 64;
    std::array<float, block> l{}, r{};
    for (std::size_t at = 0; at < limit;) {
        if (stopped(cancelled))
            return {};
        auto n = std::min(block, limit - at);
        if (at < keyUp)
            n = std::min(n, keyUp - at);
        l.fill(0);
        r.fill(0);
        sampler.addTo(l.data(), r.data(), static_cast<int>(n), 1);
        for (std::size_t k = 0; k < n; ++k) {
            out.push_back(l[k]);
            out.push_back(r[k]);
        }
        at += n;
        if (at == keyUp)
            sampler.noteOff(pad);
        if (!sampler.report().sounding)
            break;
    }
    // It ends where the hit falls silent within the block it ended in.
    for (std::size_t k = 0; k < block && out.size() >= 2 && out[out.size() - 1] == 0 && out[out.size() - 2] == 0; ++k)
        out.resize(out.size() - 2);
    return out;
}

namespace {
// The beat's chain played twice, the first pass letting every tail and the matrix reach the loop's start; empty when
// there is nothing to play or it is stopped.
struct Passes {
    std::vector<float> l, r;
    // Every step that started, in the order they did, each `beats` counted from the second pass's start.
    std::vector<BeatStep> steps;
};
Passes playPasses(const KitAudio& audio, const SoundKeys& keys, const Params& params, const Beat& beat, double bpm,
                  double rate, const Modulation& mod, const std::function<bool()>& cancelled) {
    Passes out;
    const auto pass = chainFrames(beat.chain, bpm, rate);
    if (!pass)
        return out;
    Sampler sampler;
    sampler.prepare(rate);
    sampler.setDeadline(false);
    if (!sampler.adopt(audio, keys))
        return out;
    const bool grid = params.on(ParamId::followHost);
    auto set = printed(params);
    set[ParamId::followHost] = 1;
    sampler.setRoutes(printedRoutes(mod.routes));
    sampler.setModCurves(mod.curves);
    sampler.setWheel(mod.wheel, set[macroParam(0)]);
    sampler.controls(beat, keys);
    sampler.beat(true);
    out.l.resize(2 * pass);
    out.r.resize(2 * pass);
    // Shorter than any step, so each is seen to start.
    const auto block = std::clamp<std::size_t>(static_cast<std::size_t>(rate / 80), 1, 512);
    double started = sampler.stepStart();
    for (std::size_t at = 0; at < out.l.size();) {
        const auto n = std::min(block, out.l.size() - at);
        if (stopped(cancelled))
            return {};
        sampler.begin(set, false, {bpm, static_cast<double>(at) * bpm / (60 * rate), grid, grid});
        makeAsked(sampler, audio, cancelled);
        sampler.addTo(out.l.data() + at, out.r.data() + at, static_cast<int>(n), 1);
        if (const double start = sampler.stepStart(); start != started) {
            started = start;
            out.steps.push_back({static_cast<std::size_t>(sampler.variation()),
                                 static_cast<std::size_t>(sampler.step()),
                                 (start - static_cast<double>(pass)) * bpm / (60 * rate)});
        }
        at += n;
    }
    return out;
}
// The steps of the pass kept, the one after the first. A step starts on the first frame after its place, and a pass on
// the nearest to its own.
std::vector<BeatStep> stepsKept(std::vector<BeatStep> steps, Chain chain, double bpm, double rate) {
    const double edge = 2 * bpm / (60 * rate), end = static_cast<double>(4 * chainBars(chain)) - edge;
    std::erase_if(steps, [&](const BeatStep& s) { return s.beats < -edge || s.beats >= end; });
    for (auto& s : steps)
        s.beats = std::max(0.0, s.beats);
    return steps;
}
} // namespace

std::vector<float> renderBeat(const KitAudio& audio, const SoundKeys& keys, const Params& params, const Beat& beat,
                              double bpm, double rate, const Modulation& mod, const std::function<bool()>& cancelled,
                              std::vector<BeatStep>* steps) {
    auto played = playPasses(audio, keys, params, beat, bpm, rate, mod, cancelled);
    if (steps)
        *steps = stepsKept(std::move(played.steps), beat.chain, bpm, rate);
    const auto pass = played.l.size() / 2;
    std::vector<float> out(2 * pass);
    for (std::size_t n = 0; n < pass; ++n) {
        out[2 * n] = played.l[pass + n];
        out[2 * n + 1] = played.r[pass + n];
    }
    return out;
}
bool swingIsPlayed(const Modulation& mod) noexcept {
    const auto still = [](ModSource s) {
        return s == ModSource::off || s == ModSource::wheel ||
               (s >= macroSource(0) && s <= macroSource(kMacroCount - 1));
    };
    return std::ranges::any_of(mod.routes, [&](const ModRoute& r) {
        return r.source != ModSource::off && r.amount != 0 && r.dest == modDestFor(ParamId::swing) &&
               !(still(r.source) && still(r.via));
    });
}
std::vector<BeatStep> beatSteps(const KitAudio& audio, const SoundKeys& keys, const Params& params, const Beat& beat,
                                double bpm, double rate, const Modulation& mod) {
    if (swingIsPlayed(mod))
        return stepsKept(playPasses(audio, keys, params, beat, bpm, rate, mod, {}).steps, beat.chain, bpm, rate);
    std::vector<BeatStep> out;
    auto sources = restingSources(params);
    sources[static_cast<std::size_t>(ModSource::wheel)] = mod.wheel;
    const float swing = std::clamp(Matrix::apply(params, Matrix::sums(mod.routes, sources))[ParamId::swing], 0.f, 1.f);
    for (std::size_t bar = 0; bar < chainBars(beat.chain); ++bar) {
        double beats = static_cast<double>(4 * bar);
        for (std::size_t t = 0; t < kSteps; ++t) {
            out.push_back({variationAt(beat.chain, bar), t, beats});
            beats += stepBeats(t, swing);
        }
    }
    return out;
}
} // namespace kd
