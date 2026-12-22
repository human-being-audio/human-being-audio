// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Studio.h"
#include <hba/dsp/sample_exchange.h>

namespace afterbar {
class MidiOut {
    struct Event {
        int tick, key, velocity, end;
    };
    struct Sequence {
        int length = 0;
        Grid deviceGrid{0};
        std::vector<Event> events;
    };
    hba::dsp::SampleExchange<Sequence> exchange;
    std::array<Source, 17> published{};
    std::array<int, 17> publishedRanges{};
    std::array<drums::Map, 17> publishedMaps{};
    std::array<bool, 2048> active{};
    int held = 0;
    std::array<int, 16> wheels{};
    bool running = false, blocked = false;
    double expected = 0, nextHostTick = 0, deviceRate = 0;
    int64_t deviceFrame = 0;
    Grid publishedGrid{0};

  public:
    struct Message {
        int sample, channel, pitch, velocity;
    };
    // What JUCE's plug-in wrappers reserve for a block's MIDI at the least, and what a three-byte message takes of it.
    static constexpr int reservedBytes = 2048, messageBytes = 9;
    std::array<Message, 224> messages{};
    static_assert(224 * messageBytes <= reservedBytes);
    std::atomic<int> position{-1};
    std::atomic<bool> overflow{false}, missingClock{false};
    void publish(const Song& s, Send mode, bool deviceClock = false) {
        Sequence seq;
        if (deviceClock && mode != Send::off) {
            if (!s.grid.valid())
                throw std::runtime_error("Set a valid tempo and meter for standalone MIDI output.");
            seq.deviceGrid = s.grid;
        }
        std::array<Source, 17> clips{};
        std::array<int, 17> ranges{};
        std::array<drums::Map, 17> maps{};
        std::array<const Lane*, 17> owners{};
        if (mode != Send::off) {
            for (int i = 0; i < s.count(); ++i) {
                auto& l = s.lanes[size_t(i)];
                if (mode == Send::focus ? i != s.focus : !s.audible(i))
                    continue;
                auto c = l.selected();
                if (!c)
                    continue;
                if (c->notes.empty())
                    throw std::runtime_error("Choose MIDI on " + l.name + " before sending it to the host.");
                if (clips.at(size_t(l.channel)))
                    throw std::runtime_error("MIDI output needs a different channel for each part.");
                clips[size_t(l.channel)] = c;
                maps[size_t(l.channel)] = l.outputMap();
                owners[size_t(l.channel)] = &l;
                if (!c->bends.empty())
                    ranges[size_t(l.channel)] = l.bendRange;
            }
            if (clips == std::array<Source, 17>{})
                throw std::runtime_error("Select a MIDI clip before enabling MIDI output.");
            const auto samePerformance = [](const Source& a, const Source& b) {
                return a == b || (a && b && a->ticks() == b->ticks() && a->notes == b->notes && a->bends == b->bends &&
                                  a->bendRange == b->bendRange);
            };
            if (ranges == publishedRanges && maps == publishedMaps && seq.deviceGrid == publishedGrid &&
                !overflow.load() && std::equal(clips.begin(), clips.end(), published.begin(), samePerformance)) {
                published = std::move(clips);
                return;
            }
            for (int channel = 1; channel <= 16; ++channel) {
                auto& c = clips[size_t(channel)];
                if (!c)
                    continue;
                seq.length = std::max(seq.length, c->ticks());
                int bendKey = 2048 + channel - 1;
                for (auto b : c->bends)
                    if (b.tick < c->ticks())
                        seq.events.push_back({b.tick, bendKey, c->wheel(b.value, ranges[size_t(channel)]) - 8192, 0});
                if (!c->bends.empty() && (c->bends.back().value != 8192 || c->bends.back().tick == c->ticks()))
                    seq.events.push_back({c->ticks(), bendKey, 0, 0});
                try {
                    outputNotes(*c, maps[size_t(channel)], [&](Note n) {
                        int key = (channel - 1) * 128 + n.pitch;
                        seq.events.push_back({n.tick, key, n.velocity, n.tick + n.length});
                        seq.events.push_back({n.tick + n.length, key, 0, 0});
                    });
                } catch (const std::runtime_error& error) {
                    throw std::runtime_error(owners[size_t(channel)]->name + ". " + error.what());
                }
            }

            for (auto& e : seq.events)
                if (e.tick == seq.length)
                    e.tick = 0;
            std::stable_sort(seq.events.begin(), seq.events.end(), [](auto a, auto b) {
                auto order = [](Event e) { return e.key >= 2048 ? (e.velocity ? 2 : 1) : e.velocity ? 3 : 0; };
                return a.tick == b.tick ? order(a) < order(b) : a.tick < b.tick;
            });
        }
        if (mode == Send::off && clips == published)
            return;
        published = std::move(clips);
        publishedRanges = ranges;
        publishedMaps = maps;
        publishedGrid = seq.deviceGrid;
        exchange.writable() = std::move(seq);
        exchange.publish();
    }
    // The notes and bent wheels a stopped clock would release, one message each.
    int sounding() const noexcept HBA_NONBLOCKING { return held; }
    int render(Clock c, double rate, int frames, BeatWindow* beats = nullptr) noexcept HBA_NONBLOCKING {
        if (frames <= 0)
            return 0;
        const bool changed = exchange.pull();
        auto& seq = exchange.current();
        int count = 0;
        auto emit = [&](int frame, int key, int velocity) noexcept HBA_NONBLOCKING {
            if (key >= 2048) {
                auto& wheel = wheels[size_t(key - 2048)];
                held += int(velocity != 0) - int(wheel != 0);
                wheel = velocity;
                messages[size_t(count++)] = {frame, key - 2048 + 1, -1, velocity + 8192};
                return;
            }
            active[size_t(key)] = velocity != 0;
            held += velocity ? 1 : -1;
            messages[size_t(count++)] = {frame, key / 128 + 1, key % 128, velocity};
        };
        auto release = [&](int frame) noexcept HBA_NONBLOCKING {
            for (int i = 0; i < 16; ++i)
                if (wheels[size_t(i)])
                    emit(frame, 2048 + i, 0);
            if (held)
                for (int k = 0; k < 2048; ++k)
                    if (active[size_t(k)])
                        emit(frame, k, 0);
        };
        if (changed) {
            blocked = false;
            overflow = false;
        }
        const bool device = seq.deviceGrid.bpm > 0;
        if (device) {
            if (changed || !running || rate != deviceRate)
                deviceFrame = 0;
            deviceRate = rate;
            c = {true, seq.deviceGrid.bpm, double(deviceFrame) * seq.deviceGrid.bpm / (60. * rate), 0., 0, 0};
        }
        const bool valid = c.bpm >= 20 && c.bpm <= 400 && rate >= 8000 && std::isfinite(rate) && std::isfinite(c.ppq) &&
                           std::abs(c.ppq) < 1e10;
        missingClock.store(seq.length && c.playing && !valid);
        double step = c.bpm * resolution / (60. * rate), start = c.ppq * resolution;
        bool restart = changed || !running || (device && deviceFrame == 0) || std::abs(start - expected) > step * .51;
        if (!seq.length || !valid || !c.playing || blocked) {
            release(0);
            running = false;
            position = -1;
            return count;
        }
        const double cycle = seq.length * std::floor(start / seq.length);
        const double local = start - cycle;
        auto send = [&](int frame, const Event& e) noexcept HBA_NONBLOCKING {
            if (e.key >= 2048) {
                if (wheels[size_t(e.key - 2048)] == e.velocity)
                    return;
            } else if (!e.velocity && !active[size_t(e.key)])
                return;
            else if (e.velocity && active[size_t(e.key)])
                emit(frame, e.key, 0);
            if (e.velocity && count + held + 2 > int(messages.size())) {
                release(frame);
                overflow = blocked = true;
                position = -1;
                return;
            }
            emit(frame, e.key, e.velocity);
        };
        if (restart) {
            release(0);
            std::array<int, 16> values{};
            for (const auto& e : seq.events) {
                if (e.tick >= local - step * .5)
                    break;
                if (e.key >= 2048)
                    values[size_t(e.key - 2048)] = e.velocity;
                else if (e.velocity && e.end > local - step * .5)
                    send(0, e);
                if (blocked)
                    return count;
            }
            for (int i = 0; i < 16; ++i)
                if (values[size_t(i)]) {
                    send(0, {0, 2048 + i, values[size_t(i)], 0});
                    if (blocked)
                        return count;
                }
        }
        const int ticksPerBeat = 4 * resolution / seq.deviceGrid.denominator;
        const double spacing = 240. * rate / (c.bpm * seq.deviceGrid.denominator);
        // Adjacent host blocks must share one boundary. Independently rounding a half-sample
        // from two PPQ positions can either skip the attack or play it twice.
        const double first = restart ? start - .5 * step : nextHostTick;
        nextHostTick = start + (frames - .5) * step;
        auto frameAt = [&](double tick) noexcept HBA_NONBLOCKING {
            if (device)
                return std::round((cycle + tick) / ticksPerBeat * spacing) - double(deviceFrame);
            if (cycle + tick < first)
                return -1.;
            if (cycle + tick >= nextHostTick)
                return double(frames);
            return std::clamp(std::floor((tick - local) / step + .5), 0., double(frames - 1));
        };
        auto it = std::partition_point(seq.events.begin(), seq.events.end(),
                                       [&](auto& e) noexcept HBA_NONBLOCKING { return frameAt(e.tick) < 0; });
        for (double offset = 0; frameAt(offset) < frames; offset += seq.length, it = seq.events.begin()) {
            for (; it != seq.events.end(); ++it) {
                const auto frame = frameAt(it->tick + offset);
                if (frame >= frames)
                    break;
                send(int(frame), *it);
                if (blocked)
                    return count;
            }
        }
        if (device) {
            if (beats)
                *beats = {deviceFrame, spacing, seq.deviceGrid.numerator, INT64_MAX};
            deviceFrame += frames;
        }
        position = int(local);
        running = true;
        expected = start + frames * step;
        return count;
    }
};
} // namespace afterbar
