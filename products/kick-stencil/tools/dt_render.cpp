// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kick Stencil's offline renderer: a preset (its macros and routes included) rendered for a fixed length, for the
// preset audit, library prints and engine tests.
//
//   dt-render --preset P.json --out W.wav [--phrase oneshot|groove] [--rate 48000] [--os 16]
//             [--velocity 0.96] [--slot 0..3] [--seconds S]
//
// oneshot: one hit of the kit slot at sample 0, 1.5 s long (the longest hit is 1.4 s plus Zero-X's 15 ms).
// groove: the preset's pattern as 32 steps (two bars) at 172 BPM, 2 bars long.
// The legacy form `dt-render out.wav [--preset P] [--loop]` still works.
#include "dt/engine.h"
#include "dt/preset.h"

#include <hba/core/wav.h>
#include <hba/dsp/limiter.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
constexpr double kGrooveBpm = 172.0;
constexpr double kOneShotSeconds = 1.5;

int usage() {
    std::fprintf(stderr, "usage: dt-render --preset <file.json> --out <out.wav> [--phrase oneshot|groove] "
                         "[--rate <hz>] [--os 4|8|16] [--velocity <0..1>] [--slot <0..3>] [--seconds <s>]\n");
    return 2;
}
} // namespace

int main(int argc, char** argv) {
    std::string outPath;
    std::string presetPath;
    std::string phrase = "oneshot";
    double rate = 48000.0;
    int os = 16;
    float velocity = 0.96f;
    int slot = 0;
    double seconds = 0.0;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        const bool hasValue = i + 1 < argc;
        if (arg == "--preset" && hasValue)
            presetPath = argv[++i];
        else if (arg == "--out" && hasValue)
            outPath = argv[++i];
        else if (arg == "--phrase" && hasValue)
            phrase = argv[++i];
        else if (arg == "--rate" && hasValue)
            rate = std::atof(argv[++i]);
        else if (arg == "--os" && hasValue)
            os = std::atoi(argv[++i]);
        else if (arg == "--velocity" && hasValue)
            velocity = static_cast<float>(std::atof(argv[++i]));
        else if (arg == "--slot" && hasValue)
            slot = std::clamp(std::atoi(argv[++i]), 0, dt::kKitSlots - 1);
        else if (arg == "--seconds" && hasValue)
            seconds = std::atof(argv[++i]);
        else if (arg == "--loop")
            phrase = "groove";
        else if (!arg.starts_with("--") && outPath.empty())
            outPath = std::string(arg);
        else
            return usage();
    }
    if (outPath.empty() || (phrase != "oneshot" && phrase != "groove") || !(rate >= 22050.0 && rate <= 384000.0) ||
        (os != 4 && os != 8 && os != 16))
        return usage();

    dt::Preset preset;
    if (!presetPath.empty()) {
        std::ifstream in(presetPath);
        std::ostringstream buf;
        buf << in.rdbuf();
        std::string err;
        const auto parsed = dt::parsePreset(buf.str(), &err);
        if (!parsed) {
            std::fprintf(stderr, "preset error: %s\n", err.c_str());
            return 1;
        }
        preset = *parsed;
    }
    const dt::Patch patch = preset.patch();
    dt::Params params = preset.params;
    params[dt::ParamId::humanize] = 0.0f;
    params[dt::ParamId::refBassMode] = 0.0f;

    // A fixed length whatever the preset: the audit compares renders sample for sample.
    const bool groove = phrase == "groove";
    const double length = seconds > 0.0 ? seconds : (groove ? 8.0 * 60.0 / kGrooveBpm : kOneShotSeconds);
    const int frames = static_cast<int>(std::round(length * rate));

    dt::Engine eng;
    eng.prepare(rate, 256, os);
    eng.setPatch(patch);
    if (groove) {
        params[dt::ParamId::seqRun] = 1.0f;
        params[dt::ParamId::seqSteps] = 1.0f; // 32 steps: two bars
    } else {
        params[dt::ParamId::seqRun] = 0.0f;
        eng.triggerSlot(slot, velocity);
    }

    // Render the oversampler's latency more and drop it from the front, so the first hit starts at sample 0.
    const int latency = eng.latencySamples();
    const int rendered = frames + latency;
    std::vector<float> left(static_cast<std::size_t>(rendered), 0.0f), right(static_cast<std::size_t>(rendered), 0.0f);
    const double ppqPerSample = (kGrooveBpm / 60.0) / rate;
    for (int pos = 0; pos < rendered; pos += 256) {
        const int n = std::min(256, rendered - pos);
        const dt::Transport tr{kGrooveBpm, ppqPerSample * static_cast<double>(pos), groove};
        eng.process(params, tr, left.data() + pos, right.data() + pos, n);
    }

    std::vector<float> interleaved(static_cast<std::size_t>(frames) * 2u);
    for (std::size_t i = 0; i < static_cast<std::size_t>(frames); ++i) {
        interleaved[i * 2u] = left[i + static_cast<std::size_t>(latency)];
        interleaved[i * 2u + 1u] = right[i + static_cast<std::size_t>(latency)];
    }
    if (!hba::core::writeWavFloat(outPath, interleaved, 2, static_cast<int>(rate))) {
        std::fprintf(stderr, "failed to write %s\n", outPath.c_str());
        return 1;
    }
    const double peak = hba::dsp::stereoTruePeak(interleaved);
    std::printf("Rendered %s (%d frames, %.1f ms, %.2f dBTP)\n", outPath.c_str(), frames, 1000.0 * length,
                20.0 * std::log10(std::max(1.0e-9, peak)));
    return 0;
}
