// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Score.h"
#include <nlohmann/json.hpp>
#include <numeric>
#include <sstream>
#include <hba/dsp/biquad.h>
#include <hba/dsp/extrema_ola.h>
#include <hba/dsp/pitch.h>
#include <hba/dsp/stft.h>

namespace afterbar {
using Json = nlohmann::json;
using Error = std::runtime_error;

SpaceMap measureSpace(const Clip& c) {
    if (c.sound && (c.use == SoundUse::local || c.sound->bars != c.bars))
        return {};
    const auto& wav = c.sound ? *c.sound : c;
    if (wav.audio.empty())
        return {};
    SpaceMap result;
    result.firstBar = c.soundStart() ? c.bars - 1 : 0;
    result.columns = wav.grid.ticks() / SpaceMap::step;
    const int count = (c.bars - result.firstBar) * result.columns;
    result.db.reserve(count);
    size_t start = c.soundStart();
    double peak = 0;
    for (int i = 0; i < count; ++i) {
        const int endTick = result.firstBar * wav.grid.ticks() + (i + 1) * SpaceMap::step;
        size_t end = i + 1 == count ? wav.audio.size() : wav.frameAt(endTick);
        if (end <= start || end > wav.audio.size() || (!wav.right.empty() && end > wav.right.size()))
            throw Error("The recording does not fit the clip grid.");
        // Sum powers so opposite stereo phases cannot cancel each other.
        double power = 0;
        for (auto* channel : {&wav.audio, &wav.right})
            if (!channel->empty())
                for (size_t j = start; j < end; ++j)
                    power += double((*channel)[j]) * (*channel)[j];
        power /= double(end - start);
        peak = std::max(peak, power);
        result.db.push_back(float(power));
        start = end;
    }
    if (peak <= 0)
        return {};
    for (auto& level : result.db)
        level = float(10. * std::log10(std::max(1.e-8, level / peak)));
    return result;
}

std::vector<std::pair<int, int>> SpaceMap::spans(int bar) const {
    std::vector<std::pair<int, int>> ranges;
    for (int col = 0; col < columns;) {
        if (!quiet(bar * columns + col)) {
            ++col;
            continue;
        }
        int first = col;
        while (col < columns && quiet(bar * columns + col))
            ++col;
        ranges.emplace_back(first * step, col * step);
    }
    return ranges;
}

std::string SpaceMap::cue(bool guide) const {
    if (std::none_of(db.begin(), db.end(), [](float level) { return level <= threshold; }))
        return {};
    std::ostringstream out;
    out << "Quiet spans in this recording by bar (1-based), [start tick,end tick) within each bar. "
        << "Measured sixteenths at least " << -threshold << " dB below its loudest sixteenth. ";
    if (guide)
        out << guidance;
    for (int bar = 0; bar < bars(); ++bar) {
        out << firstBar + bar + 1 << ":[";
        bool comma = false;
        for (auto [start, end] : spans(bar)) {
            if (comma)
                out << ',';
            out << '[' << start << ',' << end << ']';
            comma = true;
        }
        out << "] ";
    }
    return out.str();
}

std::string drumTail(const Clip& midi) {
    if (!midi.sound || midi.use == SoundUse::local || midi.sound->bars != midi.bars)
        return {};
    const auto& sound = *midi.sound;
    const auto first = midi.soundStart();
    const double rate = sound.sampleRate;
    auto power = [&](size_t a, size_t b) {
        double sum = 0;
        for (auto* channel : {&sound.audio, &sound.right})
            if (!channel->empty())
                for (size_t i = a; i < b; ++i)
                    sum += double((*channel)[i]) * (*channel)[i];
        return sum / (b - a);
    };
    std::vector<double> levels;
    for (size_t i = 0; i < midi.notes.size(); ++i) {
        auto start = sound.frameAt(midi.notes[i].tick);
        auto end = start + size_t(std::round(rate * .2));
        if (start < first || end > sound.audio.size() ||
            (i + 1 < midi.notes.size() && sound.frameAt(midi.notes[i + 1].tick) < end))
            continue;
        double attack = power(start, start + size_t(std::round(rate * .05)));
        if (attack < 1.e-8)
            continue;
        double tail = power(start + size_t(std::round(rate * .125)), end);
        levels.push_back(10. * std::log10(std::max(1.e-8, tail / attack)));
    }
    if (levels.size() < 3)
        return {};
    std::sort(levels.begin(), levels.end());
    int db = int(std::round((levels[levels.size() / 2] + levels[(levels.size() - 1) / 2]) * .5));
    return " Whole-kit relative RMS 125-200 ms vs first 50 ms, median over " + std::to_string(levels.size()) +
           " attacks with no intervening MIDI hits: " + std::to_string(db) +
           " dB (floor -80 dB). Allow space for audible tails. This measures the kit together, not any isolated piece.";
}

Json pack(const Clip& clip) {
    std::vector<std::vector<int>> bars(clip.bars);
    const auto width = clip.grid.ticks();
    for (auto note : clip.notes) {
        auto& bar = bars.at(note.tick / width);
        bar.insert(bar.end(), {note.tick % width, note.pitch, note.length, note.velocity});
    }
    Json compact = Json::array();
    for (auto i = bars.begin(); i != bars.end(); ++i) {
        auto previous = std::find(bars.begin(), i, *i);
        if (previous == i || i->empty())
            compact.push_back(*i);
        else
            compact.push_back(std::distance(bars.begin(), previous));
    }
    return compact;
}

// Spectral peaks can include overtones. Treat these as evidence, never a score.
struct Peaks {
    static constexpr int size = 32768;
    hba::dsp::RealFft<size> fft;
    std::array<float, size> re, im;
    void spectrum(const std::vector<float>& signal, int start, int count) {
        fft.prepare(std::bit_ceil(unsigned(count)));
        const int n = fft.size();
        std::fill_n(im.begin(), n, 0.f);
        std::fill_n(re.begin(), n, 0.f);
        for (int k = 0; k < count; ++k)
            re[k] = signal[start + k] * float(.5 - .5 * std::cos(6.283185307179586 * k / count));
        fft.transformComplex(re.data(), im.data(), false);
        for (int k = 0; k <= n / 2; ++k)
            re[k] = std::hypot(re[k], im[k]);
    }
    void append(Json& hit, const Clip& clip, int start) {
        const int count = std::min(int(clip.sampleRate * .14), int(clip.audio.size()) - start);
        if (count < clip.sampleRate * .06)
            return;
        spectrum(clip.audio, start, count);
        const int n = fft.size();
        float threshold = *std::max_element(re.begin(), re.begin() + n / 2) * .38f;
        for (int k = 1; k < n / 2 && hit.size() <= 8; ++k) {
            float a = re[k - 1], b = re[k], c = re[k + 1];
            if (b < threshold || b <= a || b <= c)
                continue;
            double hz = (k + .5 * (a - c) / (a - 2 * b + c)) * clip.sampleRate / n;
            if (hz >= 40 && hz <= 4000)
                hit.push_back(int(std::round(hba::dsp::hzToMidi(hz))));
        }
    }
};

// Report sustained partials, including pan. A spectral line alone does not establish a note or instrument.
Json partials(const Clip& clip) {
    auto left = std::make_unique<Peaks>(), right = std::make_unique<Peaks>();
    struct Ridge {
        int start{}, end{};
        float peak{}, pan{};
    };
    std::array<Ridge, 128> live{};
    Json spans = Json::array();
    const int hop = int(std::round(clip.sampleRate * .025)), window = hop * 5;
    auto ticks = [&](int frame) {
        return int(std::round(frame * clip.grid.bpm * resolution / (60 * clip.sampleRate)));
    };
    auto flush = [&](int p) {
        auto& hit = live[p];
        if (hit.peak)
            spans.push_back({ticks(hit.start), ticks(hit.end), p, int(std::round(10 * hit.pan))});
        hit = {};
    };
    for (int start = 0; start + window <= int(clip.audio.size()); start += hop) {
        left->spectrum(clip.audio, start, window);
        const bool stereo = !clip.right.empty();
        if (stereo)
            right->spectrum(clip.right, start, window);
        const auto& l = left->re;
        const auto& r = stereo ? right->re : l;
        auto mag = [&](int k) { return l[k] + r[k]; };
        const int n = left->fft.size();
        const int limit = std::min(n / 2, int(2400 * n / clip.sampleRate));
        float peak = 0;
        for (int k = 1; k < limit; ++k)
            peak = std::max(peak, mag(k));
        for (int k = 2; k < limit; ++k) {
            float a = mag(k - 1), b = mag(k), c = mag(k + 1);
            if (b < std::max(.24f * peak, .0005f * window) || b <= a || b <= c)
                continue;
            double hz = (k + .5 * (a - c) / (a - 2 * b + c)) * clip.sampleRate / n;
            if (hz < 30)
                continue;
            int p = int(std::round(hba::dsp::hzToMidi(hz)));
            auto& hit = live[p];
            if (!hit.peak)
                hit.start = start;
            hit.end = start + window;
            if (b > hit.peak) {
                hit.peak = b;
                hit.pan = (r[k] - l[k]) / b;
            }
        }
        for (int p = 0; p < 128; ++p)
            if (live[p].peak && live[p].end < start + window)
                flush(p);
    }
    for (int p = 0; p < 128; ++p)
        flush(p);
    std::sort(spans.begin(), spans.end());
    return spans;
}

// Absolute pitch in cents, kept separate from channel wheel values until a note anchors it.
std::vector<Bend> movement(const Clip& clip) {
    const int stride = std::max(1, int(clip.sampleRate / 12000));
    const double rate = clip.sampleRate / stride;
    const int width = int(rate * .050), hop = int(rate * .020);
    std::vector<float> samples(clip.audio.size() / stride);
    double left = 0, right = 0;
    for (auto v : clip.audio)
        left += v * v;
    for (auto v : clip.right)
        right += v * v;
    auto& data = left >= right ? clip.audio : clip.right;
    for (size_t i = 0; i < samples.size(); ++i) {
        for (int j = 0; j < stride; ++j)
            samples[i] += data[i * stride + j];
        samples[i] /= stride;
    }
    std::vector<Bend> result, span;
    auto flush = [&] {
        if (span.size() >= 5) {
            auto [lo, hi] =
                std::minmax_element(span.begin(), span.end(), [](auto a, auto b) { return a.value < b.value; });
            if (hi->value - lo->value >= 30)
                result.insert(result.end(), span.begin(), span.end());
        }
        span.clear();
    };
    for (int i = 0; i + width <= int(samples.size()); i += hop) {
        auto pitch = hba::dsp::estimateYinPitch(samples.data() + i, width, rate);
        if (pitch.confidence < .96 || !(pitch.hz > 0)) {
            flush();
            continue;
        }
        int cents = int(std::round(hba::dsp::hzToMidi(pitch.hz) * 100));
        if (!span.empty() && std::abs(cents - span.back().value) > 32)
            flush();
        int tick = int(std::round((i + width / 2) * resolution * clip.grid.bpm / (rate * 60)));
        span.push_back({tick, cents});
    }
    flush();
    return result;
}

// Samples where short-term power jumps, each placed at the start of its rise.
template <class Power> std::vector<int> rises(int frames, double rate, Power power) {
    const int hop = static_cast<int>(std::round(rate * 0.005));
    std::vector<int> found;
    double previous = 0;
    std::array<double, 4> sustain{};
    int next = 0;
    for (int i = 0; i + hop <= frames; i += hop) {
        double energy = 0;
        for (int j = i; j < i + hop; ++j)
            energy += power(j);
        if (i >= next && energy > hop * 1e-6 && energy > previous * 6 &&
            energy > 2 * *std::max_element(sustain.begin(), sustain.end())) {
            // A window can straddle silence and a downbeat. Locate the rise inside it.
            int onset = i;
            const auto floor = std::max(4 * previous, energy * 0.04) / hop;
            while (onset < i + hop - 1 && power(onset) < floor)
                ++onset;
            found.push_back(onset);
            next = i + 6 * hop;
        }
        sustain[(i / hop) % sustain.size()] = energy;
        previous = energy;
    }
    return found;
}

Json attacks(const Clip& clip, bool poly = false) {
    if (!clip.right.empty()) {
        Clip mid{clip.grid, clip.bars, {}, clip.audio, clip.sampleRate};
        double cross = 0;
        for (size_t i = 0; i < mid.audio.size(); ++i)
            cross += clip.audio[i] * clip.right[i];
        for (size_t i = 0; i < mid.audio.size(); ++i)
            mid.audio[i] = .5f * (mid.audio[i] + (cross < 0 ? -clip.right[i] : clip.right[i]));
        return attacks(mid, poly);
    }
    auto peaks = poly ? std::make_unique<Peaks>() : nullptr;
    const int frames = static_cast<int>(clip.audio.size());
    const int window = static_cast<int>(std::round(clip.sampleRate * 0.05));
    Json hits = Json::array();
    for (int onset : rises(frames, clip.sampleRate, [&](int j) { return clip.audio[j] * clip.audio[j]; })) {
        const int tick = static_cast<int>(std::round(onset * clip.grid.bpm * resolution / (60 * clip.sampleRate)));
        auto hit = Json::array({tick});
        if (peaks)
            peaks->append(hit, clip, onset);
        else {
            auto yin = hba::dsp::estimateYinPitch(clip.audio.data() + onset, std::min(window, frames - onset),
                                                  clip.sampleRate);
            if (yin.confidence >= 0.94 && yin.hz > 0)
                hit.push_back(static_cast<int>(std::round(hba::dsp::hzToMidi(yin.hz))));
        }
        hits.push_back(std::move(hit));
    }
    return hits;
}

// Sharp rises above 4 kHz, past every pitch measured here, as hats, cymbals and snares make. Each carries its
// level, so an echo reads as one. A kick rises below 4 kHz and does not show.
Json drumHits(const Clip& clip) {
    constexpr double corner = 4000;
    Json list = Json::array();
    if (clip.sampleRate < 3 * corner)
        return list;
    // Sum powers so opposite stereo phases cannot cancel each other.
    std::vector<float> power(clip.audio.size());
    for (auto* channel : {&clip.audio, &clip.right}) {
        // Fourth-order Butterworth.
        const auto first = hba::dsp::BiquadCoefs::highpass(corner, 0.5412, clip.sampleRate);
        const auto second = hba::dsp::BiquadCoefs::highpass(corner, 1.3066, clip.sampleRate);
        hba::dsp::BiquadState a, b;
        // Start as if the first sample had always been there, so a recording cut mid-sound does not click.
        if (!channel->empty())
            a = {-first.b0 * channel->front(), first.b2 * channel->front()};
        for (size_t i = 0; i < std::min(power.size(), channel->size()); ++i) {
            const double v = b.process(second, a.process(first, (*channel)[i]));
            power[i] += static_cast<float>(v * v);
        }
    }
    const int frames = static_cast<int>(power.size());
    const auto onsets = rises(frames, clip.sampleRate, [&](int j) { return power[j]; });
    const int span = static_cast<int>(std::round(clip.sampleRate * 0.02));
    std::vector<double> levels;
    for (int onset : onsets)
        levels.push_back(std::accumulate(power.begin() + onset, power.begin() + std::min(frames, onset + span), 0.));
    const double loudest = levels.empty() ? 1 : *std::max_element(levels.begin(), levels.end());
    for (size_t i = 0; i < onsets.size(); ++i)
        list.push_back({static_cast<int>(std::round(onsets[i] * clip.grid.bpm * resolution / (60 * clip.sampleRate))),
                        static_cast<int>(std::round(10 * std::log10(std::max(1e-9, levels[i] / loudest))))});
    return list;
}

void appendBends(Clip& dest, const Clip& src, int offset) {
    if (src.bends.empty())
        return;
    const bool reset = src.bends.back().value != 8192;
    if (src.bends.size() + dest.bends.size() + int(reset) > maxNotes)
        throw std::runtime_error("The combined part exceeds 16384 pitch wheel events.");
    for (auto e : src.bends)
        dest.bends.push_back({offset + e.tick, src.wheel(e.value, dest.bendRange)});
    if (reset)
        dest.bends.push_back({offset + src.ticks(), 8192});
}

Clip joined(const std::vector<const Clip*>& sections) {
    if (sections.empty())
        throw Error("Join needs MIDI with the same tempo, meter and channel type.");
    Clip out{sections.front()->grid};
    out.drums = sections.front()->drums;
    out.bendRange = 0;
    for (auto* section : sections)
        out.bendRange = std::max(out.bendRange, section->bendRange);
    for (auto* section : sections) {
        if (section->grid != out.grid || section->drums != out.drums || section->notes.empty())
            throw Error("Join needs MIDI with the same tempo, meter and channel type.");
        if (out.bars + section->bars > 128 || out.notes.size() + section->notes.size() > maxNotes)
            throw Error("Join exceeds 128 bars or 16384 notes.");
        appendBends(out, *section, out.ticks());
        for (auto n : section->notes) {
            n.tick += out.ticks();
            out.notes.push_back(n);
        }
        out.bars += section->bars;
    }
    return out;
}

Json output(const Json& body) {
    if (!body.is_object() || body.value("status", "") != "completed")
        throw Error("OpenAI returned an incomplete response. Generate again.");
    std::string text;
    for (auto& item : body.at("output")) {
        if (item.at("type") != "message")
            continue;
        for (auto& part : item.at("content")) {
            if (part.at("type") == "refusal")
                throw Error("OpenAI declined this request. Change the brief and generate again.");
            if (part.at("type") == "output_text")
                text += part.at("text").get<std::string>();
        }
    }
    return Json::parse(text, nullptr, false);
}
Clip parseScore(const Json& score, Grid grid, const Plan& plan, std::string* repairs = nullptr, bool mono = false) {
    if (!score.is_object() || score.size() != 1 || !score.contains("bars") || !score.at("bars").is_array() ||
        score.at("bars").size() != static_cast<size_t>(plan.bars))
        throw Error("The reply did not contain the requested bars.");
    Clip clip{grid, plan.bars};
    clip.drums = plan.drums;
    int trimmed = 0, omitted = 0;
    int index = 0;
    for (const auto& bar : score.at("bars")) {
        const auto error = "Invalid MIDI in bar " + std::to_string(index + 1) + ". ";
        if (!bar.is_array() || bar.size() % 4)
            throw Error(error + "Expected groups of four integers.");
        for (size_t i = 0; i < bar.size(); i += 4) {
            auto read = [&](int field, int low, int high) {
                const auto& n = bar[i + field];
                if (!n.is_number_integer() || n < low || n > high)
                    throw Error(error + "Note value or timing outside the allowed range.");
                return n.get<int>();
            };
            int tick = index * grid.ticks() + read(0, 0, grid.ticks() - 1);
            Note note{tick, read(1, 0, 127), read(2, 1, std::numeric_limits<int>::max()), read(3, 1, 127)};
            if (plan.drums && (note.pitch < 35 || note.pitch > 81)) {
                if (!repairs)
                    throw Error(error + "Drum key outside the allowed range.");
                ++omitted;
                continue;
            }
            if (clip.notes.size() >= maxNotes)
                throw Error("Too many notes.");
            clip.notes.push_back(note);
        }
        ++index;
    }
    if (clip.notes.empty())
        throw Error("The model returned only rests.");
    const auto earlier = [](Note a, Note b) { return a.tick < b.tick; };
    if (!std::is_sorted(clip.notes.begin(), clip.notes.end(), earlier)) {
        if (!repairs)
            throw Error("Out-of-order notes.");
        std::stable_sort(clip.notes.begin(), clip.notes.end(), earlier);
        *repairs += "Sorted note starts. ";
    }
    std::array<int, 128> next;
    next.fill(clip.ticks());
    for (auto it = clip.notes.rbegin(); it != clip.notes.rend(); ++it) {
        auto& limit = next[mono ? 0 : it->pitch];
        if (it->tick == limit)
            throw Error(std::string(mono ? "A monophonic overlap" : "A duplicate pitch") + " in bar " +
                        std::to_string(it->tick / grid.ticks() + 1) + ".");
        if (it->length > limit - it->tick) {
            if (!repairs)
                throw Error("Overlapping notes or release beyond the end.");
            it->length = limit - it->tick;
            ++trimmed;
        }
        limit = it->tick;
    }
    if (trimmed)
        *repairs += "Trimmed " + std::to_string(trimmed) + (trimmed == 1 ? " release. " : " releases. ");
    if (omitted)
        *repairs += "Omitted " + std::to_string(omitted) + (omitted == 1 ? " non-GM hit. " : " non-GM hits. ");
    return clip;
}
} // namespace afterbar
