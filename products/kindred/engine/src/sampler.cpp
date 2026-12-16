// SPDX-License-Identifier: AGPL-3.0-or-later
#include "kd/sampler.h"
#include "kd/hit_level.h"
#include "convert.h"
#include <hba/dsp/control.h>
#include <hba/dsp/extrema_ola.h>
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
    out.stretch = padStretch(p, i);
    out.start = v(PadField::start);
    out.loop = v(PadField::loop);
    out.end = v(PadField::end);
    out.fade = std::max(0.0, v(PadField::fade)) * ms;
    out.sustain = std::clamp(v(PadField::sustain), 0.0, 1.0);
    out.times = {std::max(0.0, v(PadField::attack)) * ms, std::max(0.0, v(PadField::hold)) * ms,
                 std::max(0.0, v(PadField::decay)) * ms, std::max(1.0, v(PadField::release) * ms), ms};
    out.mode = padMode(p, i);
    out.time = timeMode(p, i);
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
using detail::PreparedClip;
using hba::dsp::Ramp;
using Ticket = std::uint64_t;

// Stretch's grains: 40 ms, each fading out over its second half while the next, laid where the time head is and
// moved within 12 ms onto the waveform playing, fades in. Shorter grains smear a hit's body less; longer ones keep a
// pitched sound's tone.
constexpr double kGrainMs = 40, kGrainFade = .5, kSearchMs = 12, kMinGrain = 8;
constexpr std::size_t kReaders = 8;
constexpr double kEndless = std::numeric_limits<double>::infinity();

// The raised-cosine fade, 0 at x = 0 to 1 at x = 1: rise(x) + rise(1 - x) = 1, so a fade in under a fade out of the
// same length keeps the level.
double rise(double x) noexcept HBA_NONBLOCKING {
    return .5 - .5 * std::cos(std::numbers::pi * std::clamp(x, 0.0, 1.0));
}

double blackmanHarris(double x) noexcept HBA_NONBLOCKING {
    const double w = std::numbers::pi * x;
    return .35875 + .48829 * std::cos(w) + .14128 * std::cos(2 * w) + .01168 * std::cos(3 * w);
}
double sinc(double x) noexcept HBA_NONBLOCKING {
    return x == 0 ? 1.0 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
}

// The read's low-pass: a Blackman-Harris windowed sinc `2 Radius` taps wide, tabulated finely enough to interpolate.
// The window's main lobe spans 8 / Radius of the band, so centred that far below the Nyquist frequency the cutoff
// stops everything from it on. A read faster than the clip widens the kernel by its speed, lowering it to match.
template <int Radius> struct Kernel {
    static constexpr int kRadius = Radius, kPerTap = 512;
    static constexpr double kCutoff = 1 - 4. / Radius;
    std::array<float, kRadius * kPerTap + 2> table{};
    Kernel() {
        for (std::size_t i = 0; i < table.size(); ++i) {
            const double x = static_cast<double>(i) / kPerTap;
            table[i] = x < kRadius ? static_cast<float>(kCutoff * sinc(kCutoff * x) * blackmanHarris(x / kRadius)) : 0;
        }
    }
    float at(double x) const noexcept HBA_NONBLOCKING {
        const double u = std::abs(x) * kPerTap;
        const auto i = static_cast<std::size_t>(u);
        if (i + 1 >= table.size())
            return 0;
        const auto t = static_cast<float>(u - static_cast<double>(i));
        return table[i] + t * (table[i + 1] - table[i]);
    }
};
// At 48 kHz the passband reaches 18 kHz; from 96 kHz up, half the taps still pass past 24 kHz.
const Kernel<32> kNarrow;
const Kernel<16> kWide;

// The clip one octave lower: low-passed below the lower rate's Nyquist (128 taps) and every other frame kept, so its
// frame j is the source's frame 2j.
std::vector<Frame> halve(const std::vector<Frame>& in) {
    constexpr int radius = 64;
    static const auto taps = [] {
        // Stopping all from the lower rate's Nyquist frequency on.
        constexpr double cutoff = .5 - 4. / (radius + 1);
        std::array<double, 2 * radius + 1> h{};
        double sum = 0;
        for (int t = -radius; t <= radius; ++t) {
            const auto x = static_cast<double>(t);
            sum += h[static_cast<std::size_t>(t + radius)] =
                cutoff * sinc(cutoff * x) * blackmanHarris(x / (radius + 1));
        }
        for (auto& v : h)
            v /= sum;
        return h;
    }();
    const auto n = static_cast<std::ptrdiff_t>(in.size());
    std::vector<Frame> out(static_cast<std::size_t>((n + 1) / 2));
    for (std::ptrdiff_t j = 0; j < std::ssize(out); ++j) {
        double l = 0, r = 0;
        for (std::ptrdiff_t t = -radius; t <= radius; ++t) {
            const auto i = 2 * j + t;
            if (i < 0 || i >= n)
                continue;
            const double w = taps[static_cast<std::size_t>(t + radius)];
            l += w * in[static_cast<std::size_t>(i)].left;
            r += w * in[static_cast<std::size_t>(i)].right;
        }
        out[static_cast<std::size_t>(j)] = {static_cast<float>(l), static_cast<float>(r)};
    }
    return out;
}

// The octave a read `step` frames a frame takes: the slowest at which it reads no faster than twice its own rate.
int octaveFor(const PreparedClip& c, double step) noexcept HBA_NONBLOCKING {
    return step < 2 ? 0 : std::min(static_cast<int>(std::log2(step)), static_cast<int>(c.octaves.size()));
}

// The clip `p` frames into the order it plays, read `step` frames a frame from octave `octave`: the frame itself on a
// whole frame at the clip's own rate, otherwise band-limited, so a read up to 256 times as fast folds nothing back.
template <int Radius>
Frame read(const Kernel<Radius>& kernel, const PreparedClip& c, int octave, double p, double step,
           bool reverse) noexcept HBA_NONBLOCKING {
    const auto& a = octave ? c.octaves[static_cast<std::size_t>(octave - 1)] : c.audio;
    const auto n = std::ssize(a);
    const double from = reverse ? static_cast<double>(c.audio.size() - 1) - p : p;
    const double q = std::ldexp(from, -octave);
    const double whole = std::floor(q);
    const auto i = static_cast<std::ptrdiff_t>(whole);
    const double widen = std::max(1.0, std::ldexp(step, -octave));
    if (q == whole && widen == 1)
        return i >= 0 && i < n ? a[static_cast<std::size_t>(i)] : Frame{};
    const double reach = Radius * widen;
    const auto low = static_cast<std::ptrdiff_t>(std::ceil(q - reach)),
               high = static_cast<std::ptrdiff_t>(std::floor(q + reach));
    const auto first = std::max<std::ptrdiff_t>(0, low), last = std::min<std::ptrdiff_t>(n - 1, high);
    double l = 0, r = 0, sum = 0;
    for (auto k = first; k <= last; ++k) {
        const double w = kernel.at((static_cast<double>(k) - q) / widen);
        sum += w;
        l += w * a[static_cast<std::size_t>(k)].left;
        r += w * a[static_cast<std::size_t>(k)].right;
    }
    // Inside the clip the weights are scaled to sum to one, so a level passes exactly; past an edge the clip is
    // silence.
    const double norm = first == low && last == high && sum > 0 ? 1 / sum : 1 / widen;
    return {static_cast<float>(l * norm), static_cast<float>(r * norm)};
}

// One read head on the clip: the tape in Repitch, a grain in Stretch. Its window fades in over `in` and out over the
// last `out` of `len` frames; a cut fades it out from wherever it is.
struct Reader {
    bool active = false;
    int octave = 0;
    // A reader whose age is below zero waits that many frames before it starts.
    double pos = 0, age = 0, len = kEndless, in = 0, out = 0;
    double cutLeft = 0, cutLen = 0, cutFrom = 1;
    double gain() const noexcept HBA_NONBLOCKING {
        if (age < 0 || !(age < len))
            return 0;
        double g = 1;
        if (in > 0 && age < in)
            g *= rise(age / in);
        if (out > 0 && len - age < out)
            g *= rise((len - age) / out);
        if (cutLen > 0)
            g *= cutFrom * rise(cutLeft / cutLen);
        return g;
    }
    // Ends within `frames`, from the level it has now; never later than it would have.
    void cut(double frames) noexcept HBA_NONBLOCKING {
        if (!active)
            return;
        if (frames < 1) {
            active = false;
            return;
        }
        if ((cutLen > 0 && cutLeft <= frames) || len - age <= frames)
            return;
        cutFrom = cutLen > 0 ? cutFrom * rise(cutLeft / cutLen) : 1;
        cutLen = cutLeft = frames;
    }
    void advance(double step) noexcept HBA_NONBLOCKING {
        if (age < 0) {
            age += 1;
            return;
        }
        pos += step;
        age += 1;
        if (cutLen > 0)
            cutLeft -= 1;
        if (!(age < len) || (cutLen > 0 && cutLeft <= 0))
            active = false;
    }
};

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

// The readers an engine plays a clip with, summed through their windows.
struct Readers {
    std::array<Reader, kReaders> all{};
    int lead = -1; // the tape, or the youngest grain

    // A free reader, else the quietest, reading from `at` at `step`.
    int spawn(const Span& s, double step, double at, double len, double in, double out,
              double delay = 0) noexcept HBA_NONBLOCKING {
        std::size_t slot = 0;
        double least = 2;
        for (std::size_t i = 0; i < kReaders; ++i) {
            if (!all[i].active) {
                slot = i;
                break;
            }
            if (const double g = all[i].gain(); g < least) {
                least = g;
                slot = i;
            }
        }
        auto& r = all[slot];
        r = Reader{};
        r.active = true;
        r.octave = octaveFor(*s.clip, step);
        r.age = -delay;
        r.pos = at;
        r.len = std::max(1.0, len);
        r.in = std::clamp(in, 0.0, r.len);
        r.out = std::clamp(out, 0.0, r.len - r.in);
        return static_cast<int>(slot);
    }
    Reader* leader() noexcept HBA_NONBLOCKING {
        return lead >= 0 && all[static_cast<std::size_t>(lead)].active ? &all[static_cast<std::size_t>(lead)] : nullptr;
    }
    void cut(double frames) noexcept HBA_NONBLOCKING {
        for (auto& r : all)
            r.cut(frames);
    }
    // This frame of every reader, then each one frame on. `playing` is whether any reads on.
    Frame next(const Span& s, double step, bool& playing) noexcept HBA_NONBLOCKING {
        double l = 0, r = 0;
        playing = false;
        for (auto& g : all) {
            if (!g.active)
                continue;
            if (const double w = g.gain(); w > 0) {
                const auto x = s.ms > 50 ? read(kWide, *s.clip, g.octave, g.pos, step, s.reverse)
                                         : read(kNarrow, *s.clip, g.octave, g.pos, step, s.reverse);
                l += w * x.left;
                r += w * x.right;
            }
            g.advance(step);
            playing |= g.active;
        }
        return {static_cast<float>(l), static_cast<float>(r)};
    }
};

// Classic: the region read as a tape at 2^(tune / 12) / stretch, its pitch and length moving together. The tape
// crosses to the octave a new speed reads from, and every seam and moved point crosses over in Fade.
class Tape {
  public:
    double head() const noexcept HBA_NONBLOCKING { return head_; }
    double headStep() const noexcept HBA_NONBLOCKING { return step_; }
    bool ending() const noexcept HBA_NONBLOCKING { return ending_; }
    void start(const Span& s, const PadPlay& p, double at, double in) noexcept HBA_NONBLOCKING {
        readers_ = {};
        wrapped_ = ending_ = false;
        head_ = at;
        step_ = readSpeed(TimeMode::repitch, p.tune, p.stretch);
        readers_.lead = readers_.spawn(s, step_, at, kEndless, in, 0);
    }
    void update(const Span& s, const PadPlay& p) noexcept HBA_NONBLOCKING {
        step_ = readSpeed(TimeMode::repitch, p.tune, p.stretch);
        if (auto* tape = readers_.leader(); tape && tape->octave != octaveFor(*s.clip, step_)) {
            const double crossing = std::max(s.fade, s.ms);
            tape->cut(crossing);
            readers_.lead = readers_.spawn(s, step_, tape->pos, kEndless, crossing, 0);
        }
    }
    Frame next(const Span& s, bool& playing) noexcept HBA_NONBLOCKING {
        steer(s);
        return readers_.next(s, step_, playing);
    }

  private:
    // The old tape fades out over `crossing` frames while a new one fades in from `to`, `delay` frames later.
    void jump(const Span& s, double to, double crossing, double delay = 0) noexcept HBA_NONBLOCKING {
        wrapped_ = true;
        if (auto* tape = readers_.leader())
            tape->cut(delay > 0 ? delay : crossing);
        readers_.lead = readers_.spawn(s, step_, to, kEndless, crossing, 0, delay);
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
        // tape up to its length before the loop.
        const double reach = std::min(fade * step_, .5 * (hi - lo));
        if (head_ >= hi || (wrapped_ && head_ < lo - reach - 1)) {
            // Past End: the old tape plays on past it where the file goes on.
            jump(s, wrap(s, head_), reach / step_);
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
    double head_ = 0, step_ = 1;
    bool wrapped_{}, ending_{};
};

// Grains under a time head: the head moves at 1 / stretch while each grain reads at 2^(tune / 12), so length and
// pitch part. Each grain aligns on the one before it as WSOLA does, except in reverse.
class Grains {
  public:
    double head() const noexcept HBA_NONBLOCKING { return head_; }
    double headStep() const noexcept HBA_NONBLOCKING { return headStep_; }
    bool ending() const noexcept HBA_NONBLOCKING { return ending_; }
    void start(const Span& s, const PadPlay& p, double at, double in) noexcept HBA_NONBLOCKING {
        readers_ = {};
        wrapped_ = ending_ = false;
        head_ = at;
        speeds(p);
        readers_.lead = grain(s, at, in);
    }
    void update(const Span& s, const PadPlay& p) noexcept HBA_NONBLOCKING {
        speeds(p);
        // A grain that now reads past End fades out by it.
        if (s.mode != PadMode::loop)
            for (auto& g : readers_.all)
                if (g.active)
                    g.cut(g.pos < s.hi ? (s.hi - g.pos) / step_ : s.fade);
    }
    Frame next(const Span& s, bool& playing) noexcept HBA_NONBLOCKING {
        steer(s);
        return readers_.next(s, step_, playing);
    }

  private:
    void speeds(const PadPlay& p) noexcept HBA_NONBLOCKING {
        step_ = std::exp2(p.tune / 12);
        headStep_ = readSpeed(TimeMode::stretch, p.tune, p.stretch);
    }
    // A grain at `at`, fading in over `in`. Without a loop it reads up to End, starting early enough near it to last
    // whole, as a stretch repeats what it reads; a loop's reads up to the file's end, as its seam crosses from what
    // plays on past End.
    int grain(const Span& s, double at, double in) noexcept HBA_NONBLOCKING {
        const double whole = std::max(kMinGrain, kGrainMs * s.ms);
        const double last = s.mode == PadMode::loop ? s.frames : s.hi;
        if (s.mode != PadMode::loop)
            at = std::max(std::min(at, s.hi - whole * step_), std::min(at, s.first * s.frames));
        // At the clip's own pitch, on a whole frame, so that it reads the file's own samples.
        if (step_ == 1)
            at = std::floor(at);
        const double len = std::min(whole, (last - at) / step_);
        if (len < kMinGrain)
            return -1;
        in = std::min(in, .5 * len);
        return readers_.spawn(s, step_, at, len, in, std::min(kGrainFade * whole, len - in));
    }
    void jump(const Span& s, double to, double crossing) noexcept HBA_NONBLOCKING {
        wrapped_ = true;
        readers_.cut(crossing);
        head_ = to;
        readers_.lead = grain(s, to, crossing);
    }
    void steer(const Span& s) noexcept HBA_NONBLOCKING {
        const double fade = s.fade, lo = s.lo, hi = s.hi;
        if (!ending_)
            head_ += headStep_;
        if (s.mode == PadMode::loop) {
            if (head_ >= hi || (wrapped_ && head_ < lo)) {
                jump(s, wrap(s, head_), std::max(1.0, fade));
                return;
            }
        } else if (!ending_ && head_ >= hi) {
            ending_ = true;
            return;
        }
        if (ending_)
            return;
        auto* young = readers_.leader();
        if ((young && young->age < young->len - young->out) ||
            (s.mode == PadMode::loop && hi - head_ < kMinGrain * step_))
            return;
        // A grain that plays until the head meets End needs no successor: it ends with the head, fading as the
        // region does.
        if (const double left = (hi - head_) / headStep_;
            young && s.mode != PadMode::loop && young->len - young->age >= left) {
            young->len = young->age + std::max(1.0, left);
            young->out = std::min(young->out, std::min(fade, young->len - young->age));
            return;
        }
        double at = head_;
        const double in = young ? young->out : 0;
        if (young && !s.reverse && !s.clip->mono.empty()) {
            // The template sits in the middle of the overlap, as Vernier's grains align.
            const double mid = std::max(0.0, .5 * in - 24.0);
            at = hba::dsp::bestWsolaAlignedStart(s.clip->mono.data(), s.clip->mono.size(), young->pos + mid * step_,
                                                 step_, at + mid * step_, step_, kSearchMs * s.ms) -
                 mid * step_;
            at = std::clamp(at, std::min(s.first * s.frames, lo), std::max(0.0, hi - 1));
        }
        if (const int next = grain(s, at, in); next >= 0)
            readers_.lead = next;
        else if (s.mode != PadMode::loop)
            ending_ = true;
    }
    Readers readers_;
    double head_ = 0, step_ = 1, headStep_ = 1;
    bool wrapped_{}, ending_{};
};

// What turns a pad's file, region and speed into samples, chosen per pad. The voice around it is common to all.
enum class Engine : std::uint8_t { classic, grains };
Engine engineOf(const PadPlay& p) noexcept HBA_NONBLOCKING {
    return p.time == TimeMode::stretch ? Engine::grains : Engine::classic;
}

// A hit: its region, envelope, velocity and matched level around the engine that reads it. A new hit or bank crosses
// over from the millisecond the old one would have played.
struct Voice {
    Span span;
    PadPlay play;
    Engine engine{};
    Tape tape;
    Grains grains;
    float velocity{};
    Ramp strength, sustain;
    Ahdsr env;
    std::array<Frame, detail::kMaximumRate / 1000> tail{};
    int index{}, length{};

    const PreparedClip* clip() const noexcept HBA_NONBLOCKING { return span.clip; }
    bool active() const noexcept HBA_NONBLOCKING { return span.clip || index < length; }
    double head() const noexcept HBA_NONBLOCKING { return engine == Engine::classic ? tape.head() : grains.head(); }
    void match(bool enabled, int ramp) noexcept HBA_NONBLOCKING {
        if (span.clip)
            strength.to(enabled ? velocity * span.clip->matchRatio : velocity, ramp);
    }
    // Where the region is now, from Start as hit and the rest as set.
    void update(const PadPlay& p, int ramp, double ms) noexcept HBA_NONBLOCKING {
        play = p;
        sustain.to(p.sustain, ramp);
        if (!span.clip)
            return;
        const auto r =
            playedRegion(span.first, p.loop, p.end, span.mode == PadMode::loop, minRegionLength(span.frames));
        span.lo = r.loop * span.frames;
        span.hi = r.end * span.frames;
        span.fade = p.fade;
        span.ms = ms;
        if (engine == Engine::classic)
            tape.update(span, p);
        else
            grains.update(span, p);
    }
    void start(const PreparedClip& sound, const PadPlay& p, float v, double ms, bool matched) noexcept HBA_NONBLOCKING {
        fade(ms);
        span = {};
        span.clip = &sound;
        span.frames = static_cast<double>(sound.audio.size());
        span.mode = p.mode;
        span.reverse = p.reverse;
        engine = engineOf(p);
        span.first =
            playedRegion(p.start, p.loop, p.end, span.mode == PadMode::loop, minRegionLength(span.frames)).start;
        sustain.snap(p.sustain);
        update(p, 0, ms);
        velocity = v;
        strength.snap(0);
        match(matched, 0);
        env.start();
        // On a whole frame, so the file plays its own samples. From its first frame a hit is the file's own onset;
        // from inside the sound it fades in over Fade.
        const double at = std::round(span.first * span.frames), in = at > 0 ? p.fade : 0;
        if (engine == Engine::classic)
            tape.start(span, p, at, in);
        else
            grains.start(span, p, at, in);
    }
    void off() noexcept HBA_NONBLOCKING {
        if (span.clip && span.mode != PadMode::oneShot)
            env.release();
    }
    Frame next() noexcept HBA_NONBLOCKING {
        Frame f;
        if (span.clip) {
            bool playing = false;
            const auto x = engine == Engine::classic ? tape.next(span, playing) : grains.next(span, playing);
            const double s = sustain.next();
            const auto shape = env.next(play.times, s) * strength.next();
            // A one shot releases from the next frame so that its release ends at End.
            const bool ending = engine == Engine::classic ? tape.ending() : grains.ending();
            if (span.mode == PadMode::oneShot && !env.released() && !ending) {
                const double step = engine == Engine::classic ? tape.headStep() : grains.headStep();
                const double left = (span.hi - head()) / step - 1;
                if (left <= play.times.release)
                    env.release(std::max(1.0, left));
            }
            f = {static_cast<float>(x.left * shape), static_cast<float>(x.right * shape)};
            // A loop between grains at the file's end dips through silence until its seam.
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
double busGain(const Params& p, std::size_t bus) noexcept HBA_NONBLOCKING {
    return hba::dsp::dbToGain(static_cast<double>(p[bus ? ParamId::airLevel : ParamId::bodyLevel]));
}
} // namespace

std::size_t regionFrames(const PadAudio& a, const Params& params, std::size_t pad) noexcept HBA_NONBLOCKING {
    if (pad >= kPads || !a.source || a.frames == 0)
        return 0;
    const int i = static_cast<int>(pad);
    const auto r = padRegion(params, i, static_cast<double>(a.frames));
    const double speed = readSpeed(timeMode(params, i), padTune(params, i), padStretch(params, i));
    return static_cast<std::size_t>(std::ceil((r.end - r.start) * static_cast<double>(a.frames) / speed));
}
std::vector<float> renderPad(const PadAudio& a, const Params& params, std::size_t pad) {
    std::vector<float> out;
    if (pad >= kPads || !a.source || a.source->audio.empty() || !(a.rate > 0))
        return out;
    const auto p = PadPlay::of(params, pad, a.rate);
    const double ms = a.rate / 1000;
    auto voice = std::make_unique<Voice>();
    voice->start(*a.source, p, 1, ms, params.on(ParamId::matchHits));
    // The same products in the same order as Sampler::addTo, so a settled live hit is identical.
    Sends sends;
    sends.route(p, 0);
    const auto group = static_cast<std::size_t>(p.bus);
    const auto sendL = static_cast<float>(sends.left[group].next()),
               sendR = static_cast<float>(sends.right[group].next());
    const float amount = 1.f * static_cast<float>(busGain(params, group));
    const auto keyUp = regionFrames(a, params, pad);
    // The slowest read lasts the region 256 times over; a loop's release is at most 3 s.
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
        layer[i].start(*b.clips[i], plays[i], velocity, ms, matchHits);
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
        rendered->mono.resize(rendered->audio.size());
        for (std::size_t n = 0; n < rendered->audio.size(); ++n)
            rendered->mono[n] = .5f * (rendered->audio[n].left + rendered->audio[n].right);
        // Down to the octave a read 256 times as fast takes: Tune and Stretch at their ends, the kit's and a pad's.
        while (rendered->octaves.size() < 7 &&
               (rendered->octaves.empty() ? rendered->audio : rendered->octaves.back()).size() > 64) {
            if (!current())
                return false;
            rendered->octaves.push_back(halve(rendered->octaves.empty() ? rendered->audio : rendered->octaves.back()));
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
            (*view)[i] = {sound, sound ? sound->audio.size() : 0, target, sound ? sound->matchRatio : 1.f};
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
