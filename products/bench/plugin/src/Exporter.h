// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "bn/engine.h"
#include "bn/ui/model.h"

#include <hba/host/offline_export.h>

namespace bn {

struct ExportRequest {
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    MapCurve lutCurve = defaultLutCurve();
    double sampleRate = 48000.0;
    double bpm = 128.0;
    int bars = 2;
};

class Exporter {
  public:
    Exporter();

    ui::ExportState state() const noexcept { return worker_.state(); }

    void start(const ExportRequest& request, const juce::String& presetName);
    void invalidate() noexcept { worker_.invalidate(); }
    juce::File readyFile() const { return worker_.file(); }
    static juce::File directory();

  private:
    hba::host::OfflineWavWorker<ExportRequest, ui::ExportState> worker_;
};

} // namespace bn
