// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Headless CLI renderer for HBA-2X9 presets & musical demo phrases (WAV export for ear checks).
#include "vl/engine.h"
#include "vl/preset.h"

#include <hba/core/wav.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
struct NoteEvent {
    double startSec;
    double durSec;
    int note;
    float vel;
};

std::vector<NoteEvent> makePhrase(std::string_view style) {
    if (style == "bass") {
        // Driving 128 BPM dark electro / neuro bass riff
        return {
            {0.00, 0.70, 36, 0.92f}, {0.75, 0.42, 36, 0.85f}, {1.25, 0.45, 39, 0.88f},
            {1.75, 0.70, 41, 0.92f}, {2.50, 0.45, 43, 0.90f}, {3.00, 0.90, 34, 0.88f},
        };
    }
    if (style == "lead") {
        // Uplifting arpeggiated melody + sustained climax note
        return {
            {0.00, 0.35, 60, 0.85f}, {0.38, 0.35, 63, 0.88f}, {0.75, 0.35, 67, 0.92f}, {1.12, 0.55, 70, 0.94f},
            {1.75, 0.35, 67, 0.86f}, {2.12, 0.35, 72, 0.95f}, {2.50, 1.35, 74, 0.96f},
        };
    }
    // Default: lush 4-voice chord progression (Cm9 -> Abmaj7)
    return {
        {0.00, 1.85, 48, 0.84f}, {0.00, 1.85, 55, 0.82f}, {0.00, 1.85, 62, 0.86f}, {0.00, 1.85, 63, 0.84f},
        {2.00, 1.85, 44, 0.86f}, {2.00, 1.85, 51, 0.82f}, {2.00, 1.85, 55, 0.84f}, {2.00, 1.85, 60, 0.88f},
    };
}
} // namespace

int main(int argc, char** argv) {
    const auto usage = [] {
        std::fprintf(stderr,
                     "usage: vl-render <out.wav> [--preset <file.json>] [--phrase chord|lead|bass] [--os 1|2|4]\n");
        return 2;
    };
    if (argc < 2 || std::string_view(argv[1]).starts_with('-'))
        return usage();

    const std::string outPath = argv[1];
    std::string presetPath;
    std::string phraseStyle = "chord";
    int osFactor = 2;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--preset" && i + 1 < argc)
            presetPath = argv[++i];
        else if (arg == "--phrase" && i + 1 < argc)
            phraseStyle = argv[++i];
        else if (arg == "--os" && i + 1 < argc)
            osFactor = std::atoi(argv[++i]);
        else
            return usage();
    }

    vl::Preset preset;
    if (!presetPath.empty()) {
        std::ifstream in(presetPath);
        if (!in) {
            std::fprintf(stderr, "could not open preset: %s\n", presetPath.c_str());
            return 1;
        }
        std::ostringstream buf;
        buf << in.rdbuf();
        std::string err;
        const auto parsed = vl::parsePreset(buf.str(), &err);
        if (!parsed) {
            std::fprintf(stderr, "preset error: %s\n", err.c_str());
            return 1;
        }
        preset = *parsed;
    }

    constexpr double kSr = 48000.0;
    const auto phrase = makePhrase(phraseStyle);
    double endSec = 4.0;
    for (const auto& ev : phrase)
        endSec = std::max(endSec, ev.startSec + ev.durSec + 1.4);

    const int totalFrames = static_cast<int>(endSec * kSr);
    vl::Engine eng;
    eng.prepare(kSr, 256, osFactor);
    eng.setCustomLfoCurves(preset.curves);
    eng.setModMatrix(preset.modMatrix);
    eng.setPlayMode(static_cast<vl::PlayMode>(preset.params.choice(vl::ParamId::playMode)));

    std::vector<float> left(static_cast<std::size_t>(totalFrames), 0.0f);
    std::vector<float> right(static_cast<std::size_t>(totalFrames), 0.0f);

    struct MidiAct {
        int sample;
        bool on;
        int note;
        float vel;
    };
    std::vector<MidiAct> acts;
    for (const auto& ev : phrase) {
        acts.push_back({static_cast<int>(ev.startSec * kSr), true, ev.note, ev.vel});
        acts.push_back({static_cast<int>((ev.startSec + ev.durSec) * kSr), false, ev.note, 0.0f});
    }
    std::stable_sort(acts.begin(), acts.end(), [](const MidiAct& a, const MidiAct& b) { return a.sample < b.sample; });

    vl::Transport tr{};
    tr.bpm = 128.0;
    tr.playing = true;
    std::size_t actIdx = 0;
    int pos = 0;
    while (pos < totalFrames) {
        while (actIdx < acts.size() && acts[actIdx].sample <= pos) {
            if (acts[actIdx].on)
                eng.noteOn(acts[actIdx].note, acts[actIdx].vel);
            else
                eng.noteOff(acts[actIdx].note);
            ++actIdx;
        }
        int nextEvent = actIdx < acts.size() ? acts[actIdx].sample : totalFrames;
        const int count = std::min({256, totalFrames - pos, std::max(1, nextEvent - pos)});
        eng.process(preset.params, tr, left.data() + pos, right.data() + pos, count);
        tr.ppq += (tr.bpm / 60.0 / kSr) * static_cast<double>(count);
        pos += count;
    }

    std::vector<float> interleaved(static_cast<std::size_t>(totalFrames) * 2u);
    float peak = 0.0f;
    for (int i = 0; i < totalFrames; ++i) {
        const float l = left[static_cast<std::size_t>(i)];
        const float r = right[static_cast<std::size_t>(i)];
        interleaved[static_cast<std::size_t>(i) * 2u] = l;
        interleaved[static_cast<std::size_t>(i) * 2u + 1u] = r;
        peak = std::max({peak, std::abs(l), std::abs(r)});
    }

    if (!hba::core::writeWavFloat(outPath, interleaved, 2, static_cast<int>(kSr))) {
        std::fprintf(stderr, "failed to write %s\n", outPath.c_str());
        return 1;
    }
    std::printf("Rendered %s (%s, %d frames, peak=%.3f)\n", outPath.c_str(), preset.name.c_str(), totalFrames,
                static_cast<double>(peak));
    return 0;
}
