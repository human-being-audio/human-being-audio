// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "cn/engine.h"
#include "cn/ui/model.h"

#include <hba/host/offline_export.h>

namespace cn {

struct ExportRequest {
    Params params = Params::defaults();
    ModRoutes routes = defaultRoutes();
    ModCurves curves = defaultModCurves();
    double sampleRate = 48000.0;
    double bpm = 172.0;
    int bars = 2;
    SculptHandle sculpt;
    CorpusHandle userCorpus;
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

} // namespace cn
