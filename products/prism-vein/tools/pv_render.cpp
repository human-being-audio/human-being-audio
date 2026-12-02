// SPDX-License-Identifier: AGPL-3.0-or-later
// Offline renderer: plays a sound through Prism Vein (a preset with its chords, routes and macros) and writes a
// stereo 32-bit float WAV of a fixed length. The sound is the built-in demo (a neuro reese and a break) unless a WAV
// is given. For listening checks, the preset/macro audit, showcase clips and regression tests.
//
//   pv-render --preset P.json --out W.wav [--seconds 6] [--bpm 172] [--sr 48000] [--input in.wav]
//             [--midi future|color|morph] [--sidechain] [--phrase demo|sidechain|midi] [--set key=value ...]
//             [--dry] [--quality 1|2|4]
#include "pv/engine.h"
#include "pv/preset.h"

#include <hba/core/wav.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <numbers>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// A WAV file's samples, interleaved: 16- or 24-bit PCM or 32-bit float.
bool readWav(const std::string& path, std::vector<float>& out, int& channels, int& rate) {
    const std::string data = readFile(path);
    const auto u16 = [&](std::size_t at) {
        return static_cast<unsigned>(static_cast<unsigned char>(data[at])) |
               (static_cast<unsigned>(static_cast<unsigned char>(data[at + 1])) << 8u);
    };
    const auto u32 = [&](std::size_t at) { return u16(at) | (u16(at + 2) << 16u); };
    if (data.size() < 12 || data.compare(0, 4, "RIFF") != 0 || data.compare(8, 4, "WAVE") != 0)
        return false;
    int format = 0, bits = 0;
    std::size_t at = 12;
    while (at + 8 <= data.size()) {
        const std::string id = data.substr(at, 4);
        const std::size_t size = u32(at + 4);
        const std::size_t body = at + 8;
        if (id == "fmt " && body + 16 <= data.size()) {
            format = static_cast<int>(u16(body));
            channels = static_cast<int>(u16(body + 2));
            rate = static_cast<int>(u32(body + 4));
            bits = static_cast<int>(u16(body + 14));
            if (format == 0xFFFE && body + 26 <= data.size())
                format = static_cast<int>(u16(body + 24));
        } else if (id == "data" && channels > 0) {
            const std::size_t bytes = std::min(size, data.size() - body);
            const int width = bits / 8;
            if (width <= 0)
                return false;
            const std::size_t count = bytes / static_cast<std::size_t>(width);
            out.resize(count);
            for (std::size_t i = 0; i < count; ++i) {
                const std::size_t p = body + i * static_cast<std::size_t>(width);
                if (format == 3 && bits == 32) {
                    const unsigned v = u32(p);
                    float f = 0.0f;
                    std::memcpy(&f, &v, sizeof f);
                    out[i] = f;
                } else if (format == 1 && bits == 16) {
                    out[i] = static_cast<float>(static_cast<std::int16_t>(u16(p))) / 32768.0f;
                } else if (format == 1 && bits == 24) {
                    const auto v =
                        static_cast<std::int32_t>(
                            (u16(p) | (static_cast<unsigned>(static_cast<unsigned char>(data[p + 2])) << 16u)) << 8u) >>
                        8;
                    out[i] = static_cast<float>(v) / 8388608.0f;
                } else {
                    return false;
                }
            }
            return true;
        }
        at = body + size + (size & 1u);
    }
    return false;
}

} // namespace

int main(int argc, char** argv) {
    std::string outPath = "prism-vein-out.wav";
    std::string presetPath;
    std::string inputPath;
    std::string midiMode;
    std::vector<std::string> sets;
    double seconds = 6.0;
    double sr = 48000.0;
    double bpm = 172.0;
    bool sidechain = false;
    bool dry = false;
    int quality = -1;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : std::string(); };
        if (arg == "-o" || arg == "--out")
            outPath = next();
        else if (arg == "--preset")
            presetPath = next();
        else if (arg == "--input")
            inputPath = next();
        else if (arg == "--seconds")
            seconds = std::stod(next());
        else if (arg == "--sr")
            sr = std::stod(next());
        else if (arg == "--bpm")
            bpm = std::stod(next());
        else if (arg == "--midi")
            midiMode = next();
        else if (arg == "--set")
            sets.push_back(next());
        else if (arg == "--sidechain")
            sidechain = true;
        else if (arg == "--dry")
            dry = true;
        else if (arg == "--quality")
            quality = std::stoi(next());
        else if (arg == "--phrase") {
            // What plays through it, by name (the preset audit maps categories to these): the demo loop alone, with
            // a supersaw chord on the sidechain, or with MIDI chords held a bar each.
            const std::string phrase = next();
            if (phrase == "sidechain") {
                sidechain = true;
                midiMode = "morph";
            } else if (phrase == "midi") {
                midiMode = "color";
            }
        }
    }

    pv::PresetData preset;
    if (!presetPath.empty()) {
        std::string err;
        if (auto parsed = pv::parsePresetJson(readFile(presetPath), &err)) {
            preset = *parsed;
        } else {
            std::fprintf(stderr, "Failed to parse preset %s: %s\n", presetPath.c_str(), err.c_str());
            return 1;
        }
    }
    for (const auto& kv : sets) {
        const auto eq = kv.find('=');
        const auto id = pv::findParam(kv.substr(0, eq));
        if (eq == std::string::npos || !id) {
            std::fprintf(stderr, "Unknown --set %s\n", kv.c_str());
            return 1;
        }
        const auto value = pv::parseValueText(pv::spec(*id), kv.substr(eq + 1));
        if (!value) {
            std::fprintf(stderr, "Bad value in --set %s\n", kv.c_str());
            return 1;
        }
        preset.params.set(*id, *value);
    }
    if (dry)
        preset.params.set(pv::ParamId::color, 0.0f);
    if (quality > 0)
        preset.params.set(pv::ParamId::quality, quality == 1 ? 0.0f : (quality == 2 ? 1.0f : 2.0f));

    std::vector<float> input;
    int inputChannels = 2;
    if (!inputPath.empty()) {
        int inputRate = 0;
        if (!readWav(inputPath, input, inputChannels, inputRate) || inputChannels < 1) {
            std::fprintf(stderr, "Failed to read %s\n", inputPath.c_str());
            return 1;
        }
        sr = static_cast<double>(inputRate);
    } else {
        preset.params.set(pv::ParamId::demo, 1.0f);
    }

    constexpr int kBlock = 256;
    auto engine = std::make_unique<pv::Engine>();
    engine->setParams(preset.params);
    engine->prepare(sr, kBlock, pv::qualityFactor(preset.params));
    engine->setChords(preset.chords);
    engine->setRoutes(preset.routes);
    engine->setCurves(preset.curves);

    const int totalFrames = static_cast<int>(std::lround(seconds * sr));
    std::vector<float> inL(kBlock), inR(kBlock), scL(kBlock), scR(kBlock), outL(kBlock), outR(kBlock);
    std::vector<float> interleaved;
    interleaved.reserve(static_cast<std::size_t>(totalFrames) * 2u);

    // Chord progressions played as MIDI for showcase demos, a bar each.
    const std::vector<std::vector<int>> future{
        {51, 55, 58, 62, 65}, {48, 55, 58, 62, 63}, {44, 51, 55, 58, 60}, {46, 53, 55, 58, 62}};
    const std::vector<std::vector<int>> color{
        {53, 56, 60, 63, 67}, {53, 56, 60, 63, 67}, {49, 53, 56, 60, 63}, {51, 55, 58, 62, 65}};
    const std::vector<std::vector<int>> morph{
        {53, 60, 63, 67, 69}, {55, 62, 65, 69, 72}, {56, 63, 67, 70, 72}, {51, 58, 62, 65, 67}};
    const auto* prog = midiMode == "future"  ? &future
                       : midiMode == "color" ? &color
                       : midiMode == "morph" ? &morph
                                             : nullptr;
    int lastBar = -1;
    std::array<double, 15> scPhase{};

    pv::Transport tr;
    tr.bpm = bpm;
    tr.playing = true;
    int done = 0;
    while (done < totalFrames) {
        const int n = std::min(kBlock, totalFrames - done);
        tr.ppq = (static_cast<double>(done) / sr) * (bpm / 60.0);
        engine->setTransport(tr);
        if (prog != nullptr) {
            const int bar = static_cast<int>(std::floor(tr.ppq / 4.0)) % static_cast<int>(prog->size());
            if (bar != lastBar) {
                engine->allNotesOff();
                for (int note : (*prog)[static_cast<std::size_t>(bar)])
                    engine->noteOn(note, 0.92f);
                lastBar = bar;
            }
        }
        for (int s = 0; s < n; ++s) {
            const auto frame = static_cast<std::size_t>(done + s);
            if (!input.empty()) {
                const auto at = frame * static_cast<std::size_t>(inputChannels);
                const bool inside = at + static_cast<std::size_t>(inputChannels - 1) < input.size();
                inL[static_cast<std::size_t>(s)] = inside ? input[at] : 0.0f;
                inR[static_cast<std::size_t>(s)] = inside ? input[at + (inputChannels > 1 ? 1u : 0u)] : 0.0f;
            } else {
                inL[static_cast<std::size_t>(s)] = inR[static_cast<std::size_t>(s)] = 0.0f;
            }
            if (sidechain) {
                // A pumping supersaw chord (three detuned saws per note) on the sidechain.
                const auto& notes =
                    prog != nullptr ? (*prog)[static_cast<std::size_t>(std::max(0, lastBar))] : morph[0];
                const double t = static_cast<double>(done + s) / sr;
                const double beat = std::fmod(t * bpm / 60.0, 1.0);
                const double pump = 0.25 + 0.75 * std::sin(beat * std::numbers::pi);
                double l = 0.0, r = 0.0;
                int osc = 0;
                for (int note : notes) {
                    const double hz = 440.0 * std::exp2((static_cast<double>(note) - 69.0) / 12.0);
                    for (int det = -1; det <= 1; ++det, ++osc) {
                        auto& ph = scPhase[static_cast<std::size_t>(osc)];
                        ph += hz * std::exp2(static_cast<double>(det) * 11.0 / 1200.0) / sr;
                        ph -= std::floor(ph);
                        const double saw = 2.0 * ph - 1.0;
                        const double pan = 0.5 + 0.35 * static_cast<double>(det);
                        l += saw * (1.0 - pan);
                        r += saw * pan;
                    }
                }
                const double norm = 0.14 / static_cast<double>(std::max(1, osc)) * pump;
                scL[static_cast<std::size_t>(s)] = static_cast<float>(l * norm);
                scR[static_cast<std::size_t>(s)] = static_cast<float>(r * norm);
            }
        }
        engine->process(inL.data(), inR.data(), sidechain ? scL.data() : nullptr, sidechain ? scR.data() : nullptr,
                        outL.data(), outR.data(), n);
        for (int s = 0; s < n; ++s) {
            interleaved.push_back(outL[static_cast<std::size_t>(s)]);
            interleaved.push_back(outR[static_cast<std::size_t>(s)]);
        }
        done += n;
    }

    if (!hba::core::writeWavFloat(outPath, interleaved, 2, static_cast<int>(sr))) {
        std::fprintf(stderr, "Failed to write %s\n", outPath.c_str());
        return 1;
    }
    const auto& t = engine->telemetry();
    std::printf("Wrote %s (%d frames @ %.0f Hz, peak %.3f/%.3f, ceiling %.2f dB, match %+.1f dB, latency %d)\n",
                outPath.c_str(), totalFrames, sr, t.peakL, t.peakR, t.gainReductionDb, t.matchDb, t.latencySamples);
    return 0;
}
