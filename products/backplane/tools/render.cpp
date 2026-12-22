// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// CLI offline WAV renderer for Backplane presets, macro audits, listening spot-checks, and web showcase demos.
#include "bn/engine.h"
#include "bn/preset.h"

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

namespace {

void usage() {
    std::fprintf(stderr, "Usage: bn-render --preset <file.json> --out <file.wav> "
                         "[--audition bass|break|pad|arp] [--bpm 128] [--bars 2] [--rate 48000] "
                         "[--quality 0|1|2] [--set key=value ...]\n");
}

bn::AuditionLoop parseAudition(std::string_view name) {
    if (name == "bass" || name == "neuro" || name == "neuroBass")
        return bn::AuditionLoop::neuroBass;
    if (name == "break" || name == "drums" || name == "drumBreak")
        return bn::AuditionLoop::drumBreak;
    if (name == "pad" || name == "choir" || name == "choirPad")
        return bn::AuditionLoop::choirPad;
    if (name == "arp" || name == "pluck" || name == "pluckArp")
        return bn::AuditionLoop::pluckArp;
    return bn::AuditionLoop::drumBreak;
}

} // namespace

int main(int argc, char** argv) {
    std::string presetPath;
    std::string outPath;
    bn::AuditionLoop loop = bn::AuditionLoop::drumBreak;
    double bpm = 128.0;
    int bars = 2;
    double sampleRate = 48000.0;
    int qualityOverride = -1;
    std::vector<std::pair<std::string, std::string>> overrides;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc) {
                usage();
                std::exit(2);
            }
            return argv[++i];
        };
        if (arg == "--preset") {
            presetPath = next();
        } else if (arg == "--out") {
            outPath = next();
        } else if (arg == "--audition") {
            loop = parseAudition(next());
        } else if (arg == "--bpm") {
            bpm = std::strtod(next().c_str(), nullptr);
        } else if (arg == "--bars") {
            bars = std::atoi(next().c_str());
        } else if (arg == "--rate") {
            sampleRate = std::strtod(next().c_str(), nullptr);
        } else if (arg == "--quality") {
            qualityOverride = std::atoi(next().c_str());
        } else if (arg == "--set") {
            const std::string kv = next();
            const auto eq = kv.find('=');
            if (eq == std::string::npos) {
                std::fprintf(stderr, "Bad --set argument: %s\n", kv.c_str());
                return 2;
            }
            overrides.emplace_back(kv.substr(0, eq), kv.substr(eq + 1));
        } else if (arg == "--help" || arg == "-h") {
            usage();
            return 0;
        } else {
            std::fprintf(stderr, "Unknown argument: %s\n", argv[i]);
            usage();
            return 2;
        }
    }

    if (outPath.empty()) {
        usage();
        return 2;
    }

    bn::Preset preset;
    if (!presetPath.empty()) {
        std::ifstream f(presetPath);
        if (!f) {
            std::fprintf(stderr, "Cannot open preset: %s\n", presetPath.c_str());
            return 1;
        }
        std::ostringstream ss;
        ss << f.rdbuf();
        std::string err;
        const auto parsed = bn::parsePreset(ss.str(), &err);
        if (!parsed) {
            std::fprintf(stderr, "Preset parse error (%s): %s\n", presetPath.c_str(), err.c_str());
            return 1;
        }
        preset = *parsed;
    }

    for (const auto& [k, v] : overrides) {
        const auto id = bn::findParam(k);
        if (!id) {
            std::fprintf(stderr, "Unknown parameter: %s\n", k.c_str());
            return 1;
        }
        if (const auto parsed = bn::parseValueText(bn::spec(*id), v)) {
            preset.params[*id] = *parsed;
        } else {
            char* end = nullptr;
            const double num = std::strtod(v.c_str(), &end);
            if (end != v.c_str() && std::isfinite(num))
                preset.params[*id] = bn::clampValue(bn::spec(*id), static_cast<float>(num));
            else {
                std::fprintf(stderr, "Bad value for %s: %s\n", k.c_str(), v.c_str());
                return 1;
            }
        }
    }

    const auto rendered = bn::renderAudition(preset.params, preset.routes, preset.curves, preset.lutCurve, loop,
                                             sampleRate, bpm, bars, qualityOverride);
    std::vector<float> interleaved;
    interleaved.reserve(rendered.left.size() * 2);
    for (std::size_t i = 0; i < rendered.left.size(); ++i) {
        interleaved.push_back(rendered.left[i]);
        interleaved.push_back(rendered.right[i]);
    }
    if (!hba::core::writeWavFloat(outPath, interleaved, 2, static_cast<int>(std::lround(sampleRate)))) {
        std::fprintf(stderr, "Cannot write output WAV: %s\n", outPath.c_str());
        return 1;
    }
    return 0;
}
