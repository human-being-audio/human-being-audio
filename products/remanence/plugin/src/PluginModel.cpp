// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include "../../tools/test_signal.h"

#include <hba/core/test_signals.h>
#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace rm {

namespace {
// Mix Lock (Send/Return track mode) and Quality (CPU budget) are studio setup choices, never reverted by Undo or A/B.
bool inHistory(ParamId id) { return id != ParamId::mixLock && id != ParamId::quality; }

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
        constexpr double kRate = 48000.0;
        constexpr int kBlock = 256, kBlocks = 94;
        const int total = kBlock * kBlocks;
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, kBlock);
        engine->setRoutes(preset.routes);
        engine->setModCurves(preset.curves);
        std::vector<float> left, right;
        tools::renderTestSignal(left, right, total, kRate, 128.0);
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->process(preset.params, Transport{128.0, ppq, true}, left.data() + at, right.data() + at, kBlock);
            ppq += 128.0 / 60.0 * kBlock / kRate;
        }
        return hba::kit::measurePrint(left, right, kRate);
    };
    return true;
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    Params params = processor_.currentParams();
    for (std::size_t i = 0; i < static_cast<std::size_t>(kParamCount) && i < values.size(); ++i) {
        const auto id = static_cast<ParamId>(i);
        params[id] = clampValue(spec(id), values[i]);
    }
    return signalLevel(params);
}

hba::core::Level PluginModel::signalLevel(const Params& params) const {
    constexpr double kRate = 48000.0;
    constexpr double kBpm = 172.0;
    // Fixed 4.5 s render (1.5 s warmup > 1 Bar at 172 BPM, then 3.0 s measured) so 1-Bar / 2 s echo taps
    // and multi-repeat dub feedback buildup are settled inside the measured window, with identical framing
    // for baseline and candidate.
    constexpr int kBlock = 256;
    constexpr int kWarmupBlocks = 282;
    constexpr int kMeasureBlocks = 562;
    constexpr int kTotalBlocks = kWarmupBlocks + kMeasureBlocks;
    static const auto kMain = hba::core::testSignal(hba::core::TestSource::mix, kBlock * kTotalBlocks, kRate, kBpm);
    static const auto kKey = hba::core::testSignal(hba::core::TestSource::drums, kBlock * kTotalBlocks, kRate, kBpm);
    Params p = params;
    p[ParamId::quality] = 0.0f; // 1x oversampling for quick offline level measurement
    // Clear momentary transport holds that would freeze an empty ring or brake the loop to silence on a fresh Engine.
    p[ParamId::freeze] = 0.0f;
    p[ParamId::brake] = 0.0f;
    if (p.flag(ParamId::sendThrow) || static_cast<MidiMode>(p.choice(ParamId::midiMode)) == MidiMode::sendThrow)
        p[ParamId::dubThrow] = 1.0f;

    auto engine = std::make_unique<Engine>();
    engine->prepare(kRate, kBlock, 1);
    engine->setRoutes(processor_.routes());
    engine->setModCurves(processor_.curves.all());
    std::vector<float> left(static_cast<std::size_t>(kBlock * kTotalBlocks)), right(left.size());
    std::vector<float> scL(left.size()), scR(left.size());
    for (std::size_t i = 0; i < left.size(); ++i) {
        left[i] = kMain[i * 2];
        right[i] = kMain[i * 2 + 1];
        scL[i] = kKey[i * 2];
        scR[i] = kKey[i * 2 + 1];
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

} // namespace rm
