// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include <hba/kit/typed_model.h>
#include <hba/kit/play.h>

#include "rc/modulation.h"
#include "rc/modulators.h"
#include "rc/param_help.h"
#include "rc/params.h"
#include "rc/telemetry.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace rc::ui {

using PresetInfo = hba::kit::PresetInfo;

struct Visuals {
    static constexpr int kSpectrumBands = 160;

    TelemetrySnapshot engine{};
    std::array<float, kSpectrumBands> spectrumDb{};
    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float gainReductionDb = 0.0f;
};

// What the studio kit reads of Hitglide beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = rc::Matrix;
    using Params = rc::Params;
    using Motion = rc::Motion;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static constexpr bool via = true;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
    static Params rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    virtual const Visuals& visuals() const = 0;
    double sampleRate() const { return static_cast<double>(std::max(8000.0f, visuals().engine.sampleRate)); }

    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    // Sample loading, Last-4 capture history & audition hooks (implemented in PluginModel).
    virtual bool hasUserSample() const { return visuals().engine.hasUserSample; }
    virtual std::string userSampleName() const { return {}; }
    virtual bool fileDragActive() const { return false; }
    virtual void browseUserSample() {}
    virtual void clearUserSample() {}
    virtual void pinLiveCapture() {}
    virtual void selectHitSlot(int /*slot*/) {}
    virtual void auditionHit() {}

    // Beat-1 WAV & MIDI drag-out export hooks (implemented in PluginModel).
    virtual hba::kit::DragOut::Status wavExportStatus() const { return {}; }
    virtual void renderPhraseWav() {}
    virtual void dragPhraseWav() {}
    virtual void dragPhraseMidi() {}

    bool sounding() const final { return visuals().engine.active; }

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;

    float reportedSource(int s) const { return visuals().engine.source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().engine.played[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;
    // The modulators and the follower at rest, the MIDI sources where the engine holds them.
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace rc::ui
