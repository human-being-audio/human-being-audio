// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Headless CLI renderer for Lineage 2.0 presets (supports multi-gen Strata printing
// and WAV export for macro_audit.py, listening, and quantitative checks).
#include "ln/engine.h"
#include "ln/preset.h"

#include <hba/core/wav.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: ln-render [--out <out.wav> | <out.wav>] [--preset <file.json>]\n"
                             "                 [--note <midi>] [--bpm <bpm>] [--bars <n>] [--os <2|4|8>]\n"
                             "                 [--phrase <bass|melody|chord|stab>] [--stats]\n");
        return 2;
    }

    std::string outPath;
    std::string presetPath;
    std::string phrase = "bass";
    int midiNote = 29; // F1
    double bpm = 172.0;
    int bars = 2;
    int os = 4;
    bool stats = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if ((arg == "--out" || arg == "-o") && i + 1 < argc)
            outPath = argv[++i];
        else if (arg == "--preset" && i + 1 < argc)
            presetPath = argv[++i];
        else if (arg == "--note" && i + 1 < argc)
            midiNote = std::atoi(argv[++i]);
        else if (arg == "--bpm" && i + 1 < argc) {
            const double parsedBpm = std::atof(argv[++i]);
            if (!std::isfinite(parsedBpm) || parsedBpm <= 0.0) {
                std::fprintf(stderr, "invalid --bpm: %s\n", argv[i]);
                return 2;
            }
            bpm = std::clamp(parsedBpm, 20.0, 400.0);
        } else if (arg == "--bars" && i + 1 < argc)
            bars = std::clamp(std::atoi(argv[++i]), 1, 8);
        else if (arg == "--os" && i + 1 < argc)
            os = std::atoi(argv[++i]);
        else if (arg == "--phrase" && i + 1 < argc)
            phrase = argv[++i];
        else if (arg == "--stats")
            stats = true;
        else if (!arg.empty() && arg[0] == '-') {
            std::fprintf(stderr, "unknown option: %.*s\n", static_cast<int>(arg.size()), arg.data());
            return 2;
        } else if (!arg.empty()) {
            if (outPath.empty())
                outPath = std::string(arg);
        }
    }
    if (outPath.empty()) {
        std::fprintf(stderr, "missing output path\n");
        return 2;
    }

    ln::Preset preset;
    if (!presetPath.empty()) {
        std::ifstream in(presetPath);
        if (!in) {
            std::fprintf(stderr, "cannot open preset: %s\n", presetPath.c_str());
            return 1;
        }
        std::ostringstream buf;
        buf << in.rdbuf();
        std::string err;
        const auto parsed = ln::parsePreset(buf.str(), &err);
        if (!parsed) {
            std::fprintf(stderr, "preset error: %s\n", err.c_str());
            return 1;
        }
        preset = *parsed;
    }

    constexpr double kSr = 48000.0;
    ln::PrintBuffer printed;
    const ln::PrintBuffer* printPtr = nullptr;
    if (preset.autoPrint || preset.params[ln::ParamId::genMix] > 0.01f) {
        // Bake Strata at rest (macros = 0) just as DAW preset load does, then play live macros over it!
        ln::Params bakeParams = preset.params;
        for (int m = 0; m < ln::kMacroCount; ++m)
            bakeParams[ln::macroParam(m)] = 0.0f;
        printed = ln::Engine::renderPrint(bakeParams, preset.routes, preset.curves, kSr, bpm, preset.printRoot);
        for (int s = 0; s < preset.printStacks; ++s) {
            printed = ln::Engine::renderPrint(bakeParams, preset.routes, preset.curves, kSr, bpm, preset.printRoot,
                                              &printed, true);
        }
        printPtr = &printed;
    }

    const double seconds = static_cast<double>(bars) * 4.0 * (60.0 / bpm);
    const int total = std::max(512, static_cast<int>(std::lround(seconds * kSr)));
    std::vector<float> left(static_cast<std::size_t>(total), 0.0f);
    std::vector<float> right(static_cast<std::size_t>(total), 0.0f);

    ln::Engine eng;
    eng.prepare(kSr, 512, os);
    eng.setModCurves(preset.curves);
    eng.setRoutes(preset.routes);
    if (printPtr != nullptr && printPtr->valid())
        eng.publishPrint(*printPtr);

    ln::Params p = preset.params;
    p[ln::ParamId::padTouch] = 0.0f;
    p[ln::ParamId::padHold] = 0.0f;

    struct Event {
        int sample;
        bool on;
        int note;
        float vel;
    };
    std::vector<Event> events;
    const auto beatSamp = [&](double beats) {
        return std::clamp(static_cast<int>(std::lround(beats * (60.0 / bpm) * kSr)), 0, total - 1);
    };

    if (phrase == "chord") {
        // Polyphonic 4-note minor 9th Reese chord
        for (int off : {0, 7, 10, 14}) {
            events.push_back({0, true, midiNote + off, 0.90f});
            events.push_back({beatSamp(bars * 4.0 - 0.5), false, midiNote + off, 0.0f});
        }
    } else if (phrase == "melody") {
        // Chromatic gliding bass phrase testing pitch tracking & glide!
        const int notes[] = {midiNote, midiNote + 3, midiNote + 5, midiNote + 7, midiNote + 3, midiNote};
        const double lens[] = {1.5, 1.0, 1.5, 1.5, 1.0, 1.2};
        double t = 0.0;
        for (int i = 0; i < 6 && t < bars * 4.0 - 0.3; ++i) {
            events.push_back({beatSamp(t), true, notes[i], i % 2 == 0 ? 0.96f : 0.78f});
            const double offT = std::min(t + lens[i] * 0.92, bars * 4.0 - 0.15);
            events.push_back({beatSamp(offT), false, notes[i], 0.0f});
            t += lens[i];
        }
    } else if (phrase == "stab") {
        const double times[] = {0.0, 1.5, 3.0, 4.0, 5.5, 6.75};
        const int notes[] = {midiNote, midiNote, midiNote + 3, midiNote, midiNote + 5, midiNote + 3};
        for (int i = 0; i < 6 && times[i] < bars * 4.0 - 0.25; ++i) {
            events.push_back({beatSamp(times[i]), true, notes[i], 0.95f});
            events.push_back({beatSamp(std::min(times[i] + 0.55, bars * 4.0 - 0.1)), false, notes[i], 0.0f});
        }
    } else {
        // Default "bass": two-note sustained phrase (F1 -> G#1 -> F1) so glide, keytrack & decay are exercised!
        const double totalBeats = static_cast<double>(bars) * 4.0;
        if (totalBeats >= 7.5) {
            events.push_back({0, true, midiNote, 0.95f});
            events.push_back({beatSamp(3.85), false, midiNote, 0.0f});
            events.push_back({beatSamp(4.0), true, midiNote + 3, 0.90f});
            events.push_back({beatSamp(5.85), false, midiNote + 3, 0.0f});
            events.push_back({beatSamp(6.0), true, midiNote, 0.95f});
            events.push_back({beatSamp(totalBeats - 0.25), false, midiNote, 0.0f});
        } else {
            events.push_back({0, true, midiNote, 0.95f});
            events.push_back({beatSamp(totalBeats - 0.25), false, midiNote, 0.0f});
        }
    }

    std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) { return a.sample < b.sample; });
    std::size_t evIdx = 0;
    const double qPerSample = bpm / (60.0 * kSr);
    int pos = 0;
    float maxGrDb = 0.0f;
    int limitedSamples = 0;
    while (pos < total) {
        while (evIdx < events.size() && events[evIdx].sample <= pos) {
            const auto& e = events[evIdx++];
            if (e.on)
                eng.noteOn(e.note, e.vel);
            else
                eng.noteOff(e.note);
        }
        int nextStop = std::min(total, pos + 256);
        if (evIdx < events.size() && events[evIdx].sample < nextStop)
            nextStop = events[evIdx].sample;
        const int chunk = std::max(1, nextStop - pos);
        eng.process(p, {bpm, static_cast<double>(pos) * qPerSample, true}, left.data() + pos, right.data() + pos,
                    chunk);
        const float grDb = -eng.telemetry().gainReductionDb;
        maxGrDb = std::max(maxGrDb, grDb);
        if (grDb > 1.0f)
            limitedSamples += chunk;
        pos += chunk;
    }
    if (stats)
        std::printf("limiter: max %.2f dB gain reduction, over 1 dB for %.1f%% of the render\n",
                    static_cast<double>(maxGrDb), 100.0 * static_cast<double>(limitedSamples) / total);

    std::vector<float> interleaved(static_cast<std::size_t>(total) * 2u);
    for (int i = 0; i < total; ++i) {
        const auto ii = static_cast<std::size_t>(i);
        interleaved[ii * 2u] = left[ii];
        interleaved[ii * 2u + 1u] = right[ii];
    }
    if (!hba::core::writeWavFloat(outPath, interleaved, 2, static_cast<int>(kSr))) {
        std::fprintf(stderr, "failed to write %s\n", outPath.c_str());
        return 1;
    }
    return 0;
}
