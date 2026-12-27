// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Studio.h"
#include <hba/dsp/sample_exchange.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/control.h>

namespace afterbar {
class Preview {
    struct Curve {
        int frame;
        double multiplier, intercept;
        double at(int frameIndex) const noexcept HBA_NONBLOCKING { return multiplier * frameIndex + intercept; }
    };
    struct Tone {
        int start{}, end{};
        double step{};
        float volume{}, noise{};
        size_t node{}, limit{};
        double origin{};
    };
    struct Stem {
        Source owner;
        const float *pcm, *right;
        int frames, start, end;
        double ratio;
    };
    struct Sequence {
        double rate{}, samplesPerTick{};
        int end{}, cursor{};
        Grid grid;
        bool print = false, sectionLoop = false;
        unsigned revision{};
        size_t first{};
        std::vector<Tone> held;
        std::vector<Tone> tones;
        std::vector<Curve> curves;
        std::vector<Stem> stems;
    };

  public:
    bool ready() const { return rendered.load() == revision; }
    std::atomic<int> position{-1};
    std::atomic<bool> looping{false};
    void stop() {
        queue.writable() = {};
        queue.writable().revision = ++revision;
        queue.publish();
    }
    void start(const Clip& clip, double rate) { start(Timeline{{std::make_shared<Clip>(clip), 0, 0, 0}}, rate); }
    void start(const Timeline& path, double rate, int tick = 0, bool print = false, int loopTicks = 0) {
        if (!(rate >= 8000 && rate <= 192000) || path.empty())
            throw std::runtime_error("Select music and start the audio device.");
        const auto grid = path.front().clip->grid;
        const double scale = rate * 60 / (grid.bpm * resolution);
        auto frame = [scale](int tick) {
            if (scale * tick > 2147483646.)
                throw std::runtime_error("This sequence exceeds the preview length limit.");
            return static_cast<int>(std::round(scale * tick));
        };
        Sequence seq{};
        seq.rate = rate;
        seq.samplesPerTick = scale;
        seq.grid = grid;
        seq.print = print;
        for (auto& part : path) {
            const auto& clip = *part.clip;
            if (clip.grid != grid)
                throw std::runtime_error("Preview needs one tempo and meter. Check your selected clips.");
            int endTick = frame(clip.ticks() + part.offset);
            seq.end = std::max(seq.end, endTick);
            if (!clip.audio.empty()) {
                const size_t first = print ? clip.frameAt(tick) : 0;
                if (first >= clip.audio.size())
                    throw std::runtime_error("Seek inside the recording.");
                auto& right = clip.right.empty() ? clip.audio : clip.right;
                seq.stems.push_back({part.clip, clip.audio.data() + first, right.data() + first,
                                     int(clip.audio.size() - first), frame(print ? tick : part.offset), endTick,
                                     clip.sampleRate / rate});
            }
            const auto root = seq.curves.size();
            seq.curves.push_back({0, 1, 0});
            for (auto b : clip.bends) {
                int f = frame(part.offset + b.tick);
                double ratio = std::exp2((b.value - 8192.) * clip.bendRange / (8192. * 12.));
                seq.curves.push_back({f, ratio, seq.curves.back().at(f) - f * ratio});
            }
            size_t curve = root;
            for (auto n : clip.notes) {
                n.tick += part.offset;
                const int start = frame(n.tick);
                int end = frame(n.tick + n.length);
                double hz = hba::dsp::midiToHz(n.pitch);
                float noise = 0;
                if (clip.drums) {
                    hz = n.pitch <= 36 ? 62 : 180;
                    noise = n.pitch <= 36 ? 0.03f : n.pitch <= 40 ? 0.67f : 1.f;
                    end = start + std::min(end - start, static_cast<int>(rate * 0.15));
                }
                while (curve + 1 < seq.curves.size() && seq.curves[curve + 1].frame <= start)
                    ++curve;
                seq.tones.push_back({start, end, 6.283185307179586 * hz / rate, 0.15f * float(n.velocity) / 127.f,
                                     noise, curve, seq.curves.size(), seq.curves[curve].at(start)});
            }
        }
        if (loopTicks > 0) {
            seq.end = std::min(seq.end, frame(loopTicks));
            seq.sectionLoop = true;
        }
        std::sort(seq.tones.begin(), seq.tones.end(), [](auto& a, auto& b) { return a.start < b.start; });
        if (tick < 0 || (seq.cursor = frame(tick)) >= seq.end)
            throw std::runtime_error("Seek inside the phrase.");
        std::vector<int> ends;
        for (auto& tone : seq.tones) {
            std::erase_if(ends, [&](int end) { return end <= tone.start; });
            if (ends.size() >= voices.size())
                throw std::runtime_error("Preview supports up to 32 simultaneous notes.");
            ends.push_back(tone.end);
            if (tone.start < seq.cursor) {
                ++seq.first;
                if (tone.end > seq.cursor) {
                    auto held = tone;
                    while (held.node + 1 < held.limit && seq.curves[held.node + 1].frame <= seq.cursor)
                        ++held.node;
                    seq.held.push_back(held);
                }
            }
        }
        seq.revision = ++revision;
        queue.writable() = std::move(seq);
        queue.publish();
    }

    bool mix(float* left, float* right, int count, double rate, BeatWindow* beats = nullptr,
             float level = 1.f) noexcept HBA_NONBLOCKING {
        if (!take(rate, level))
            return false;
        const auto& seq = queue.current();
        if (gain.target != level)
            gain.to(level, int(rate * .005));
        const bool loop = seq.sectionLoop || looping.load(std::memory_order_relaxed);
        if (beats && !seq.print)
            *beats = {sample, seq.samplesPerTick * (4 * resolution / seq.grid.denominator), seq.grid.numerator, seq.end,
                      loop};
        for (int i = 0; i < count && sample < seq.end; ++i) {
            for (size_t v = 0; v < active;)
                if (voices[v].end <= sample)
                    voices[v] = voices[--active];
                else
                    ++v;
            while (next < seq.tones.size() && seq.tones[next].start == sample)
                voices[active++] = seq.tones[next++];
            float sum = 0, l = 0, r = 0;
            for (auto& stem : seq.stems) {
                if (sample < stem.start || sample >= stem.end)
                    continue;
                const double index = (sample - stem.start) * stem.ratio;
                int a = std::min(int(index), stem.frames - 1), b = std::min(a + 1, stem.frames - 1);
                const auto read = [&](const float* data) noexcept HBA_NONBLOCKING {
                    return .55f * (data[a] + float(index - a) * (data[b] - data[a]));
                };
                l += read(stem.pcm);
                r += read(stem.right);
            }
            for (size_t v = 0; v < active; ++v) {
                auto& tone = voices[v];
                const int age = sample - tone.start;
                const float envelope =
                    std::min(1.f, std::min(float(age / (0.002 * rate)), float((tone.end - sample) / (0.008 * rate))));
                seed = 1664525u * seed + 1013904223u;
                const float noise = float(seed >> 8) / 8388608.f - 1.f;
                double time = age / rate;
                while (tone.node + 1 < tone.limit && seq.curves[tone.node + 1].frame <= sample)
                    ++tone.node;
                double phase = (seq.curves[tone.node].at(sample) - tone.origin) * tone.step;
                if (tone.noise > 0 && tone.noise < .1f)
                    phase += 10. * (1. - std::exp(-75. * time));
                const float wave = float(.8 * std::sin(phase) + .2 * std::sin(2 * phase) * std::exp(-8. * time));
                sum += tone.volume * envelope *
                       float(tone.noise > 0 ? 1.8 * std::exp(-26 * time) : .65 + .35 * std::exp(-4 * time)) *
                       (wave + (noise - wave) * tone.noise);
            }
            const auto limit = [](float x) noexcept HBA_NONBLOCKING { return x / (1.f + std::abs(x)); };
            const float amplitude = float(gain.next());
            left[i] += amplitude * limit(sum + (right ? l : (l + r) * .5f));
            if (right)
                right[i] += amplitude * limit(sum + r);
            if (++sample == seq.end && loop) {
                sample = seq.print ? seq.cursor : 0;
                next = active = 0;
            }
        }
        report();
        return seq.print;
    }
    // A block none of it is heard in (a host's bypass): it waits where it is, and a start or a stop is still taken.
    void rest(double rate, float level) noexcept HBA_NONBLOCKING {
        if (take(rate, level))
            report();
    }

  private:
    // Takes what the editor last asked for. False with nothing to play.
    bool take(double rate, float level) noexcept HBA_NONBLOCKING {
        if (queue.pull()) {
            const auto& seq = queue.current();
            gain.snap(level);
            sample = seq.cursor;
            next = seq.first;
            active = 0;
            for (auto tone : seq.held)
                voices[active++] = tone;
        }
        const auto& seq = queue.current();
        if (rate == seq.rate && sample < seq.end)
            return true;
        position.store(-1);
        rendered.store(seq.revision);
        return false;
    }
    void report() noexcept HBA_NONBLOCKING {
        const auto& seq = queue.current();
        position.store(sample >= seq.end ? -1 : static_cast<int>(sample / seq.samplesPerTick));
        rendered.store(seq.revision);
    }

    hba::dsp::Ramp gain;
    unsigned revision = 0;
    std::atomic<unsigned> rendered{0};
    hba::dsp::SampleExchange<Sequence> queue;
    std::array<Tone, 32> voices{};
    size_t next{}, active{};
    int sample{};
    unsigned seed = 1;
};
} // namespace afterbar
