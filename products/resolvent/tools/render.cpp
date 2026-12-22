// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Resolvent's offline renderer: factory presets, audition stems and sidechain WAVs through the engine.
#include "cn/engine.h"
#include "cn/preset.h"

#include <hba/core/wav.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

bool readTextFile(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

// A WAV file as left and right (a mono file on both).
bool readWavFile(const std::string& path, std::vector<float>& left, std::vector<float>& right, double& sampleRate) {
    const auto wav = hba::core::readWav(path);
    if (!wav)
        return false;
    const auto channels = static_cast<std::size_t>(wav->channels);
    const std::size_t frames = wav->interleaved.size() / channels;
    left.resize(frames);
    right.resize(frames);
    for (std::size_t f = 0; f < frames; ++f) {
        left[f] = wav->interleaved[f * channels];
        right[f] = wav->interleaved[f * channels + (channels > 1 ? 1 : 0)];
    }
    sampleRate = static_cast<double>(wav->sampleRate);
    return true;
}

cn::AuditionLoop parseAudition(const std::string& name) {
    if (name == "break" || name == "drum" || name == "drums")
        return cn::AuditionLoop::breakbeat;
    if (name == "pad")
        return cn::AuditionLoop::pad;
    if (name == "arp" || name == "pluck")
        return cn::AuditionLoop::arp;
    return cn::AuditionLoop::bass;
}

// "48,52,55": notes held from the start to the end of the render.
std::vector<int> parseNotes(const std::string& text) {
    std::vector<int> notes;
    std::stringstream ss(text);
    std::string item;
    while (std::getline(ss, item, ','))
        if (!item.empty())
            notes.push_back(std::atoi(item.c_str()));
    return notes;
}

} // namespace

int main(int argc, char** argv) {
    std::string presetPath;
    std::string outPath;
    std::string inPath;
    std::string sidechainPath;
    std::string auditionName = "bass";
    double sampleRate = 48000.0;
    bool srSpecified = false;
    double bpm = 172.0;
    int bars = 2;
    bool dryOnly = false;
    bool printMetrics = false;
    std::string notesText;
    double tailSeconds = 0.0;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&](std::string& dst) -> bool {
            if (i + 1 >= argc)
                return false;
            dst = argv[++i];
            return true;
        };
        if (arg == "--preset")
            next(presetPath);
        else if (arg == "--out")
            next(outPath);
        else if (arg == "--in")
            next(inPath);
        else if (arg == "--sidechain")
            next(sidechainPath);
        else if (arg == "--audition")
            next(auditionName);
        else if (arg == "--sr") {
            std::string v;
            if (next(v)) {
                sampleRate = std::strtod(v.c_str(), nullptr);
                srSpecified = true;
            }
        } else if (arg == "--bpm") {
            std::string v;
            if (next(v))
                bpm = std::strtod(v.c_str(), nullptr);
        } else if (arg == "--bars") {
            std::string v;
            if (next(v))
                bars = std::atoi(v.c_str());
        } else if (arg == "--notes") {
            next(notesText);
        } else if (arg == "--tail") {
            std::string v;
            if (next(v))
                tailSeconds = std::strtod(v.c_str(), nullptr);
        } else if (arg == "--dry") {
            dryOnly = true;
        } else if (arg == "--metrics") {
            printMetrics = true;
        } else if (arg.starts_with("-") || !outPath.empty()) {
            outPath.clear();
            break;
        } else {
            outPath = arg;
        }
    }

    if (outPath.empty()) {
        std::cerr << "Usage: cn-render [--preset file.json] [--audition bass|break|pad|arp] "
                     "[--in file.wav] [--sidechain file.wav] [--notes 48,52,55] [--bars 2] [--tail 0] [--bpm 172] "
                     "[--sr 48000] [--dry] [--metrics] --out output.wav\n";
        return 1;
    }

    cn::Preset preset;
    if (!presetPath.empty()) {
        std::string text;
        if (!readTextFile(presetPath, text)) {
            std::cerr << "Failed to read preset: " << presetPath << "\n";
            return 1;
        }
        std::string err;
        auto parsed = cn::parsePreset(text, &err);
        if (!parsed) {
            std::cerr << "Failed to parse preset: " << err << "\n";
            return 1;
        }
        preset = std::move(*parsed);
    }

    std::vector<float> inL, inR, scL, scR;
    double inWavSr = sampleRate;
    if (!inPath.empty()) {
        if (!readWavFile(inPath, inL, inR, inWavSr)) {
            std::cerr << "Failed to read input WAV: " << inPath << "\n";
            return 1;
        }
        if (!srSpecified && inWavSr > 0.0)
            sampleRate = inWavSr;
    }
    if (!sidechainPath.empty()) {
        double scWavSr = sampleRate;
        if (!readWavFile(sidechainPath, scL, scR, scWavSr)) {
            std::cerr << "Failed to read sidechain WAV: " << sidechainPath << "\n";
            return 1;
        }
        if (scWavSr > 0.0 && std::abs(scWavSr - sampleRate) > 1.0)
            std::cerr << "Warning: sidechain WAV sample rate (" << scWavSr << " Hz) differs from render rate ("
                      << sampleRate << " Hz)\n";
    }

    const auto audition = parseAudition(auditionName);
    const int total = std::max(512, static_cast<int>(std::lround(bars * 4.0 * (60.0 / bpm) * sampleRate)));
    std::vector<float> outL, outR;
    if (inL.empty())
        cn::Engine::renderAuditionStem(audition, sampleRate, bpm, total, inL, inR);
    inL.resize(static_cast<std::size_t>(total), 0.0f);
    inR.resize(static_cast<std::size_t>(total), 0.0f);

    if (dryOnly) {
        outL = inL;
        outR = inR;
    } else {
        std::vector<cn::RenderNote> notes;
        for (const int note : parseNotes(notesText))
            notes.push_back({note, 0, total});
        auto params = preset.params;
        params[cn::ParamId::audition] = 0.0f;
        cn::renderOffline(params, preset.routes, preset.curves, sampleRate, bpm, inL, inR, scL.empty() ? nullptr : &scL,
                          scR.empty() ? nullptr : &scR, notes,
                          static_cast<int>(std::lround(std::max(tailSeconds, 0.0) * sampleRate)), outL, outR);
    }

    std::vector<float> interleaved(outL.size() * 2);
    double sumSq = 0.0;
    float peak = 0.0f;
    for (std::size_t i = 0; i < outL.size(); ++i) {
        interleaved[i * 2] = outL[i];
        interleaved[i * 2 + 1] = outR[i];
        sumSq += static_cast<double>(outL[i]) * outL[i] + static_cast<double>(outR[i]) * outR[i];
        peak = std::max(peak, std::max(std::abs(outL[i]), std::abs(outR[i])));
    }

    if (!hba::core::writeWavFloat(outPath, interleaved, 2, static_cast<int>(std::lround(sampleRate)))) {
        std::cerr << "Failed to write WAV: " << outPath << "\n";
        return 1;
    }

    if (printMetrics) {
        const double rms = std::sqrt(sumSq / std::max<double>(1.0, static_cast<double>(interleaved.size())));
        const double rmsDb = 20.0 * std::log10(std::max(rms, 1.0e-7));
        const double peakDb = 20.0 * std::log10(std::max(static_cast<double>(peak), 1.0e-7));
        std::cout << "rms_db=" << rmsDb << " peak_db=" << peakDb << " frames=" << outL.size() << "\n";
    }
    return 0;
}
