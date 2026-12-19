// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Background stereo WAV bounce for drag-out from Halide straight onto a DAW timeline or sampler track.
#pragma once

#include "hl/engine.h"
#include "hl/ui/model.h"

#include <hba/host/offline_export.h>

#include <string>

namespace hl {

struct BounceRequest {
    Params params{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    hba::dsp::TuningTable tuning = hba::dsp::TuningTable::equal12();
    double sampleRate = 48000.0;
    double bpm = 120.0;
    int oversampling = 2;
};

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

} // namespace hl
