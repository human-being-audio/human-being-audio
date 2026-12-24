// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include <hba/core/test_signals.h>
#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace cn {

namespace {
// Audition is what the player listens through it with, not part of the sound: Undo and A/B leave it.
bool inHistory(ParamId id) { return id != ParamId::audition; }

} // namespace

PluginModel::PluginModel(PluginProcessor& processor) : StudioPluginModel(processor, inHistory) { refreshVisuals(); }

void PluginModel::refreshVisuals() {
    const auto now = juce::Time::getHighResolutionTicks();
    const double seconds =
        lastUpdateTicks_ == 0 ? 0.0 : juce::Time::highResolutionTicksToSeconds(now - lastUpdateTicks_);
    lastUpdateTicks_ = now;
    processor_.analysis.update(visuals_, static_cast<float>(std::min(seconds, 0.25)));
    invalidateRest();
}

bool PluginModel::presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const {
    const auto& all = processor_.presets.all();
    if (index < 0 || index >= static_cast<int>(all.size()))
        return false;
    const Preset preset = all[static_cast<std::size_t>(index)];
    key = std::hash<std::string>{}(serialisePreset(preset));
    job = [preset] {
        std::vector<float> left, right;
        renderPrint(preset.params, preset.routes, preset.curves, left, right);
        return hba::kit::measurePrint(left, right, kPrintRate);
    };
    return true;
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    Params params = processor_.currentParams();
    for (int i = 0; i < kParamCount && static_cast<std::size_t>(i) < values.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        params[id] = clampValue(spec(id), values[static_cast<std::size_t>(i)]);
    }
    return signalLevel(params);
}

hba::core::Level PluginModel::signalLevel(const Params& params) const {
    constexpr double kRate = 48000.0;
    constexpr double kBpm = 172.0;
    // Fixed 4.5 s render (1.5 s warmup > 1 Bar at 172 BPM, then 3.0 s measured) so even 1-Bar echoes
    // and multi-repeat feedback buildup are settled inside the measured window, with identical framing
    // for baseline and candidate.
    constexpr int kBlock = 256;
    constexpr int kWarmupBlocks = 282;
    constexpr int kMeasureBlocks = 562;
    constexpr int kTotalBlocks = kWarmupBlocks + kMeasureBlocks;
    static const auto kAudio = hba::core::testSignal(hba::core::TestSource::mix, kBlock * kTotalBlocks, kRate, kBpm);
    static const auto kSide = hba::core::testSignal(hba::core::TestSource::bass, kBlock * kTotalBlocks, kRate, kBpm);
    Params p = params;
    p[ParamId::audition] = 0.0f;
    auto engine = std::make_unique<Engine>();
    engine->prepare(kRate, kBlock);
    engine->setRoutes(processor_.playedRoutes());
    engine->setModCurves(processor_.curves.all());
    std::vector<float> left(static_cast<std::size_t>(kBlock * kTotalBlocks)), right(left.size());
    std::vector<float> scL(left.size()), scR(left.size());
    for (std::size_t i = 0; i < left.size(); ++i) {
        left[i] = kAudio[i * 2];
        right[i] = kAudio[i * 2 + 1];
        scL[i] = kSide[i * 2];
        scR[i] = kSide[i * 2 + 1];
    }
    double ppq = 0.0;
    for (int b = 0; b < kTotalBlocks; ++b) {
        const auto at = static_cast<std::size_t>(b * kBlock);
        engine->process(p, Transport{kBpm, ppq, true}, left.data() + at, right.data() + at, kBlock, scL.data() + at,
                        scR.data() + at);
        ppq += kBpm / 60.0 * kBlock / kRate;
    }
    const auto start = static_cast<std::size_t>(kWarmupBlocks * kBlock);
    const auto len = static_cast<std::size_t>(kMeasureBlocks * kBlock);
    return hba::core::measureLevel(std::span<const float>(left).subspan(start, len),
                                   std::span<const float>(right).subspan(start, len), kRate);
}

} // namespace cn
