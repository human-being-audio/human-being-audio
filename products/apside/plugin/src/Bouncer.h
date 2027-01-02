// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Background stereo WAV bounce for drag-out from Apside straight onto a DAW timeline or sampler track.
#pragma once

#include "aps/engine.h"
#include "aps/ui/model.h"

#include <hba/host/offline_export.h>

#include <functional>
#include <string>
#include <vector>

namespace aps {

struct BounceRequest {
    Params params{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    float wheel = 0.0f;
    hba::dsp::TuningTable tuning = hba::dsp::TuningTable::equal12();
    double sampleRate = 48000.0;
    double bpm = 120.0;
    int oversampling = 2;
    bool operator==(const BounceRequest&) const = default;
};

inline constexpr double kBounceMaxTailSeconds = 8.0;
inline constexpr double kBounceCutFadeSeconds = 0.5;
inline constexpr double kBounceEndFadeSeconds = 0.02;

std::vector<float> renderBounce(const BounceRequest& req, const std::function<bool()>& cancelled);

class Bouncer {
  public:
    Bouncer();

    bool start(const BounceRequest& req, const std::string& presetName);
    void invalidate() noexcept { worker_.invalidate(); }
    ui::BounceState state() const noexcept { return worker_.state(); }
    juce::File file() const { return worker_.file(); }

  private:
    static std::vector<float> renderAudio(const BounceRequest& req, const hba::host::RenderCancel& cancel);

    hba::host::OfflineWavWorker<BounceRequest, ui::BounceState> worker_;
};

} // namespace aps
