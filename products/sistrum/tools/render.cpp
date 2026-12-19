// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Offline CLI audio renderer for Sistrum (macro_audit.py, ear-checks, showcase clips & benchmarks).
#include "performance.h"
#include "ss/engine.h"
#include "ss/preset.h"

#include <hba/core/wav.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct NoteEvent {
    int sample = 0;
    bool on = true;
    int note = 42;
    float vel = 0.85f;
};

std::vector<NoteEvent> buildPhrase(const std::string& phrase, double sr, double bpm, double durationSec) {
    std::vector<NoteEvent> ev;
    const double beatSec = 60.0 / bpm;
    const int maxS = std::max(128, static_cast<int>(std::llround(durationSec * sr)) - 64);

    auto addHit = [&](double beat, int note, float vel) {
        const int sOn = static_cast<int>(std::llround(beat * beatSec * sr));
        const int sOff = std::min(maxS, sOn + static_cast<int>(std::llround(0.08 * sr)));
        if (sOn < maxS) {
            ev.push_back({sOn, true, note, vel});
            ev.push_back({sOff, false, note, 0.0f});
        }
    };

    if (phrase == "loop" || phrase == "groove") {
        // Hold C3 across 2 bars so Top-Loop / Latch sequencer plays full 4-lane polymetric groove!
        ev.push_back({0, true, 60, 0.90f});
        ev.push_back({maxS, false, 60, 0.0f});
    } else if (phrase == "cymbal" || phrase == "ride") {
        // Ride bell/bow groove with crash accent on beat 1 and splash on beat 6
        addHit(0.0, 49, 0.94f);
        addHit(1.0, 51, 0.78f);
        addHit(1.75, 53, 0.88f);
        addHit(2.5, 51, 0.72f);
        addHit(3.0, 51, 0.82f);
        addHit(4.0, 55, 0.90f);
        addHit(5.0, 53, 0.86f);
        addHit(6.0, 51, 0.76f);
        addHit(7.0, 51, 0.84f);
    } else if (phrase == "shaker") {
        // Syncopated 16th shaker / cabasa / tambourine wrist-throw groove
        constexpr std::array<double, 16> beats{0.0, 0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 1.75,
                                               2.0, 2.25, 2.5, 2.75, 3.0, 3.25, 3.5, 3.75};
        constexpr std::array<float, 16> vels{0.92f, 0.52f, 0.82f, 0.60f, 0.88f, 0.50f, 0.94f, 0.58f,
                                             0.90f, 0.54f, 0.84f, 0.62f, 0.96f, 0.56f, 0.86f, 0.64f};
        for (int bar = 0; bar < 2; ++bar) {
            for (std::size_t i = 0; i < beats.size(); ++i)
                addHit(bar * 4.0 + beats[i], 70, vels[i]);
        }
    } else if (phrase == "metal") {
        // Industrial metallic perc + cowbell syncopation
        constexpr std::array<double, 10> beats{0.0, 0.75, 1.5, 2.0, 2.75, 3.5, 4.0, 4.75, 5.5, 6.5};
        constexpr std::array<int, 10> notes{56, 61, 63, 56, 66, 61, 56, 63, 66, 61};
        for (std::size_t i = 0; i < beats.size(); ++i)
            addHit(beats[i], notes[i], (i % 3 == 0) ? 0.95f : 0.76f);
    } else {
        // Default ("hat" / "kit"): authentic hi-hat phrase with closed 16ths, open hat off-beats, and pedal chick
        // chokes!
        constexpr std::array<double, 16> beats{0.0, 0.5, 0.75, 1.0, 1.5, 2.0, 2.25, 2.5,
                                               3.0, 3.5, 4.0,  4.5, 5.0, 5.5, 6.0,  6.75};
        constexpr std::array<int, 16> notes{42, 46, 42, 44, 42, 46, 42, 42, 44, 46, 42, 42, 46, 42, 44, 46};
        constexpr std::array<float, 16> vels{0.94f, 0.90f, 0.64f, 0.82f, 0.70f, 0.96f, 0.58f, 0.76f,
                                             0.84f, 0.92f, 0.95f, 0.66f, 0.94f, 0.62f, 0.86f, 0.90f};
        for (std::size_t i = 0; i < beats.size(); ++i)
            addHit(beats[i], notes[i], vels[i]);
    }

    std::stable_sort(ev.begin(), ev.end(), [](const NoteEvent& a, const NoteEvent& b) {
        if (a.sample != b.sample)
            return a.sample < b.sample;
        return !a.on && b.on;
    });
    return ev;
}

std::string autoPhrase(const ss::Preset& preset) {
    if (preset.params.choice(ss::ParamId::grooveMode) != 0)
        return "loop";
    const std::string& c = preset.category;
    if (c.find("Cymbal") != std::string::npos || c.find("Ride") != std::string::npos ||
        c.find("Crash") != std::string::npos)
        return "cymbal";
    if (c.find("Shaker") != std::string::npos || c.find("Cabasa") != std::string::npos)
        return "shaker";
    if (c.find("Industrial") != std::string::npos || c.find("IDM") != std::string::npos)
        return "metal";
    return "hat";
}

} // namespace

int main(int argc, char** argv) {
    std::string presetPath;
    std::string midiPath;
    std::string outPath = "out.wav";
    std::string phrase = "auto";
    double sr = 48000.0;
    double bpm = 132.0;
    double durationSec = 2.5;
    int osOverride = 0;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--preset" && i + 1 < argc)
            presetPath = argv[++i];
        else if (a == "--midi-out" && i + 1 < argc)
            midiPath = argv[++i];
        else if (a == "--out" && i + 1 < argc)
            outPath = argv[++i];
        else if (a == "--phrase" && i + 1 < argc)
            phrase = argv[++i];
        else if (a == "--sr" && i + 1 < argc)
            sr = std::stod(argv[++i]);
        else if (a == "--bpm" && i + 1 < argc)
            bpm = std::stod(argv[++i]);
        else if (a == "--seconds" && i + 1 < argc)
            durationSec = std::stod(argv[++i]);
        else if (a == "--os" && i + 1 < argc)
            osOverride = std::stoi(argv[++i]);
    }

    ss::Preset preset{};
    if (!presetPath.empty()) {
        std::ifstream in(presetPath);
        if (!in) {
            std::cerr << "ss-render: failed to open preset " << presetPath << "\n";
            return 2;
        }
        std::ostringstream ssBuf;
        ssBuf << in.rdbuf();
        std::string err;
        auto parsed = ss::parsePreset(ssBuf.str(), &err);
        if (!parsed) {
            std::cerr << "ss-render: parse failed: " << err << "\n";
            return 2;
        }
        preset = std::move(*parsed);
    }

    if (phrase == "auto")
        phrase = autoPhrase(preset);
    else if (phrase == "loop" && preset.params.choice(ss::ParamId::grooveMode) == 0)
        preset.params[ss::ParamId::grooveMode] = static_cast<float>(ss::GrooveMode::topLoop);

    const bool hands = phrase == "hands" || phrase == "hands-flat";
    if (hands && (!std::isfinite(bpm) || bpm < 30. || bpm > 280. || !std::isfinite(sr) || sr < 8000. || sr > 384000. ||
                  (!midiPath.empty() && outPath == midiPath))) {
        std::cerr << "ss-render: choose a distinct MIDI path, 30–280 BPM and 8–384 kHz\n";
        return 2;
    }
    if (hands)
        durationSec = ss::performance::endTick * (60.0 / bpm) / ss::performance::ppq + 0.9;
    const auto gestures = hands ? ss::performance::hands(phrase == "hands") : std::vector<hba::core::SmfEvent>{};
    if (!midiPath.empty()) {
        if (!hands) {
            std::cerr << "ss-render: --midi-out requires --phrase hands or hands-flat\n";
            return 2;
        }
        const auto data = hba::core::encodeSmfType0(gestures, ss::performance::ppq, bpm, ss::performance::endTick);
        std::ofstream file(midiPath, std::ios::binary);
        if (!file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()))) {
            std::cerr << "ss-render: failed to write " << midiPath << "\n";
            return 2;
        }
    }
    const int totalSamples = std::max(512, static_cast<int>(std::llround(durationSec * sr)));
    const auto events = hands ? std::vector<NoteEvent>{} : buildPhrase(phrase, sr, bpm, durationSec);

    ss::Engine engine;
    engine.prepare(sr, 256);
    if (osOverride > 0)
        engine.setOversamplingOverride(osOverride);
    engine.setModRoutes(preset.routes);
    engine.setModCurves(preset.curves);
    engine.setGroove(preset.groove);
    engine.syncParams(preset.params);

    std::vector<float> outL(static_cast<std::size_t>(totalSamples), 0.0f);
    std::vector<float> outR(static_cast<std::size_t>(totalSamples), 0.0f);
    ss::Expression expr{};
    ss::Transport tr{.bpm = bpm, .ppq = 0.0, .playing = true};

    const auto atSample = [&](std::uint32_t tick) {
        return static_cast<int>(std::lround(tick * sr * 60.0 / (ss::performance::ppq * bpm)));
    };
    const int loopEnd = hands ? atSample(ss::performance::endTick) : totalSamples;
    std::size_t evIdx = 0;
    std::size_t gestureIdx = 0;
    int pos = 0;
    while (pos < totalSamples) {
        int chunk = std::min(128, totalSamples - pos);
        while (gestureIdx < gestures.size() && atSample(gestures[gestureIdx].tick) <= pos)
            ss::performance::play(engine, gestures[gestureIdx++]);
        if (gestureIdx < gestures.size())
            chunk = std::min(chunk, atSample(gestures[gestureIdx].tick) - pos);
        tr.playing = pos < loopEnd;
        if (tr.playing)
            chunk = std::min(chunk, loopEnd - pos);
        if (evIdx < events.size() && events[evIdx].sample > pos)
            chunk = std::min(chunk, events[evIdx].sample - pos);
        while (evIdx < events.size() && events[evIdx].sample <= pos) {
            const auto& e = events[evIdx++];
            if (e.on)
                engine.noteOn(e.note, e.vel, 1);
            else
                engine.noteOff(e.note, 1);
        }
        tr.ppq = (static_cast<double>(pos) / sr) * (bpm / 60.0);
        engine.process(preset.params, tr, expr, outL.data() + pos, outR.data() + pos, chunk);
        pos += chunk;
    }

    std::vector<float> interleaved(static_cast<std::size_t>(totalSamples) * 2u, 0.0f);
    for (int i = 0; i < totalSamples; ++i) {
        interleaved[static_cast<std::size_t>(i) * 2u] = outL[static_cast<std::size_t>(i)];
        interleaved[static_cast<std::size_t>(i) * 2u + 1u] = outR[static_cast<std::size_t>(i)];
    }
    if (!hba::core::writeWavFloat(outPath, interleaved, 2, static_cast<int>(std::lround(sr)))) {
        std::cerr << "ss-render: failed to write " << outPath << "\n";
        return 2;
    }
    return 0;
}
