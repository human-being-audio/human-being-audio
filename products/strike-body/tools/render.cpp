// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// sb-render: a preset (its macros, routes and curves included) rendered offline to a 32-bit float stereo WAV,
// at a fixed length, so presets can be audited, fingerprinted and tested without ears.
//
//   sb-render --preset P --out W [--phrase oneshot|groove] [--align] [--quality 2|4|8] [--velocity V]
//             [--set key=value ...]
//
// oneshot: one hit on C4 (velocity 1 unless --velocity), 2.0 s from its first sample, at 8x. It is played as a
//          note, so the Kit map's Ghost below switches a soft one to Ghost as a host's note would.
// groove:  two bars at 172 BPM (Main, Ghost, Rim and Roll hits; 2.79 s from the first hit's sample), at 4x.
// Both start at the hit (the engine's latency removed) and are not normalised. --align runs Auto-Align on the
// preset first; --set overrides a parameter after the preset loads (real units, or a choice's label).
#include "sb/engine.h"
#include "sb/export.h"
#include "sb/preset.h"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

bool readFile(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

void usage() {
    std::cerr << "usage: sb-render --preset P --out W [--phrase oneshot|groove] [--align] [--quality 2|4|8]\n"
                 "                 [--velocity V] [--set key=value ...]\n";
}

bool applySet(sb::Params& params, const std::string& assignment) {
    const auto eq = assignment.find('=');
    if (eq == std::string::npos)
        return false;
    const auto* spec = sb::findParam(assignment.substr(0, eq));
    if (spec == nullptr)
        return false;
    const auto value = sb::parseValueText(*spec, assignment.substr(eq + 1));
    if (!value)
        return false;
    params[spec->id] = *value;
    return true;
}

struct Hit {
    double beat;
    sb::Articulation art;
    float vel;
};

} // namespace

int main(int argc, char** argv) {
    std::string presetPath, outPath, phrase = "oneshot";
    std::vector<std::string> sets;
    bool runAlign = false;
    int quality = 0;
    float velocity = 1.0f;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto value = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "missing value for " << arg << "\n";
                std::exit(2);
            }
            return argv[++i];
        };
        try {
            if (arg == "--preset")
                presetPath = value();
            else if (arg == "--out")
                outPath = value();
            else if (arg == "--phrase")
                phrase = value();
            else if (arg == "--align")
                runAlign = true;
            else if (arg == "--quality")
                quality = std::stoi(value());
            else if (arg == "--velocity")
                velocity = std::stof(value());
            else if (arg == "--set")
                sets.push_back(value());
            else if (arg == "--help" || arg == "-h") {
                usage();
                return 0;
            } else {
                std::cerr << "unknown argument " << arg << "\n";
                usage();
                return 2;
            }
        } catch (const std::exception&) {
            std::cerr << "bad value for " << arg << "\n";
            return 2;
        }
    }
    if (outPath.empty() || (phrase != "oneshot" && phrase != "groove")) {
        usage();
        return 2;
    }

    sb::PresetData preset;
    if (!presetPath.empty()) {
        std::string text, error;
        if (!readFile(presetPath, text)) {
            std::cerr << "cannot read " << presetPath << "\n";
            return 1;
        }
        const auto parsed = sb::parsePresetJson(text, &error);
        if (!parsed) {
            std::cerr << presetPath << ": " << error << "\n";
            return 1;
        }
        preset = *parsed;
    }
    sb::Params params = preset.params;
    for (const auto& set : sets) {
        if (!applySet(params, set)) {
            std::cerr << "cannot set " << set << "\n";
            return 2;
        }
    }
    if (runAlign) {
        const auto res = sb::solveAutoAlign(params, preset.routes, preset.curves, 0.0f);
        params.set(sb::ParamId::bodyPhase, res.bodyPhaseDeg);
        params.set(sb::ParamId::shellOffsetMs, res.shellOffsetMs);
        params.set(sb::ParamId::shellInvert, res.shellInvert ? 1.0f : 0.0f);
        params.set(sb::ParamId::wireOffsetMs, res.wireOffsetMs);
        params.set(sb::ParamId::wireInvert, res.wireInvert ? 1.0f : 0.0f);
        std::cerr << "Auto-Align: lock " << res.beforeLockPct << "% -> " << res.afterLockPct << "%\n";
    }

    constexpr double kSr = 48000.0;
    constexpr int kBlock = 64;
    const bool groove = phrase == "groove";
    sb::Engine engine;
    engine.prepare(kSr, kBlock, quality > 0 ? quality : (groove ? 4 : 8));
    engine.setRoutes(preset.routes);
    engine.setCurves(preset.curves);
    const int latency = engine.latencySamples();

    constexpr double kBpm = 172.0;
    const double beatsPerSample = kBpm / 60.0 / kSr;
    const int frames = groove ? static_cast<int>(std::llround((8.0 * 60.0 / kBpm) * kSr)) : 96000;
    const std::vector<Hit> hits = groove ? std::vector<Hit>{
                                               {0.00, sb::Articulation::main, 1.00f},
                                               {1.00, sb::Articulation::main, 0.96f},
                                               {1.75, sb::Articulation::ghost, 0.62f},
                                               {2.25, sb::Articulation::ghost, 0.56f},
                                               {3.00, sb::Articulation::rim, 0.94f},
                                               {3.75, sb::Articulation::ghost, 0.68f},
                                               {4.00, sb::Articulation::main, 1.00f},
                                               {5.00, sb::Articulation::main, 0.98f},
                                               {5.75, sb::Articulation::ghost, 0.60f},
                                               {6.50, sb::Articulation::roll, 0.78f},
                                               {6.75, sb::Articulation::roll, 0.85f},
                                               {7.00, sb::Articulation::roll, 0.92f},
                                               {7.25, sb::Articulation::roll, 0.96f},
                                               {7.50, sb::Articulation::main, 1.00f},
                                           }
                                         : std::vector<Hit>{{0.0, sb::Articulation::main, velocity}};

    // The first hit must start from the preset, not the defaults.
    engine.process(params, nullptr, nullptr, 0);
    std::vector<float> all;
    all.reserve(static_cast<std::size_t>(frames + latency) * 2u);
    std::vector<float> l(kBlock), r(kBlock);
    std::size_t next = 0;
    for (int pos = 0; pos < frames + latency; pos += kBlock) {
        const int n = std::min(kBlock, frames + latency - pos);
        const double b0 = static_cast<double>(pos) * beatsPerSample;
        const double b1 = static_cast<double>(pos + n) * beatsPerSample;
        while (next < hits.size() && hits[next].beat >= b0 && hits[next].beat < b1) {
            if (groove)
                engine.trigger(hits[next].art, hits[next].vel, 1.0f, 60);
            else
                engine.noteOn(60, hits[next].vel, params);
            ++next;
        }
        sb::Transport transport;
        transport.bpm = kBpm;
        transport.ppq = b0;
        transport.playing = true;
        engine.process(params, transport, l.data(), r.data(), n);
        for (int i = 0; i < n; ++i) {
            all.push_back(l[static_cast<std::size_t>(i)]);
            all.push_back(r[static_cast<std::size_t>(i)]);
        }
    }
    const std::vector<float> out(all.begin() + 2 * latency, all.end());
    if (!sb::writeWavFloat(outPath, out, static_cast<int>(kSr))) {
        std::cerr << "cannot write " << outPath << "\n";
        return 1;
    }
    std::cout << "Rendered " << phrase << " (" << static_cast<double>(frames) / kSr << " s) -> " << outPath << "\n";
    return 0;
}
