// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "cl/smf.h"

#include "cl/engine.h"
#include "cl/groove_state.h"
#include "cl/hits.h"
#include "cl/pattern.h"
#include "cl/phrase.h"
#include "cl/render.h"
#include "cl/resolve.h"

#include <hba/core/smf.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace cl {

namespace {
struct ClipNote {
    std::uint8_t note = 0;
    std::uint8_t velocity = 0;
    std::uint32_t start = 0;
    std::uint32_t end = 0;
};
} // namespace

std::vector<std::uint8_t> exportSmf(const Params& params, const ModRoutes& routes, const MotionCurves& curves,
                                    const HeldNotes& held, double bpm, int scene, const GrooveBank& bank,
                                    const PlayedControls& playedControls) {
    const double safeBpm = std::clamp(bpm, 20.0, 400.0);
    const auto sceneIdx = static_cast<std::size_t>(std::clamp(scene, 0, kSceneCount - 1));
    const bool drum = params.choice(ParamId::engineMode) == static_cast<int>(EngineMode::drum);
    Params p = params;
    p[ParamId::scene] = static_cast<float>(sceneIdx);
    p[ParamId::audition] = 0.0f;
    // The loop: the clip the WAV is (clipBeats: the pattern, or the fill's cycle with it), in host beats.
    const double loopBeats = clipBeats(p, bank);
    const auto clipTicks = static_cast<long long>(std::llround(loopBeats * kSmfPpq));

    // The engine plays the loop twice from the start of the timeline; one loop's worth is kept, from `margin` before
    // the second pass to `margin` before its end. So the second pass's early hits (a flam, an early nudge, pocket or
    // Shift on its first step) are in, wrapped to the clip's end, and the first pass's late hits on its last step are
    // in, at the clip's start: each hit once, where it falls when the clip loops.
    constexpr double kSr = 48000.0;
    constexpr int kBlock = 256;
    const double beatsPerSample = safeBpm / 60.0 / kSr;
    const double margin = std::min(0.5, loopBeats * 0.5);
    auto engine = std::make_unique<Engine>();
    engine->prepare(kSr, kBlock);
    engine->setGroove(GrooveState(bank));
    engine->setRoutes(routes);
    engine->setMotionCurves(curves);
    engine->inputControls(playedControls);
    // Clip Slice replays a clip the plug-in captured from its input, which an export cannot have: it writes no notes.
    const bool clip = !drum && params.choice(ParamId::slicerStyle) == static_cast<int>(SlicerStyle::clipSlice);
    for (int i = 0; i < held.count && !clip; ++i)
        engine->inputNoteOn(held.notes[static_cast<std::size_t>(i)], held.velocities[static_cast<std::size_t>(i)]);

    struct Played {
        double on = 0.0;
        double off = -1.0;
        int note = 0;
        int velocity = 0;
    };
    struct Control {
        double at = 0.0;
        std::uint8_t status = 0, a = 0, b = 0;
    };
    std::vector<Played> played;
    std::vector<Control> controls;
    std::array<int, 128> open{};
    open.fill(-1);
    const auto frames = static_cast<std::int64_t>(std::ceil((2.0 * loopBeats + 1.0) / beatsPerSample));
    auto midi = std::make_unique<MidiEventBuffer>();
    for (std::int64_t done = 0; done < frames; done += kBlock) {
        engine->process(p, {safeBpm, static_cast<double>(done) * beatsPerSample, true}, *midi, nullptr, nullptr,
                        kBlock);
        for (int i = 0; i < midi->count; ++i) {
            const auto& ev = midi->events[static_cast<std::size_t>(i)];
            const double at = static_cast<double>(done + ev.sampleOffset) * beatsPerSample;
            const int note = ev.noteNumber() & 0x7F;
            if (ev.isNoteOn()) {
                open[static_cast<std::size_t>(note)] = static_cast<int>(played.size());
                played.push_back({at, -1.0, note, ev.data[2]});
            } else if (ev.isNoteOff()) {
                int& index = open[static_cast<std::size_t>(note)];
                if (index >= 0) {
                    played[static_cast<std::size_t>(index)].off = at;
                    index = -1;
                }
            } else if (ev.size >= 2) {
                controls.push_back({at, ev.data[0], ev.data[1], ev.size >= 3 ? ev.data[2] : std::uint8_t{0}});
            }
        }
    }

    const double from = loopBeats - margin, to = 2.0 * loopBeats - margin;
    // The second pass's start is the clip's start, and its early hits close the clip. The tick is rounded before it
    // wraps: a hit the engine lands on the sample before its beat is that beat's tick, not the clip's last.
    const auto tickOf = [&](double hostBeat) {
        long long tick = std::llround((hostBeat - loopBeats) * kSmfPpq) % clipTicks;
        return tick < 0 ? tick + clipTicks : tick;
    };
    std::vector<ClipNote> notes;
    for (const auto& n : played) {
        if (n.on < from || n.on >= to)
            continue;
        const long long startTick = std::min(tickOf(n.on), clipTicks - 16);
        const double dur = n.off > n.on ? n.off - n.on : 0.1;
        const long long length = std::llround(dur * kSmfPpq);
        const long long endTick = std::clamp(startTick + length, startTick + 12, clipTicks - 1);
        notes.push_back({static_cast<std::uint8_t>(n.note), static_cast<std::uint8_t>(std::clamp(n.velocity, 1, 127)),
                         static_cast<std::uint32_t>(startTick), static_cast<std::uint32_t>(endTick)});
    }

    std::stable_sort(notes.begin(), notes.end(),
                     [](const ClipNote& a, const ClipNote& b) { return a.start < b.start; });

    // Two lanes can share a MIDI note (the Strike Body map does). A pitch can only start once per tick:
    // keep one note, with the higher velocity and the later end.
    std::vector<ClipNote> merged;
    merged.reserve(notes.size());
    for (const ClipNote& n : notes) {
        bool duplicate = false;
        for (auto it = merged.rbegin(); it != merged.rend() && it->start == n.start; ++it) {
            if (it->note != n.note)
                continue;
            it->velocity = std::max(it->velocity, n.velocity);
            it->end = std::max(it->end, n.end);
            duplicate = true;
            break;
        }
        if (!duplicate)
            merged.push_back(n);
    }
    notes = std::move(merged);

    // A note ends when the same pitch starts again. Notes are sorted by start, so only the previous note of a pitch
    // can still be sounding when the next one starts: every earlier one was already cut at that previous start.
    constexpr std::size_t kNone = static_cast<std::size_t>(-1);
    std::array<std::size_t, 128> lastOfPitch{};
    lastOfPitch.fill(kNone);
    for (std::size_t i = 0; i < notes.size(); ++i) {
        std::size_t& prev = lastOfPitch[notes[i].note & 0x7Fu];
        if (prev != kNone && notes[prev].end > notes[i].start)
            notes[prev].end = notes[i].start > notes[prev].start ? notes[i].start : notes[prev].start + 1U;
        prev = i;
    }

    const auto endTick = static_cast<std::uint32_t>(clipTicks);
    std::vector<hba::core::SmfEvent> events;
    events.reserve(notes.size() * 2 + 256);
    for (const auto& n : notes) {
        events.push_back(hba::core::SmfEvent::msg(n.start, 20, 0x90, n.note, n.velocity));
        events.push_back(hba::core::SmfEvent::msg(n.end, 18, 0x80, n.note, 0));
    }

    // What the Motion modulators and the pad sent besides notes (CC, pressure, pitch bend), where it was sent: the
    // value each held when the kept loop began opens the clip, then every change inside it.
    std::array<int, 512> last{}; // the latest value before beat 0 of the clip, per status and number
    last.fill(-1);
    const auto slot = [](const Control& c) {
        const int hi = c.status & 0xF0;
        return hi == 0xB0 ? (c.a & 0x7F) : (hi == 0xD0 ? 256 : 257);
    };
    for (const auto& c : controls) {
        if (c.at >= loopBeats)
            break;
        last[static_cast<std::size_t>(slot(c))] = static_cast<int>(c.a) | (static_cast<int>(c.b) << 8);
    }
    std::array<bool, 512> hasTick0{};
    for (const auto& c : controls) {
        if (c.at < from || c.at >= to)
            continue;
        if (tickOf(c.at) == 0)
            hasTick0[static_cast<std::size_t>(slot(c))] = true;
    }
    for (std::size_t i = 0; i < last.size(); ++i) {
        if (last[i] < 0 || hasTick0[i])
            continue;
        const auto a = static_cast<std::uint8_t>(last[i] & 0xFF), b = static_cast<std::uint8_t>((last[i] >> 8) & 0xFF);
        if (i < 128)
            events.push_back(hba::core::SmfEvent::msg(0, 25, 0xB0, a, b));
        else if (i == 256)
            events.push_back(hba::core::SmfEvent::msg2(0, 26, 0xD0, a));
        else if (i == 257)
            events.push_back(hba::core::SmfEvent::msg(0, 27, 0xE0, a, b));
    }
    for (const auto& c : controls) {
        if (c.at < from || c.at >= to)
            continue;
        const auto tick = static_cast<std::uint32_t>(tickOf(c.at));
        const int hi = c.status & 0xF0;
        if (hi == 0xD0)
            events.push_back(hba::core::SmfEvent::msg2(tick, 26, 0xD0, c.a));
        else
            events.push_back(
                hba::core::SmfEvent::msg(tick, hi == 0xB0 ? 25 : 27, static_cast<std::uint8_t>(hi), c.a, c.b));
    }

    return hba::core::encodeSmfType0(std::move(events), kSmfPpq, safeBpm, endTick);
}

} // namespace cl
