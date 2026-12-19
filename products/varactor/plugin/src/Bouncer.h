// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Background stereo WAV bounce for drag-out from Varactor straight onto an Ableton Live 12 timeline or Simpler track.
#pragma once

#include "vr/engine.h"
#include "vr/ui/model.h"

#include <hba/host/offline_export.h>

#include <string>
#include <vector>

namespace vr {

struct BounceRequest {
    Params params{};
    ModRoutes routes{};
    ModCurves curves = defaultModCurves();
    SeqPattern sequence = defaultSeqPattern();
    double sampleRate = 48000.0;
    double bpm = 132.0;
    int oversampling = 2;
    int rootMidi = 48;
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

} // namespace vr
