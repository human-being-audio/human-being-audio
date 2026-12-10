// SPDX-License-Identifier: AGPL-3.0-or-later
// Continuum UI model interface extending hba::kit::Model with Optimal Transport,
// Concatenative Corpus, Giant-FFT Sculpt, and live audio-reactive telemetry.
#pragma once

#include "cn/engine.h"
#include "cn/modulation.h"
#include "cn/modulators.h"
#include "cn/param_help.h"
#include "cn/params.h"
#include "cn/sculpt.h"

#include <hba/kit/typed_model.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cn::ui {

struct Visuals {
    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float rms = 0.0f;
    float gainReductionDb = 0.0f;
    bool sounding = false;

    double sampleRate = 48000.0;
    int fftSize = 2048;
    int latencySamples = 3072;

    std::array<float, TelemetrySnapshot::kSpecBins> specIn{};
    std::array<float, TelemetrySnapshot::kSpecBins> specTarget{};
    std::array<float, TelemetrySnapshot::kSpecBins> specOut{};

    std::array<TelemetrySnapshot::TransportArc, TelemetrySnapshot::kMaxTransportArcs> arcs{};
    int arcCount = 0;

    float corpusManualX = 0.48f;
    float corpusManualY = 0.32f;
    float corpusTrackedX = 0.5f;
    float corpusTrackedY = 0.3f;
    float corpusEffX = 0.48f;
    float corpusEffY = 0.32f;
    std::array<float, kCorpusCellCount> cellWeights{};
    std::array<float, kCorpusWavePreview> kernelWave{};
    std::array<float, TelemetrySnapshot::kSpecBins> kernelMag{};

    bool hasSculpt = false;
    float playheadNorm = 0.0f;
    float phraseMs = 2790.0f;

    float subCorr = 1.0f;

    std::array<float, kModCount> modPhases{};
    std::array<hba::dsp::LaneTime, kModCount> modTimes{};
    std::array<double, kModCount> modClocks{};
    std::array<float, kModSourceCount> sourceValues{};
    std::array<float, kModDestCount> playedDests{};
};

enum class SculptState { idle, sculpting, ready };
enum class ExportState { idle, rendering, ready, failed };

using PresetInfo = hba::kit::PresetInfo;

// What the studio kit reads of Continuum beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = cn::ModMatrix;
    using Params = cn::Params;
    using Motion = cn::Motion;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static constexpr std::array<std::string_view, kModSourceCount> tags{
        "Off", "Mod 1", "Mod 2", "Mod 3", "Mod 4", "Mod 5", "Mod 6", "Env", "Cent", "Flux", "Whl",
        "Prs", "Note",  "M1",    "M2",    "M3",    "M4",    "M5",    "M6",  "M7",   "M8"};
    static std::string_view unit(Unit unit);
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    virtual Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const Curve& curve) = 0;

    virtual const Visuals& visuals() = 0;
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    virtual SculptState sculptState() const { return SculptState::idle; }
    virtual std::uint64_t sculptRevision() const { return 0; }
    virtual std::string sculptLabel() const { return "LIVE RING"; }
    virtual std::array<std::uint8_t, kSculptHeatCols * kSculptHeatRows> sculptHeatmap() const { return {}; }
    virtual std::array<SculptBuffer::PeakShift, 16> sculptShifts() const { return {}; }
    virtual int sculptShiftCount() const { return 0; }
    virtual bool hasUserCorpus() const { return false; }
    virtual std::string corpusLabel() const { return "Metals"; }

    virtual void triggerCaptureSculpt() {}
    virtual void triggerCaptureB() {}
    virtual void clearUserCorpus() {}
    virtual void browseAudioFile() {}

    virtual ExportState exportState() const { return ExportState::idle; }
    virtual void bounceExport() {}
    virtual void dragExportedFile() {}

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return seen().sounding; }

    float reportedSource(int s) const { return seen().sourceValues[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const;
    hba::kit::LaneReport reportedLane(int m) const;

  private:
    // The engine's report is read through a non-const call (it may refresh); reading it changes nothing here.
    const Visuals& seen() const { return const_cast<Model&>(*this).visuals(); }
};

} // namespace cn::ui
