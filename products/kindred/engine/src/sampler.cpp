// SPDX-License-Identifier: AGPL-3.0-or-later
#include "kd/sampler.h"
#include "kd/hit_level.h"
#include "convert.h"
#include "stretch.h"
#include <hba/dsp/control.h>
#include <hba/dsp/sample_exchange.h>

namespace kd {
std::array<Pad, kPads> defaultPads() {
    std::array<Pad, kPads> pads{};
    for (std::size_t i = 0; i < kFlex; ++i)
        pads[i].family = static_cast<std::uint8_t>(i);
    pads[3].choke = pads[4].choke = 1;
    return pads;
}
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
bool validMix(const Mix& m) {
    for (const auto v : m.bus)
        if (!(v >= 0 && v <= 1))
            return false;
    if (!(m.tempo >= 40 && m.tempo <= 240 && m.swing >= 0 && m.swing <= 1 && m.chain >= Chain::a &&
          m.chain <= Chain::aaab))
        return false;
    for (const auto& pattern : m.patterns)
        for (const auto& row : pattern.steps)
            if (std::ranges::any_of(row, [](auto v) { return v > 127; }))
                return false;
    for (std::size_t i = 0; i < kPads; ++i) {
        const auto& p = m.pads[i];
        if (!(p.region.valid() && p.duration >= .5f && p.duration <= 2 && (!p.custom || p.shape.valid()) &&
              p.level >= 0 && p.level <= 1 && std::abs(p.pan) <= 1 && std::abs(p.tune) <= 12 && p.attack >= 0 &&
              p.attack <= 1000 && p.hold >= 0 && p.hold <= 2000 && p.decay >= 0 && p.decay <= 3000 && p.sustain >= 0 &&
              p.sustain <= 1 && p.release >= 1 && p.release <= 3000 && p.mode >= Mode::shot && p.mode <= Mode::loop &&
              (p.bus == 0 || p.bus == 1) && p.choke <= kChokeGroups &&
              (i < kFlex ? p.family == i : p.family < kFamilies)))
            return false;
    }
    return true;
}
bool audible(const Mix& m, std::size_t pad) noexcept HBA_NONBLOCKING {
    bool solo = false;
    for (const auto& p : m.pads)
        solo |= p.solo;
    return pad < kPads && (solo ? m.pads[pad].solo : !m.pads[pad].mute);
}
std::size_t chainFrames(Chain chain, double bpm, double rate) noexcept HBA_NONBLOCKING {
    return bpm > 0 ? static_cast<std::size_t>(std::llround(static_cast<double>(chainBars(chain)) * 240. / bpm * rate))
                   : 0;
}
PadTimeline padTimeline(const Pad& pad, std::size_t length, double ms) noexcept HBA_NONBLOCKING {
    PadTimeline t{};
    auto& s = t.shape;
    s = pad.curve();
    std::size_t elapsed = 0;
    for (std::size_t i = 0; i < s.count; ++i) {
        elapsed += segmentFrames(s.points[i], ms);
        t.at[i] = elapsed;
    }
    if (pad.custom) {
        t.keyUp = std::max<std::size_t>(1, t.at[s.sustain - 1]);
        t.end = elapsed;
        return t;
    }
    if (pad.mode == Mode::loop)
        length = std::max(length, elapsed);
    const auto requestedRelease = segmentFrames(s.points[3], ms);
    const auto effective = pad.timedCurve(length, ms);
    elapsed = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        s.points[i] = effective.points[i];
        elapsed += segmentFrames(s.points[i], ms);
        t.at[i] = elapsed;
    }
    t.keyUp = length - segmentFrames(effective.points[effective.count - 1], ms);
    t.end = pad.mode == Mode::shot ? length : t.keyUp + requestedRelease;
    s.count = 4;
    t.at[3] = t.keyUp;
    s.points[3].level = s.points[2].level;
    return t;
}
namespace {
using detail::Frame;
using detail::PreparedClip;
using hba::dsp::Ramp;
using Ticket = std::uint64_t;
struct Controls {
    Mix mix;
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
    float tune{}, gain{}, duration{};
    bool reverse{};
    std::uint8_t family{};
    std::weak_ptr<const PreparedClip> audio;
};
struct Voice {
    const PreparedClip* clip{};
    std::size_t cursor{}, endFade{};
    Bounds bounds{};
    Mode mode{};
    float velocity{};
    Ramp strength;
    void match(bool enabled, int frames) noexcept HBA_NONBLOCKING {
        if (clip)
            strength.to(enabled ? velocity * clip->matchRatio : velocity, frames);
    }
    AmpPlayer envelope;
    static constexpr std::size_t held = std::numeric_limits<std::size_t>::max();
    std::size_t elapsed{}, releasedAt = held;
    float releaseGain{};
    std::array<Frame, detail::kMaximumRate / 1000> tail{};
    int index{}, length{};
    bool active() const noexcept HBA_NONBLOCKING { return clip || index < length; }
    Frame next() noexcept HBA_NONBLOCKING {
        Frame f;
        if (clip) {
            const auto& audio = clip->audio;
            f = audio[cursor++];
            ++elapsed;
            const auto left = (mode == Mode::loop ? bounds.loopOut : bounds.end) - cursor;
            if (mode == Mode::loop) {
                // Use pre-loop material when available. The seam consumes no extra time.
                if (left < bounds.seam) {
                    const float u = 1.f - static_cast<float>(left) / static_cast<float>(bounds.seam);
                    const float t = u * u * (3.f - 2.f * u);
                    const auto in = bounds.loopIn - left - 1;
                    f.left = std::lerp(f.left, audio[in].left, t);
                    f.right = std::lerp(f.right, audio[in].right, t);
                }
                if (!left)
                    cursor = bounds.loopIn;
            } else if (!left)
                clip = nullptr;
            float gain = envelope.next() * static_cast<float>(strength.next());
            if (envelope.done())
                clip = nullptr;
            if (mode != Mode::loop && left < endFade)
                gain *= static_cast<float>(left) / static_cast<float>(endFade);
            f.left *= gain;
            f.right *= gain;
        }
        if (index < length) {
            const auto& old = tail[static_cast<std::size_t>(index)];
            const float t = static_cast<float>(++index) / static_cast<float>(length);
            f.left = std::lerp(old.left, f.left, t);
            f.right = std::lerp(old.right, f.right, t);
        }
        return f;
    }
    // Render the outgoing millisecond before giving the old bank back to the worker.
    void fade(int frames) noexcept HBA_NONBLOCKING {
        if (!active())
            return;
        for (int i = 0; i < frames; ++i)
            tail[static_cast<std::size_t>(i)] = next();
        clip = nullptr;
        index = 0;
        length = frames;
    }
    void start(const PreparedClip& sound, const Pad& p, float v, double ms,
               bool matched = false) noexcept HBA_NONBLOCKING {
        fade(static_cast<int>(ms));
        clip = &sound;
        bounds = Bounds::from(p.region, sound.audio.size(), ms);
        cursor = bounds.start;
        velocity = v;
        match(matched, 0);
        mode = p.mode;
        endFade = std::min((bounds.end - bounds.start) / 4, static_cast<std::size_t>(ms));
        elapsed = 0;
        releasedAt = held;
        const bool timed = mode == Mode::shot && !p.custom;
        envelope.start(timed ? p.timedCurve(bounds.end - bounds.start, ms) : p.curve(), ms,
                       timed || (p.custom && mode == Mode::shot));
    }
    void fadeIn(double ms) noexcept HBA_NONBLOCKING {
        if (index < length)
            return;
        index = 0;
        length = static_cast<int>(ms);
        for (int n = 0; n < length; ++n)
            tail[static_cast<std::size_t>(n)] = {};
    }
    void off() noexcept HBA_NONBLOCKING {
        if (!clip || mode == Mode::shot || releasedAt != held)
            return;
        releasedAt = elapsed;
        releaseGain = envelope.gain();
        envelope.off();
    }
    // Keep the same musical time when a point moves. Render one millisecond of the
    // old trajectory for the splice, including any splice already in progress.
    void reshape(const Pad& nextPad, double ms, bool seam) noexcept HBA_NONBLOCKING {
        if (!clip)
            return;
        auto p = nextPad;
        p.mode = mode; // Only a subsequent key press can change note ownership.
        const auto age = elapsed;
        const auto keyUp = releasedAt;
        const auto pos = cursor;
        const auto old = bounds;
        const bool wrapped = mode == Mode::loop && age >= old.loopOut - old.start;
        const auto priorStrength = strength;
        start(*clip, p, velocity, ms);
        strength = priorStrength;
        elapsed = age;
        if (mode == Mode::loop) {
            if (seam) {
                // This voice entered near L2. Its envelope age cannot locate the audio cursor.
                const auto width = bounds.loopOut - bounds.loopIn;
                const auto remaining = old.loopOut - pos;
                if (remaining <= static_cast<std::size_t>(ms * 60 + .5))
                    cursor = bounds.loopOut - std::min(width, remaining);
                else
                    cursor = bounds.loopIn + (pos - old.loopIn) % width;
            } else if (wrapped && pos >= bounds.loopIn && pos < bounds.loopOut)
                cursor = pos;
            else if (wrapped || age >= bounds.loopOut - bounds.start)
                cursor = bounds.loopIn;
            else
                cursor = bounds.start + age;
        } else if (age >= bounds.end - bounds.start) {
            clip = nullptr;
            return;
        } else
            cursor = bounds.start + age;
        if (keyUp != held) {
            releasedAt = keyUp;
            envelope.resumeRelease(releaseGain);
            envelope.skip(age - keyUp);
        } else
            envelope.skip(age);
        if (envelope.done())
            clip = nullptr;
    }
};
// A single stereo frame at the summing point of each group. Send ramps also crossfade bus changes.
struct Sends {
    std::array<Ramp, 2> left{}, right{};
    void route(const Pad& p, int frames) noexcept HBA_NONBLOCKING {
        for (std::size_t i = 0; i < 2; ++i) {
            const auto level = static_cast<std::size_t>(p.bus) == i ? p.level : 0.f;
            left[i].to(level * (1 - std::max(0.f, p.pan)), frames);
            right[i].to(level * (1 + std::min(0.f, p.pan)), frames);
        }
    }
};
} // namespace
PadPrint printPad(const PadAudio& a, const Pad& p, std::size_t first, std::size_t end, bool envelope, std::size_t keyUp,
                  bool matched) {
    PadPrint result;
    if (!a.source || first >= end)
        return result;
    Voice voice;
    voice.start(*a.source, p, 1, a.rate / 1000, matched);
    auto& samples = a.source->audio;
    const auto begin = voice.bounds.start;
    // In the trim view, show the source timeline. In envelope view, render real loop passes and note-off.
    const auto stop = envelope ? end : std::min(end, a.frames);
    for (std::size_t n = std::min(first, begin); n < stop; ++n) {
        if (envelope && n == keyUp)
            voice.off();
        const bool active =
            n >= begin && (envelope || n < (p.mode == Mode::loop ? voice.bounds.loopOut : voice.bounds.end));
        const auto pos = envelope && active && voice.clip ? voice.cursor : n;
        Frame dry = pos < a.frames ? samples[pos] : Frame{};
        if (matched) {
            dry.left *= a.source->matchRatio;
            dry.right *= a.source->matchRatio;
        }
        const Frame wet = active ? voice.next() : Frame{};
        if (n < first)
            continue;
        auto& bin = result.bins[(n - first) * result.bins.size() / (end - first)];
        if (end - first <= result.resolution / 2)
            bin.samples = {dry.left, dry.right, wet.left, wet.right};
        bin.dry = std::max({bin.dry, std::abs(dry.left), std::abs(dry.right)});
        bin.wet = std::max({bin.wet, std::abs(wet.left), std::abs(wet.right)});
        if (bin.wet > result.shapedPeak) {
            result.shapedPeak = bin.wet;
            result.peakAt = n;
        }
        result.sourcePeak = std::max(result.sourcePeak, bin.dry);
        result.peak = std::max(result.shapedPeak, result.sourcePeak);
        const auto power = wet.left * wet.left + wet.right * wet.right;
        result.energy += power;
        ++bin.frames;
        bin.rms += power;
        result.sourceEnergy += dry.left * dry.left + dry.right * dry.right;
    }
    for (auto& bin : result.bins)
        if (bin.frames)
            bin.rms = std::sqrt(bin.rms / (2.f * static_cast<float>(bin.frames)));
    return result;
}
std::vector<float> renderPad(const PadAudio& a, const Mix& mix, std::size_t pad) {
    std::vector<float> out;
    if (pad >= kPads || !a.source || a.source->audio.empty() || !(a.rate > 0))
        return out;
    const auto& p = mix.pads[pad];
    const double ms = a.rate / 1000;
    Voice voice;
    voice.start(*a.source, p, 1, ms, mix.matchHits);
    // The same products in the same order as Sampler::addTo, so a settled live hit is identical.
    Sends sends;
    sends.route(p, 0);
    const auto group = static_cast<std::size_t>(p.bus);
    const auto sendL = static_cast<float>(sends.left[group].next()),
               sendR = static_cast<float>(sends.right[group].next());
    const float amount = 1.f * mix.bus[group];
    const auto keyUp =
        p.mode == Mode::shot ? Voice::held : padTimeline(p, voice.bounds.end - voice.bounds.start, ms).keyUp;
    // A custom curve can hold a loop for up to eleven 10 s segments after its sustain point.
    const auto limit = static_cast<std::size_t>(a.rate * 130);
    for (std::size_t n = 0; voice.active() && n < limit; ++n) {
        if (n == keyUp)
            voice.off();
        const auto f = voice.next();
        out.push_back((0.f + f.left * sendL) * amount);
        out.push_back((0.f + f.right * sendR) * amount);
    }
    return out;
}

enum Source : std::size_t { midi, mouse, beatClock, editor, sources };
namespace {
// Keep compare-exchange naturally aligned on libstdc++ as well as libc++.
struct alignas(std::uint64_t) Edit {
    std::uint32_t serial{};
    std::uint8_t pad = kPads;
    EditCue cue{};
    std::uint8_t point{};
    bool finished{};
};
static_assert(std::atomic<Edit>::is_always_lock_free);
} // namespace
using Layer = std::array<Voice, kPads>;
struct Sampler::Impl {
    std::array<Converted, kPads> cache;
    hba::dsp::SampleExchange<Bank> banks;
    hba::dsp::SampleExchange<Controls> mixes;
    detail::Resampler converter;
    std::atomic<double> rate{};
    std::atomic<Ticket> ticket{}, invalid{};
    std::atomic<unsigned> events{};
    static_assert(std::atomic<float>::is_always_lock_free);
    std::array<std::atomic<float>, kPads> position{}, envelopePosition{};
    unsigned upNextBlock{};
    std::atomic<bool> playing{}, halt{};
    std::atomic<int> step{-1}, variation{-1};
    static_assert(std::atomic<double>::is_always_lock_free);
    std::atomic<double> tempo{96};
    std::array<Layer, sources> layers;
    std::array<Sends, kPads> sends;
    // Mute and solo gate what a pad plays, never the pad editor's own audition.
    std::array<Ramp, kPads> gates{};
    std::array<Ramp, 2> buses{};
    Ramp main;
    // The beat counts four bars so that every chain finds its variation. A tempo or swing change rescales
    // what is left of the sounding step, so no step is dropped or doubled.
    double ms = 48, until{}, stepLength{}, bpm = 96;
    float swing{};
    bool initial = true, clock = false;
    std::size_t tick{};
    std::atomic<Edit> requested{};
    std::uint32_t nextEdit{}; // message thread only
    Edit seen{};
    std::size_t listening = kPads, untilRepeat{}, untilOff{};
    void stopEdit() noexcept HBA_NONBLOCKING {
        if (listening < kPads)
            layers[editor][listening].fade(static_cast<int>(ms));
        listening = kPads;
    }
    void fade() noexcept HBA_NONBLOCKING {
        for (auto& layer : layers)
            for (auto& v : layer)
                v.fade(static_cast<int>(ms));
    }
    bool idle() const noexcept HBA_NONBLOCKING {
        for (const auto& layer : layers)
            for (const auto& v : layer)
                if (v.active())
                    return false;
        return listening == kPads;
    }
    void trigger(Source source, std::size_t i, float velocity) noexcept HBA_NONBLOCKING {
        const auto& b = banks.current();
        if (i >= kPads || b.id <= invalid.load() || !b.clips[i] || !(velocity > 0 && velocity <= 1))
            return;
        const auto& expected = mixes.current().expected[i];
        if (expected != b.keys[i])
            return;
        if (listening == i)
            stopEdit();
        auto& layer = layers[source];
        const auto& m = mixes.current().mix;
        // A choke group silences its other pads within the same source.
        if (const auto group = m.pads[i].choke)
            for (std::size_t j = 0; j < kPads; ++j)
                if (j != i && m.pads[j].choke == group)
                    layer[j].fade(static_cast<int>(ms));
        layer[i].start(*b.clips[i], m.pads[i], velocity, ms, m.matchHits);
        if (layers[editor][i].active())
            layer[i].fadeIn(ms);
    }
    // The edit voice has its own note ownership but uses the original pad's
    // voice, group, fader and master path. Never insert hits over the beat.
    std::size_t editPeriod() const noexcept HBA_NONBLOCKING {
        return static_cast<std::size_t>(ms * (60000. / tempo.load(std::memory_order_relaxed) / 2) + .5);
    }
    void sound() noexcept HBA_NONBLOCKING {
        const auto& m = mixes.current().mix;
        const auto t = tick % kSteps;
        const auto v = variationAt(m.chain, tick / kSteps);
        step = static_cast<int>(t);
        variation = static_cast<int>(v);
        tick = (tick + 1) % (kSteps * 4);
        stepLength = ms * 60000. / bpm * stepBeats(t, swing);
        until += stepLength;
        for (std::size_t i = 0; i < kPads; ++i)
            layers[beatClock][i].off();
        const auto& rows = m.patterns[v].steps;
        for (std::size_t i = 0; i < kPads; ++i)
            if (const auto velocity = rows[i][t])
                trigger(beatClock, i, static_cast<float>(velocity) / 127.f);
    }
    void strikeEdit() noexcept HBA_NONBLOCKING {
        const auto& bank = banks.current();
        const auto i = listening;
        const auto& expected = mixes.current().expected[i];
        if (bank.id <= invalid.load() || !bank.clips[i] || bank.keys[i] != expected) {
            stopEdit();
            return;
        }
        auto p = mixes.current().mix.pads[i];
        auto& v = layers[editor][i];
        if (seen.cue == EditCue::seam)
            p.mode = Mode::loop;
        v.start(*bank.clips[i], p, 1.f, ms, mixes.current().mix.matchHits);
        auto frames = [&](double millis) { return static_cast<std::size_t>(ms * millis + .5); };
        const auto length = v.bounds.end - v.bounds.start;
        // Short hits repeat on eighth notes at the kit's tempo. Late points and
        // tails get a window around the edit instead of an inaudible wait.
        untilRepeat = editPeriod();
        untilOff = Voice::held;
        if (seen.cue == EditCue::seam) {
            const auto width = v.bounds.loopOut - v.bounds.loopIn;
            v.cursor = v.bounds.loopOut - std::min(width, frames(60));
            untilOff = seen.finished ? frames(160) : Voice::held;
        } else {
            const auto timeline = padTimeline(p, length, ms);
            std::size_t focus = 0;
            if (seen.cue == EditCue::tail)
                focus = length;
            if (seen.cue == EditCue::release)
                focus = timeline.keyUp;
            if (seen.cue == EditCue::point)
                focus = timeline.at[seen.point];
            if (p.mode != Mode::loop)
                focus = std::min(length, focus);
            if (p.mode != Mode::shot)
                untilOff = timeline.keyUp;
            const auto skip = focus > frames(500) ? focus - frames(220) : 0;
            if (skip) {
                if (untilOff < skip) {
                    v.envelope.skip(untilOff);
                    v.elapsed = untilOff;
                    v.off();
                    v.envelope.skip(skip - untilOff);
                    untilOff = Voice::held;
                } else {
                    v.envelope.skip(skip);
                    if (untilOff != Voice::held)
                        untilOff -= skip;
                }
                v.elapsed = skip;
                const auto out = v.bounds.loopOut - v.bounds.start;
                v.cursor = p.mode == Mode::loop && skip >= out
                               ? v.bounds.loopIn + (skip - out) % (v.bounds.loopOut - v.bounds.loopIn)
                               : v.bounds.start + skip;
            }
            untilRepeat = std::max(untilRepeat, focus - skip + frames(65));
        }
        // A mid-waveform entry needs a short fade, even when there was no old hit.
        if (v.cursor != v.bounds.start || layers[mouse][i].active())
            v.fadeIn(ms);
    }
    void readEdit(EditPlayback playback) noexcept HBA_NONBLOCKING {
        const auto job = requested.load();
        const bool fresh = seen.serial != job.serial;
        const bool lift = job.finished && !seen.finished;
        seen = job;
        if (job.pad >= kPads || clock || (fresh && job.finished && playback == EditPlayback::hosted)) {
            stopEdit();
            return;
        }
        if (fresh) {
            if (listening != job.pad)
                stopEdit();
            auto& pressed = layers[mouse][job.pad];
            if (layers[midi][job.pad].clip || (pressed.clip && pressed.mode != Mode::shot))
                return;
            if (pressed.clip)
                pressed.fade(static_cast<int>(ms));
            listening = job.pad;
            strikeEdit();
        } else if (lift && listening < kPads) {
            auto& v = layers[editor][listening];
            if (seen.cue == EditCue::seam)
                stopEdit();
            else if (v.mode != Mode::shot)
                v.off();
        }
    }
    void tickEdit() noexcept HBA_NONBLOCKING {
        auto& v = layers[editor][listening];
        if (untilOff == 0) {
            if (seen.cue == EditCue::seam) {
                stopEdit();
                return;
            }
            v.off();
            untilOff = Voice::held;
        }
        if (seen.finished && (!untilRepeat || !v.active())) {
            stopEdit();
            return;
        }
        if (!untilRepeat) {
            // Short loops play continuously. Recheck the width as the endpoints move.
            if (seen.cue == EditCue::seam && v.clip && v.bounds.loopOut - v.bounds.loopIn <= editPeriod())
                untilRepeat = editPeriod();
            else {
                strikeEdit();
                if (listening == kPads)
                    return;
            }
        }
        --untilRepeat;
        if (untilOff != Voice::held && untilOff)
            --untilOff;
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
    for (auto& pos : a.envelopePosition)
        pos = -1;
    a.initial = true;
    a.events = 0;
    a.upNextBlock = 0;
    panic();
}
Ticket Sampler::request() { return ++impl_->ticket; }
bool Sampler::publish(Ticket id, const std::array<Audition, kPads>& audio, const Mix& m, const SoundKeys& keys,
                      KitAudio* view) {
    auto& a = *impl_;
    const double target = a.rate.load();
    const auto current = [&] { return id != 0 && a.ticket.load() == id && a.invalid.load() < id; };
    if (!current() || target == 0 || !validMix(m))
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
        const float tune = m.pads[i].tune;
        const float duration = m.pads[i].independent ? m.pads[i].duration : 0;
        const bool reverse = m.pads[i].reverse;
        const auto family = m.pads[i].family;
        if (keys[i] != SoundKeys::value_type{} && keys[i] == saved.key && saved.tune == tune &&
            saved.duration == duration && saved.target == target && saved.gain == sound.gain &&
            saved.reverse == reverse && saved.family == family) {
            clip = saved.audio.lock();
            if (clip)
                continue;
        }
        auto rendered = std::make_shared<PreparedClip>();
        if (!a.converter.decode(*rendered, sound, target, current, std::exp2(tune / 12.)))
            return false;
        if (duration > 0) {
            const auto count =
                std::max(1., std::round(static_cast<double>(sound.left.size()) * target * duration / sound.sourceRate));
            if (count > std::numeric_limits<int>::max() ||
                !detail::stretch(rendered->audio, static_cast<int>(count), target, current))
                return false;
        }
        // Trim and loop points then refer to the reversed audio.
        if (reverse)
            std::reverse(rendered->audio.begin(), rendered->audio.end());
        // Calculate once, on the worker, from the decoded stereo source as recorded.
        // The same rendered clip serves both levels, including held loops.
        if (sound.gain > 0) {
            const float ratio = matchedGain(sound, family) / sound.gain;
            if (std::isfinite(ratio))
                rendered->matchRatio = ratio;
        }
        clip = std::move(rendered);
        saved = {keys[i], target, tune, sound.gain, duration, reverse, family, clip};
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
void Sampler::controls(const Mix& m, const SoundKeys& expected) {
    if (!validMix(m))
        return;
    impl_->mixes.writable() = {m, expected};
    impl_->mixes.publish();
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
void Sampler::beginEdit(std::size_t pad, EditCue cue, std::size_t point) {
    if (pad >= kPads || point >= AmpShape::capacity)
        return;
    impl_->requested.store(
        {++impl_->nextEdit, static_cast<std::uint8_t>(pad), cue, static_cast<std::uint8_t>(point), false});
}
void Sampler::endEdit() {
    auto& state = impl_->requested;
    auto job = state.load();
    auto done = job;
    done.finished = true;
    state.compare_exchange_strong(job, done);
}
void Sampler::cancelEdit() { impl_->requested.store({}); }
void Sampler::stop() {
    cancelEdit();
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
float Sampler::envelopePosition(std::size_t pad) const {
    return pad < kPads ? impl_->envelopePosition[pad].load(std::memory_order_relaxed) : -1.f;
}
void Sampler::panic() noexcept HBA_NONBLOCKING {
    auto& a = *impl_;
    a.requested.store({});
    a.seen = {};
    a.listening = kPads;
    a.fade();
    a.playing = false;
    a.clock = false;
    a.step = a.variation = -1;
}
void Sampler::begin(EditPlayback playback, double hostBpm) noexcept HBA_NONBLOCKING {
    auto& a = *impl_;
    if (playback == EditPlayback::offline) {
        a.requested.store({});
        a.listening = kPads;
        a.seen = {};
        a.playing = false;
        a.clock = false;
        a.step = a.variation = -1;
        a.events = 0;
        a.upNextBlock = 0;
        for (auto source : {mouse, beatClock, editor})
            for (std::size_t i = 0; i < kPads; ++i) {
                auto& v = a.layers[source][i];
                if (!v.active())
                    continue;
                a.position[i].store(-1, std::memory_order_relaxed);
                a.envelopePosition[i].store(-1, std::memory_order_relaxed);
                v = Voice{};
            }
    }
    if (a.halt.exchange(false)) {
        a.fade();
        a.clock = false;
        a.step = a.variation = -1;
    }
    if (a.banks.pull()) {
        const auto& bank = a.banks.current();
        if (a.listening < kPads && bank.clips[a.listening] != a.banks.previous().clips[a.listening])
            a.stopEdit();
        for (auto& layer : a.layers)
            for (std::size_t i = 0; i < kPads; ++i) {
                auto& v = layer[i];
                if (v.clip && v.clip != bank.clips[i].get())
                    v.fade(static_cast<int>(a.ms));
            }
    }
    if (a.mixes.pull() || a.initial) {
        const auto& m = a.mixes.current().mix;
        const int ramp = a.initial || a.idle() ? 0 : static_cast<int>(a.ms * 3);
        for (std::size_t i = 0; i < kPads; ++i) {
            const auto& p = m.pads[i];
            a.sends[i].route(p, ramp);
            a.gates[i].to(audible(m, i) ? 1 : 0, ramp);
            if (m.matchHits != a.mixes.previous().mix.matchHits)
                for (auto& layer : a.layers)
                    layer[i].match(m.matchHits, ramp);
            const auto& prior = a.mixes.previous().mix.pads[i];
            if (p.region == prior.region && p.custom == prior.custom && p.curve() == prior.curve())
                continue;
            if (a.mixes.current().expected[i] != a.mixes.previous().expected[i])
                continue;
            for (auto& layer : a.layers)
                layer[i].reshape(p, a.ms, &layer == &a.layers[editor] && a.seen.cue == EditCue::seam);
        }
        for (std::size_t i = 0; i < 2; ++i)
            a.buses[i].to(m.bus[i], ramp);
    }
    {
        const auto& m = a.mixes.current().mix;
        const double bpm = m.followHost && hostBpm > 0 ? std::clamp(hostBpm, 20., 400.) : m.tempo;
        a.tempo.store(bpm, std::memory_order_relaxed);
        if (a.clock && (bpm != a.bpm || m.swing != a.swing) && a.stepLength > 0) {
            const double next = a.ms * 60000. / bpm * stepBeats(static_cast<std::size_t>(a.step.load()), m.swing);
            a.until *= next / a.stepLength;
            a.stepLength = next;
        }
        a.bpm = bpm;
        a.swing = m.swing;
    }
    if (playback == EditPlayback::offline)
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
            v.fade(static_cast<int>(a.ms));
        a.clock = false;
        a.step = a.variation = -1;
    }
    if (a.playing && !a.clock) {
        a.clock = true;
        a.until = a.stepLength = 0;
        a.tick = 0;
    }
    a.readEdit(playback);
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
        if (a.listening < kPads)
            a.tickEdit();
        std::array<Frame, 2> groups{};
        for (std::size_t i = 0; i < kPads; ++i) {
            Frame f, edit;
            for (std::size_t source = 0; source < sources; ++source) {
                auto& v = a.layers[source][i];
                if (!v.active())
                    continue;
                const auto sample = v.next();
                auto& sum = source == editor ? edit : f;
                sum.left += sample.left;
                sum.right += sample.right;
            }
            const auto gate = static_cast<float>(a.gates[i].next());
            f.left = f.left * gate + edit.left;
            f.right = f.right * gate + edit.right;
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
    // If several sources overlap, display the most recent attack (least fraction elapsed).
    for (std::size_t i = 0; i < kPads; ++i) {
        float progress = -1, time = -1;
        for (const auto& layer : a.layers) {
            const auto& v = layer[i];
            if (!v.clip)
                continue;
            const auto length = static_cast<float>(v.clip->audio.size());
            const auto elapsed = static_cast<float>(v.bounds.start + v.elapsed) / length;
            if (time < 0 || elapsed < time) {
                time = elapsed;
                progress = static_cast<float>(v.cursor) / length;
            }
        }
        a.envelopePosition[i].store(time, std::memory_order_relaxed);
        a.position[i].store(progress, std::memory_order_relaxed);
    }
}
} // namespace kd
