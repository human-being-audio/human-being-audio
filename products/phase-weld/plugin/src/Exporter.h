// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "cd/engine.h"
#include "cd/ui/model.h"

#include <hba/host/offline_export.h>

namespace cd {

struct ExportRequest {
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    double sampleRate = 48000.0;
    double bpm = 128.0;
    int bars = 2;

    bool operator==(const ExportRequest&) const = default;
};

class Exporter {
  public:
    Exporter();

    ui::ExportState state() const noexcept { return worker_.state(); }

    void start(const ExportRequest& request, const juce::String& presetName);
    void invalidate() noexcept { worker_.invalidate(); }
    juce::File readyFile() const { return worker_.file(); }
    const ExportRequest& request() const noexcept { return request_; } // the last started
    static juce::File directory();

  private:
    friend class hba::host::PendingWav;
    ExportRequest request_{};
    hba::host::OfflineWavWorker<ExportRequest, ui::ExportState> worker_;
};

} // namespace cd
