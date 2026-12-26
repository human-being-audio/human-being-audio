// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "Click.h"
#include <hba/dsp/nonblocking.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <optional>
#include <memory>
#include <vector>

namespace afterbar {
constexpr int resolution = 960;
constexpr float silenceThreshold = 0.00003f;
constexpr int maxLanes = 16;
constexpr int maxNotes = 16384;
constexpr int maxSeconds = 150;
constexpr int maxFrames = 18'000'000;
constexpr double gridSlack = 2.; // frames a recording may differ from its bars

struct Note {
    int tick, pitch, length, velocity;
    bool operator==(const Note&) const = default;
};

struct Grid {
    double bpm = 120;
    int numerator = 4, denominator = 4;
    int ticks() const { return 4 * resolution * numerator / denominator; }
    bool valid() const {
        return bpm >= 20 && bpm <= 400 && numerator >= 1 && numerator <= 32 &&
               (denominator == 2 || denominator == 4 || denominator == 8 || denominator == 16);
    }
    bool operator==(const Grid&) const = default;
};

constexpr bool validBendRange(int range) {
    return (range >= 1 && range <= 24) || range == 36 || range == 48 || range == 96;
}

struct Bend {
    int tick, value;
    bool operator==(const Bend&) const = default;
};
enum class SoundUse { local, last, full };
struct Clip {
    Grid grid{};
    int bars = 0;
    std::vector<Note> notes{};
    std::vector<float> audio{};
    double sampleRate = 0;
    bool drums = false;
    std::vector<float> right{};
    std::vector<Bend> bends{};
    int bendRange = 2;
    std::shared_ptr<const Clip> sound{};
    SoundUse use = SoundUse::local;
    auto findNote(const Note& target) const {
        return std::ranges::find_if(notes, [&](const Note& event) { return event == target; });
    }
    size_t frameAt(int tick) const { return size_t(std::round(tick * 60. * sampleRate / (resolution * grid.bpm))); }
    double gridFrames() const { return ticks() * 60. * sampleRate / (resolution * grid.bpm); }
    bool fitsGrid() const { return std::abs(gridFrames() - double(audio.size())) <= gridSlack; }
    void fitGrid() {
        if (fitsGrid())
            return;
        audio.resize(frameAt(ticks()));
        if (!right.empty())
            right.resize(audio.size());
    }
    bool alignedPrint() const { return sound && sound->bars == bars; }
    size_t soundStart() const {
        if (!sound || use != SoundUse::last || sound->bars <= 1)
            return 0;
        return sound->frameAt((sound->bars - 1) * grid.ticks());
    }
    int wheel(int value, int target) const {
        if (!validBendRange(target))
            throw std::runtime_error("Check the instrument bend range.");
        int mapped = 8192 + int(std::round((value - 8192.) * bendRange / target));
        if (mapped < 0 || mapped > 16384)
            throw std::runtime_error(
                "The bend exceeds your instrument range. Increase Bend on the part and match the instrument.");
        return std::min(16383, mapped);
    }
    int ticks() const { return bars * grid.ticks(); }
};

struct Clock {
    bool playing;
    double bpm, ppq, downbeat;
    int numerator, denominator;
};

enum class State {
    idle,
    waiting,
    writing,
    recording,
    ready,
    missingClock,
    interrupted,
    tooLong,
    overflow,
    channels,
    resolutionLoss
};

// Only the immutable prefix published at block end is visible while recording.
// Note lengths can still change on release, so those fields are read and written atomically.
// Only the audio thread can claim 'writing', and it never waits for the UI.
class Capture {
  public:
    State state() const { return phase.load(); }

    float inputPeak() const { return peak.load(std::memory_order_relaxed); }
    bool multichannel() const { return !assignments.empty(); }
    struct Trace {
        struct Played {
            Note note;
            int lane;
        };
        struct Peak {
            float left{}, right{};
        };
        static constexpr int columns = 1152;
        std::array<Peak, columns> envelope{};
        std::vector<Played> notes;
        Grid grid{};
        int bars = 0, frames = 0, ticks = 0, remaining = -1;
        bool audio = false;
        int leadBars = -1;
        float progress() const { return bars ? std::min(1.f, float(ticks) / (float(grid.ticks() * bars))) : 0; }
    };
    void trace(Trace& t) {
        const auto pos = prefix.load(std::memory_order_acquire);
        t.bars = data.bars;
        if (deviceGrid) {
            t.grid = *deviceGrid;
            t.leadBars = leadBars;
        }
        t.audio = !data.audio.empty();
        t.remaining = countdown.load(std::memory_order_relaxed);
        if (!pos)
            return;
        t.grid = data.grid;
        t.ticks = int(pos >> 32);
        const int size = int(pos & 0xffffffffu);
        if (t.audio) {
            const auto width = Trace::columns * data.grid.bpm * resolution / (60. * data.sampleRate * data.ticks());
            for (; t.frames < size; ++t.frames) {
                auto& column = t.envelope[size_t(std::min(Trace::columns - 1, int(width * t.frames)))];
                column.left = std::max(column.left, std::abs(data.audio[size_t(t.frames)]));
                column.right = std::max(column.right, std::abs(data.right[size_t(t.frames)]));
            }
        } else {
            t.notes.resize(size_t(size));
            for (int i = 0; i < size; ++i) {
                auto& n = data.notes[size_t(i)];
                auto len = std::atomic_ref<int>(n.length).load(std::memory_order_relaxed);
                t.notes[size_t(i)] = {{n.tick, n.pitch, std::min(len, std::max(1, t.ticks - n.tick)), n.velocity},
                                      multichannel() ? routes[assignments[size_t(i)]] : -1};
            }
        }
    }
    void arm(int bars, bool audio, double rate, std::array<int, maxLanes> channels = {},
             std::optional<Grid> countIn = {}, int countBars = 1) {
        if (countBars < 0 || countBars > 2)
            throw std::runtime_error("Choose zero, one or two bars of count-in.");
        if (countIn && !countIn->valid())
            throw std::runtime_error("Choose a valid tempo and meter.");
        if (state() != State::idle || bars < 1 || bars > 128 || !(rate >= 8000 && rate <= 192000))
            throw std::runtime_error("Start the audio device and select 1 to 128 bars.");
        deviceGrid = countIn;
        leadBars = countBars;
        deviceFrames = 0;
        assignments.clear();
        routes.fill(-1);
        if (channels != std::array<int, maxLanes>{}) {
            int size = maxLanes;
            while (!channels[size_t(size - 1)])
                --size;
            for (int i = 0; i < size; ++i) {
                auto ch = channels[size_t(i)];
                if (audio || ch < 1 || ch > 16 || routes[size_t(ch)] != -1)
                    throw std::runtime_error("Give each part its own Channel before recording.");
                routes[size_t(ch)] = i;
            }
            assignments.resize(maxNotes);
        }
        data = {};
        if (deviceGrid)
            data.grid = *deviceGrid;
        data.bars = bars;
        data.sampleRate = rate;
        if (audio) {
            data.audio.resize(size_t(std::min(maxFrames, static_cast<int>(maxSeconds * rate))));
            data.right.resize(data.audio.size());
        } else {
            data.notes.resize(maxNotes);
            data.bends.resize(maxNotes);
            bendChannels.resize(maxNotes);
        }
        channel = count = bendCount = samples = 0;
        held.fill(-1);
        releases.fill(0);
        prefix.store(0);
        countdown.store(countIn ? countIn->numerator * leadBars : -1);
        peak.store(audio ? 0.f : -1.f);
        phase.store(State::waiting);
    }

    bool reset() {
        auto s = state();
        return s != State::writing && phase.compare_exchange_strong(s, State::idle);
    }

    Clip take() {
        if (state() != State::ready)
            throw std::runtime_error("Capture is incomplete.");
        data.notes.resize(size_t(count));
        data.bends.resize(size_t(bendCount));
        data.bends.shrink_to_fit();
        if (!data.audio.empty()) {
            data.audio.resize(size_t(samples));
            data.right.resize(size_t(samples));
            // A host may round the tempo it shows, so the bars it plays are not quite as long as the grid's.
            data.fitGrid();
        }
        data.audio.shrink_to_fit();
        if (data.audio == data.right)
            data.right.clear();
        data.right.shrink_to_fit();
        phase.store(State::idle);
        return std::move(data);
    }

    std::array<Clip, maxLanes> takeBand() {
        if (!multichannel())
            throw std::runtime_error("Arm multichannel capture first.");
        auto flat = take();
        std::array<Clip, maxLanes> clips;
        for (auto& c : clips) {
            c.grid = flat.grid;
            c.bars = flat.bars;
        }
        for (size_t j = 0; j < flat.notes.size(); ++j) {
            auto& c = clips[size_t(routes[assignments[j]])];
            c.drums = assignments[j] == 10;
            c.notes.push_back(flat.notes[j]);
        }
        for (size_t i = 0; i < flat.bends.size(); ++i)
            clips[size_t(routes[bendChannels[i]])].bends.push_back(flat.bends[i]);
        return clips;
    }

    bool begin(Clock c, int frames, double rate, BeatWindow* beats = nullptr) noexcept HBA_NONBLOCKING {
        auto s = phase.load();
        if ((s != State::waiting && s != State::recording) || !phase.compare_exchange_strong(s, State::writing))
            return false;
        if (deviceGrid) {
            if (rate != data.sampleRate)
                return finish(State::missingClock);
            const auto grid = *deviceGrid;
            const double spacing = 240. * rate / (grid.bpm * grid.denominator);
            const auto lead = int64_t(std::round(spacing * (grid.numerator * leadBars)));
            const auto end = int64_t(std::round(spacing * (grid.numerator * (leadBars + data.bars))));
            if (!data.audio.empty() && end - lead > int64_t(data.audio.size()))
                return finish(State::tooLong);
            const auto frame = deviceFrames;
            deviceFrames += frames;
            if (beats)
                *beats = {frame, spacing, grid.numerator, end, false, lead};
            if (deviceFrames <= lead) {
                const auto remaining =
                    grid.numerator * leadBars - int(std::floor((double(deviceFrames) - .5) / spacing));
                countdown.store(remaining, std::memory_order_relaxed);
                return finish(State::waiting);
            }
            countdown.store(0, std::memory_order_relaxed);
            step = grid.bpm / (60. * rate);
            block = (double(frame - lead)) * step;
            first = int(std::max<int64_t>(0, lead - frame));
            last = int(std::min<int64_t>(frames, end - frame));
            outcome = deviceFrames >= end ? State::ready : State::recording;
            return true;
        }
        if (!c.playing) {
            countdown.store(-1, std::memory_order_relaxed);
            return finish(s == State::waiting ? State::waiting : State::interrupted);
        }
        const Grid grid{c.bpm, c.numerator, c.denominator};
        if (!grid.valid() || !std::isfinite(c.ppq) || !std::isfinite(c.downbeat) || rate != data.sampleRate)
            return finish(State::missingClock);
        step = c.bpm / (60 * rate);
        const double quarters = grid.ticks() / double(resolution);
        if (s == State::waiting) {
            const double delta = c.ppq - c.downbeat;
            if (delta < -step || delta > quarters + step)
                return finish(State::missingClock);
            start = c.downbeat + (delta > step * 0.5 ? quarters : 0.);
            if (start - c.ppq >= (frames - 0.5) * step) {
                countdown.store(int(std::ceil((start - c.ppq) * grid.denominator / 4)), std::memory_order_relaxed);
                return finish(State::waiting);
            }
            countdown.store(0, std::memory_order_relaxed);
            data.grid = grid;
            if (!data.audio.empty() && quarters * data.bars / step > double(data.audio.size()) + 0.5)
                return finish(State::tooLong);
        } else if (grid != data.grid || std::abs(c.ppq - next) > 1.5 * step) {
            return finish(State::interrupted);
        }
        block = c.ppq - start;
        next = c.ppq + frames * step;
        first = static_cast<int>(std::clamp(std::round(-block / step), 0., double(frames)));
        const auto remaining = std::round((quarters * data.bars - block) / step);
        last = static_cast<int>(std::clamp(remaining, 0., double(frames)));
        outcome = remaining <= frames ? State::ready : State::recording;
        return true;
    }

    void midi(int frame, int status, int pitch, int velocity) noexcept HBA_NONBLOCKING {
        if (data.notes.empty() || frame < first || frame >= last || pitch < 0 || pitch > 127)
            return;
        const int op = status & 0xf0;
        if (op != 0x80 && op != 0x90 && op != 0xe0)
            return;
        const bool on = op == 0x90 && velocity > 0;
        const int ch = (status & 15) + 1;
        if (assignments.empty() ? (channel && ch != channel) : routes[size_t(ch)] < 0) {
            if (on)
                outcome = State::channels;
            return;
        }
        int tick = static_cast<int>(std::round((block + frame * step) * resolution));
        if (op == 0xe0) {
            if (bendCount >= maxNotes) {
                outcome = State::overflow;
                return;
            }
            channel = ch;
            bendChannels[size_t(bendCount)] = std::uint8_t(ch);
            data.bends[size_t(bendCount++)] = {std::clamp(tick, 0, data.ticks()), pitch + 128 * velocity};
            return;
        }
        int key = 128 * (ch - 1) + pitch;
        auto& slot = held[size_t(key)];
        if (slot >= 0) {
            auto& note = data.notes[size_t(slot)];
            int duration = std::max(1, tick - note.tick);
            std::atomic_ref<int>(note.length).store(duration, std::memory_order_relaxed);
            releases[size_t(key)] = note.tick + duration;
            slot = -1;
        }
        if (!on)
            return;
        if (count >= maxNotes) {
            outcome = State::overflow;
            return;
        }
        channel = ch;
        data.drums = ch == 10;
        tick = std::clamp(tick, 0, data.ticks() - 1);
        if (releases[size_t(key)] > tick) {
            outcome = State::resolutionLoss;
            return;
        }
        if (!assignments.empty())
            assignments[size_t(count)] = std::uint8_t(ch);
        slot = count++;
        data.notes[size_t(slot)] = {tick, pitch, data.ticks() - tick, velocity};
    }

    void audio(const float* left, const float* right) noexcept HBA_NONBLOCKING {
        if (data.audio.empty())
            return;
        if (samples + last - first > static_cast<int>(data.audio.size())) {
            outcome = State::tooLong;
            return;
        }
        float level = peak.load(std::memory_order_relaxed);
        for (int i = first; i < last; ++i) {
            const float l = std::isfinite(left[i]) ? left[i] : 0.f;
            const float r = std::isfinite(right[i]) ? right[i] : 0.f;
            data.audio[size_t(samples)] = l;
            data.right[size_t(samples++)] = r;
            level = std::max(level, std::max(std::abs(l), std::abs(r)));
        }
        peak.store(level, std::memory_order_relaxed);
    }

    void end() noexcept HBA_NONBLOCKING {
        const auto elapsed = std::uint64_t(std::clamp((block + last * step) * resolution, 0., double(data.ticks())));
        prefix.store((elapsed << 32) | std::uint32_t(data.audio.empty() ? count : samples), std::memory_order_release);
        finish(outcome);
    }

  private:
    bool finish(State result) noexcept HBA_NONBLOCKING {
        phase.store(result);
        return false;
    }
    static_assert(std::atomic<int>::is_always_lock_free && std::atomic<float>::is_always_lock_free);
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free && std::atomic_ref<int>::is_always_lock_free);
    std::atomic<std::uint64_t> prefix{0};
    std::atomic<int> countdown{-1};
    std::atomic<float> peak{-1.f};
    std::atomic<State> phase{State::idle};
    State outcome{};
    std::optional<Grid> deviceGrid;
    std::int64_t deviceFrames = 0;
    int leadBars = 0;
    Clip data;
    std::array<int, 128 * 16> held{}, releases{};
    std::array<int, 17> routes{};
    std::vector<unsigned char> assignments, bendChannels;
    int bendCount = 0;
    int channel{}, count{}, samples{}, first{}, last{};
    double start{}, block{}, next{}, step{};
};
} // namespace afterbar
