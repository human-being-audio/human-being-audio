// SPDX-License-Identifier: AGPL-3.0-or-later
// Continuum offline CLI renderer (supports factory presets, audition stems, sidechain WAVs, and macro_audit.py).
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

std::uint16_t readLe16(const unsigned char* p) {
    return static_cast<std::uint16_t>(p[0] | (static_cast<std::uint16_t>(p[1]) << 8u));
}

std::uint32_t readLe32(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0] | (static_cast<std::uint32_t>(p[1]) << 8u) |
                                      (static_cast<std::uint32_t>(p[2]) << 16u) |
                                      (static_cast<std::uint32_t>(p[3]) << 24u));
}

// Minimal PCM16 / Float32 WAV loader for CLI input & sidechain testing.
bool readWavFile(const std::string& path, std::vector<float>& left, std::vector<float>& right, double& sampleRate) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return false;
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.size() < 44 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
        return false;

    std::uint16_t audioFmt = 0, channels = 0, bitsPerSample = 0;
    std::uint32_t sr = 48000;
    std::size_t dataOffset = 0, dataSize = 0;
    for (std::size_t pos = 12; pos + 8 <= bytes.size();) {
        const std::uint32_t sz = readLe32(bytes.data() + pos + 4);
        if (std::memcmp(bytes.data() + pos, "fmt ", 4) == 0 && pos + 8 + 16 <= bytes.size()) {
            audioFmt = readLe16(bytes.data() + pos + 8);
            channels = readLe16(bytes.data() + pos + 10);
            sr = readLe32(bytes.data() + pos + 12);
            bitsPerSample = readLe16(bytes.data() + pos + 22);
        } else if (std::memcmp(bytes.data() + pos, "data", 4) == 0) {
            dataOffset = pos + 8;
            dataSize = std::min<std::size_t>(sz, bytes.size() - dataOffset);
            break;
        }
        pos += 8 + sz + (sz & 1u);
    }
    if (dataOffset == 0 || channels == 0 || sr == 0)
        return false;
    sampleRate = static_cast<double>(sr);
    const std::size_t bytesPerSample = bitsPerSample / 8u;
    if (bytesPerSample == 0)
        return false;
    const std::size_t frames = dataSize / (bytesPerSample * channels);
    left.resize(frames);
    right.resize(frames);
    const unsigned char* p = bytes.data() + dataOffset;
    for (std::size_t f = 0; f < frames; ++f) {
        auto sampleAt = [&](std::size_t ch) -> float {
            const unsigned char* s = p + (f * channels + std::min<std::size_t>(ch, channels - 1)) * bytesPerSample;
            if (audioFmt == 3 && bitsPerSample == 32) {
                float v = 0.0f;
                std::memcpy(&v, s, 4);
                return v;
            }
            if (audioFmt == 1 && bitsPerSample == 16) {
                const auto v = static_cast<std::int16_t>(readLe16(s));
                return static_cast<float>(v) / 32768.0f;
            }
            if (audioFmt == 1 && bitsPerSample == 24) {
                std::int32_t v = static_cast<std::int32_t>(s[0]) | (static_cast<std::int32_t>(s[1]) << 8) |
                                 (static_cast<std::int32_t>(s[2]) << 16);
                if (v & 0x800000)
                    v |= ~0xffffff;
                return static_cast<float>(v) / 8388608.0f;
            }
            return 0.0f;
        };
        left[f] = sampleAt(0);
        right[f] = channels > 1 ? sampleAt(1) : left[f];
    }
    return true;
}

cn::AuditionLoop parseAudition(const std::string& name) {
    if (name == "break" || name == "drum" || name == "drums")
        return cn::AuditionLoop::drumBreak;
    if (name == "choir" || name == "pad")
        return cn::AuditionLoop::choirPad;
    if (name == "pluck" || name == "arp")
        return cn::AuditionLoop::pluckArp;
    return cn::AuditionLoop::neuroBass;
}

} // namespace

int main(int argc, char** argv) {
    std::string presetPath;
    std::string outPath;
    std::string inPath;
    std::string sidechainPath;
    std::string auditionName = "bass";
    double sampleRate = 48000.0;
    double bpm = 172.0;
    int bars = 2;
    bool dryOnly = false;
    bool printMetrics = false;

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
            if (next(v))
                sampleRate = std::strtod(v.c_str(), nullptr);
        } else if (arg == "--bpm") {
            std::string v;
            if (next(v))
                bpm = std::strtod(v.c_str(), nullptr);
        } else if (arg == "--bars") {
            std::string v;
            if (next(v))
                bars = std::atoi(v.c_str());
        } else if (arg == "--dry") {
            dryOnly = true;
        } else if (arg == "--metrics") {
            printMetrics = true;
        } else if (outPath.empty()) {
            outPath = arg;
        }
    }

    if (outPath.empty()) {
        std::cerr << "Usage: cn-render [--preset file.json] [--audition bass|break|choir|pluck] "
                     "[--in file.wav] [--sidechain file.wav] [--bars 2] [--bpm 172] [--sr 48000] "
                     "[--dry] [--metrics] --out output.wav\n";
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
    double wavSr = sampleRate;
    if (!inPath.empty() && !readWavFile(inPath, inL, inR, wavSr)) {
        std::cerr << "Failed to read input WAV: " << inPath << "\n";
        return 1;
    }
    if (!sidechainPath.empty() && !readWavFile(sidechainPath, scL, scR, wavSr)) {
        std::cerr << "Failed to read sidechain WAV: " << sidechainPath << "\n";
        return 1;
    }

    const auto audition = parseAudition(auditionName);
    std::vector<float> outL, outR;

    if (dryOnly) {
        const int total = std::max(512, static_cast<int>(std::lround(bars * 4.0 * (60.0 / bpm) * sampleRate)));
        cn::Engine::renderAuditionStem(audition, sampleRate, bpm, total, outL, outR);
    } else {
        if (!cn::Engine::renderOffline(preset.params, preset.routes, preset.curves, sampleRate, bpm, bars,
                                       inL.empty() ? nullptr : inL.data(), inR.empty() ? nullptr : inR.data(),
                                       static_cast<int>(inL.size()), scL.empty() ? nullptr : scL.data(),
                                       scR.empty() ? nullptr : scR.data(), static_cast<int>(scL.size()), nullptr,
                                       nullptr, outL, outR, audition)) {
            std::cerr << "Render failed\n";
            return 1;
        }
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
