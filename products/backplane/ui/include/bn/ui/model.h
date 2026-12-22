// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Backplane UI model interface extending hba::kit::Model with 3-lane structural telemetry,
// interactive Drawable Poly-ADAA2 LUT transfer curve state, and offline WAV export.
#pragma once

#include "bn/engine.h"
#include "bn/lut_adaa.h"
#include "bn/modulation.h"
#include "bn/modulators.h"
#include "bn/param_help.h"
#include "bn/params.h"

#include <hba/kit/typed_model.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bn::ui {

struct Visuals {
    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float rms = 0.0f;
    float gainReductionDb = 0.0f; // Positive dB of gain reduction (>= 0)
    bool sounding = false;

    double sampleRate = 48000.0;
    int osFactor = 2;
    int latencySamples = 2151;

    std::array<float, kLaneCount> laneLevel{};
    std::array<float, kSpectrumBins> specA{};
    std::array<float, kSpectrumBins> specB{};
    std::array<float, kSpectrumBins> specC{};

    float lutProbeIn = 0.0f;

    std::array<float, kModCount> modPhases{};
    std::array<hba::dsp::LaneTime, kModCount> modTimes{};
    std::array<double, kModCount> modClocks{};
    std::array<float, kModSourceCount> sourceValues{};
    std::array<float, kModDestCount> playedDests{};
};

enum class ExportState { idle, rendering, ready, failed };

using PresetInfo = hba::kit::PresetInfo;

// What the studio kit reads of Backplane beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = bn::ModMatrix;
    using Params = bn::Params;
    using Motion = bn::Motion;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static constexpr std::array<std::string_view, kModSourceCount> tags{
        "Off", "Mod 1", "Mod 2", "Mod 3", "Mod 4", "Mod 5", "Mod 6", "Env A", "Env B", "Env C", "Cent", "Flux",
        "Whl", "Prs",   "Note",  "M1",    "M2",    "M3",    "M4",    "M5",    "M6",    "M7",    "M8",   "Side"};
    static std::string_view unit(Unit unit);
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    virtual Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const Curve& curve) = 0;

    virtual MapCurve lutCurve() const = 0;
    virtual void setLutCurve(const MapCurve& curve) = 0;
    virtual void beginLutEdit() { beginCurveEdit(); }
    virtual void endLutEdit() {}
    virtual std::uint64_t lutRevision() const { return 0; }

    virtual const Visuals& visuals() = 0;
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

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

} // namespace bn::ui
