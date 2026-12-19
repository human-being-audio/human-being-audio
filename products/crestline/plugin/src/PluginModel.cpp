// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "PluginModel.h"

#include "../../tools/test_signal.h"

#include <hba/core/test_signals.h>
#include <hba/kit/library.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace cr {

namespace {
// Mix Lock and Delta are studio monitoring/routing choices, never reverted by Undo or A/B.
bool inHistory(ParamId id) { return id != ParamId::mixLock && id != ParamId::delta; }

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
        auto engine = std::make_unique<Engine>();
        engine->prepare(kRate, kBlock);
        engine->setRoutes(preset.routes);
        engine->setModCurves(preset.curves);
        auto sig = tools::makeTestSignal("mix", static_cast<double>(kBlock * kBlocks) / kRate, kRate, 172.0);
        double ppq = 0.0;
        for (int b = 0; b < kBlocks; ++b) {
            const auto at = static_cast<std::size_t>(b * kBlock);
            engine->process(preset.params, Transport{172.0, ppq, true}, sig.left.data() + at, sig.right.data() + at,
                            kBlock);
            ppq += 172.0 / 60.0 * kBlock / kRate;
        }
        return hba::kit::measurePrint(sig.left, sig.right, kRate);
    };
    return true;
}

std::optional<hba::core::Level> PluginModel::mutateLevel(std::span<const float> values) const {
    Params params = processor_.currentParams();
    for (int i = 0; i < kParamCount && static_cast<std::size_t>(i) < values.size(); ++i)
        params.set(static_cast<ParamId>(i), values[static_cast<std::size_t>(i)]);
    return signalLevel(params);
}

hba::core::Level PluginModel::signalLevel(const Params& params) const {
    constexpr double kRate = 48000.0;
    constexpr int kBlock = 256, kBlocks = 64;
    static const auto kAudio = hba::core::testSignal(hba::core::TestSource::mix, kBlock * kBlocks, kRate, 172.0);
    Params p = params;
    p.set(ParamId::delta, 0.0f);
    p.set(ParamId::peerBus, 0.0f);    // never publish offline probes to the live PeerBusRegistry
    p.set(ParamId::oversample, 0.0f); // 1x for fast offline level measurement
    auto engine = std::make_unique<Engine>();
    engine->prepare(kRate, kBlock);
    engine->setRoutes(processor_.routes());
    engine->setModCurves(processor_.curves.all());
    std::vector<float> left(static_cast<std::size_t>(kBlock * kBlocks)), right(left.size());
    for (std::size_t i = 0; i < left.size(); ++i) {
        left[i] = kAudio[i * 2];
        right[i] = kAudio[i * 2 + 1];
    }
    double ppq = 0.0;
    for (int b = 0; b < kBlocks; ++b) {
        const auto at = static_cast<std::size_t>(b * kBlock);
        engine->process(p, Transport{172.0, ppq, true}, left.data() + at, right.data() + at, kBlock);
        ppq += 172.0 / 60.0 * kBlock / kRate;
    }
    return hba::core::measureLevel(left, right, kRate);
}

} // namespace cr
