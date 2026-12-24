// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "sb/export.h"

#include <hba/core/wav.h>
#include <hba/dsp/gain.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>

namespace sb {

std::vector<float> renderOneShot(const OneShotRequest& req, const std::function<bool()>& cancelled) {
    const double sr = req.sampleRate > 8000.0 ? req.sampleRate : 48000.0;
    Params p = req.params;
    p.set(ParamId::humanize, 0.0f);
    p.set(ParamId::bypass, 0.0f); // the host's bypass mutes playback, not a bounce

    constexpr int kBlock = 256;
    auto engine = std::make_unique<Engine>();
    engine->prepare(sr, kBlock, req.oversampling);
    engine->setRoutes(req.routes);
    engine->setCurves(req.curves);
    engine->setModWheel(req.wheel);
    // Tail as the host is told it (60 dB down, the routes at their longest, the room included), plus latency.
    const double maxSec = std::clamp(Engine::tailSeconds(p, req.routes), 0.40, kMaxOneShotSeconds);
    const int totalFrames = static_cast<int>(std::llround(maxSec * sr)) + engine->latencySamples();
    // Prime cached params and trigger directly (invariant to Kit Map vs Chromatic mode!)
    engine->process(p, nullptr, nullptr, 0);
    engine->trigger(req.articulation, req.velocity, req.pitchRatio);

    std::vector<float> raw(static_cast<std::size_t>(totalFrames) * 2u, 0.0f);
    std::vector<float> bufL(kBlock), bufR(kBlock);
    int done = 0;
    while (done < totalFrames) {
        if (cancelled && cancelled())
            return {};
        const int n = std::min(kBlock, totalFrames - done);
        engine->process(p, bufL.data(), bufR.data(), n);
        for (int i = 0; i < n; ++i) {
            raw[static_cast<std::size_t>(done + i) * 2u] = bufL[static_cast<std::size_t>(i)];
            raw[static_cast<std::size_t>(done + i) * 2u + 1u] = bufR[static_cast<std::size_t>(i)];
        }
        done += n;
    }

    // Strip exact leading latency silence so every bounced one-shot hits SAMPLE-0 grid-locked!
    const int latFrames = std::clamp(engine->latencySamples(), 0, totalFrames / 4);
    float globalPeak = 1e-6f;
    for (float s : raw)
        globalPeak = std::max(globalPeak, std::abs(s));
    const float onsetThresh = globalPeak * static_cast<float>(hba::dsp::dbToGain(-48.0));
    int startFrame = latFrames;
    const int maxSearch = std::min(totalFrames - 1, latFrames + static_cast<int>(0.012 * sr));
    for (int i = latFrames; i < maxSearch; ++i) {
        if (std::abs(raw[static_cast<std::size_t>(i) * 2u]) >= onsetThresh ||
            std::abs(raw[static_cast<std::size_t>(i) * 2u + 1u]) >= onsetThresh) {
            startFrame = std::max(0, i - 2);
            break;
        }
    }

    // Trim trailing silence below -72 dBFS (keeping at least 180 ms)
    const float tailThresh = static_cast<float>(hba::dsp::dbToGain(-72.0));
    int lastAudible = std::min(totalFrames - 1, startFrame + static_cast<int>(0.18 * sr));
    for (int i = totalFrames - 1; i >= lastAudible; --i) {
        const float l = std::abs(raw[static_cast<std::size_t>(i) * 2u]);
        const float r = std::abs(raw[static_cast<std::size_t>(i) * 2u + 1u]);
        if (l > tailThresh || r > tailThresh) {
            lastAudible = i;
            break;
        }
    }
    const int tailPad = static_cast<int>(0.012 * sr);
    const int endFrame = std::min(totalFrames, lastAudible + tailPad);
    const int outFrames = std::max(1, endFrame - startFrame);

    std::vector<float> out(static_cast<std::size_t>(outFrames) * 2u);
    for (int i = 0; i < outFrames; ++i) {
        out[static_cast<std::size_t>(i) * 2u] = raw[static_cast<std::size_t>(startFrame + i) * 2u];
        out[static_cast<std::size_t>(i) * 2u + 1u] = raw[static_cast<std::size_t>(startFrame + i) * 2u + 1u];
    }

    // 4-sample micro fade-in if needed + 6 ms raised-cosine fade-out to exact zero
    const int fadeIn = std::min(4, outFrames);
    for (int i = 0; i < fadeIn; ++i) {
        const float g = static_cast<float>(i) / static_cast<float>(fadeIn);
        out[static_cast<std::size_t>(i) * 2u] *= g;
        out[static_cast<std::size_t>(i) * 2u + 1u] *= g;
    }
    const int fadeOut = std::min(outFrames / 4, static_cast<int>(0.006 * sr));
    for (int i = 0; i < fadeOut; ++i) {
        const float g =
            0.5f *
            (1.0f + std::cos(static_cast<float>(hba::dsp::kPi) * static_cast<float>(i) / static_cast<float>(fadeOut)));
        const auto idx = static_cast<std::size_t>(outFrames - fadeOut + i) * 2u;
        out[idx] *= g;
        out[idx + 1u] *= g;
    }

    if (req.normalizePeak) {
        float peak = 1e-6f;
        for (float s : out)
            peak = std::max(peak, std::abs(s));
        const float target = static_cast<float>(hba::dsp::dbToGain(-0.5));
        const float gain = target / peak;
        for (float& s : out)
            s *= gain;
    }
    return out;
}

bool writeWavFloat(const std::string& path, const std::vector<float>& interleavedStereo, int sampleRate) {
    return hba::core::writeWavFloat(path, interleavedStereo, 2, sampleRate);
}

std::string keyTaggedStem(const std::string& presetName, float bodyHz) {
    std::string clean;
    for (char c : presetName) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
            clean.push_back(c);
        else if (c == ' ' || c == '-' || c == '_') {
            if (!clean.empty() && clean.back() != '_')
                clean.push_back('_');
        }
    }
    while (!clean.empty() && clean.back() == '_')
        clean.pop_back();
    if (clean.empty())
        clean = "StrikeBody";
    char suffix[40]{};
    const std::string note = hzToNoteTag(bodyHz);
    std::snprintf(suffix, sizeof(suffix), "_%s_%.0fHz", note.c_str(), static_cast<double>(bodyHz));
    return clean + suffix;
}

} // namespace sb
