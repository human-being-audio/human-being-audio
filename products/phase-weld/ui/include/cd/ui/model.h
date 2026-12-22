// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Phase Weld UI model interface extending hba::kit::Model with 24-Band Bark Force-Field telemetry,
// 0-degree Kick-Sub Phase Servo readouts, live Peer Field Bus badges, and offline WAV export.
#pragma once

#include "cd/modulation.h"
#include "cd/modulators.h"
#include "cd/param_help.h"
#include "cd/params.h"

#include <hba/kit/typed_model.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cd::ui {

struct Visuals {
    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float gainReductionDb = 0.0f; // Positive dB of attenuation (>= 0)
    bool sounding = false;
    bool keyActive = false;

    double sampleRate = 48000.0;
    int osFactor = 2;
    int latencySamples = 2151;

    std::array<float, kBarkCount> barkMain{};
    std::array<float, kBarkCount> barkKey{};
    std::array<float, kBarkCount> barkGainDb{};
    std::array<float, kBarkCount> barkPart{};
    std::array<float, kBarkCount> barkCollision{};

    float rawPhaseErrDeg = 0.0f;
    float lockedPhaseErrDeg = 0.0f;
    float subCoherence = 0.0f;
    float collisionPeak = 0.0f;

    std::array<bool, kPeerBusCount> peerActive{};
    std::array<int, kPeerBusCount> peerRole{};
    std::array<float, kPeerBusCount> peerRms{};

    std::array<float, kModCount> modPhases{};
    std::array<hba::dsp::LaneTime, kModCount> modTimes{};
    std::array<double, kModCount> modClocks{};
    std::array<float, kModSourceCount> sourceValues{};
    std::array<float, kModDestCount> playedDests{};
};

enum class ExportState { idle, rendering, ready, failed };

using PresetInfo = hba::kit::PresetInfo;

// What the studio kit reads of Phase Weld beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = cd::ModMatrix;
    using Params = cd::Params;
    using Motion = cd::Motion;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static constexpr std::array<std::string_view, kModSourceCount> tags{
        "Off", "Mod 1", "Mod 2", "Mod 3", "Mod 4", "Mod 5", "Mod 6", "Key", "Coll", "Phase", "Cent", "Flux",
        "Whl", "Prs",   "Note",  "M1",    "M2",    "M3",    "M4",    "M5",  "M6",   "M7",    "M8"};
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

    virtual ExportState exportState() const { return ExportState::idle; }
    virtual void bounceExport() {}
    virtual void dragExportedFile() {}

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return seen().sounding; }
    // At rest, the performance pad's X and Y push Force and Parting as the engine will.
    float played(int id) override;

    float reportedSource(int s) const { return seen().sourceValues[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const;
    hba::kit::LaneReport reportedLane(int m) const;

  private:
    // The engine's report is read through a non-const call (it may refresh); reading it changes nothing here.
    const Visuals& seen() const { return const_cast<Model&>(*this).visuals(); }
};

} // namespace cd::ui
