// Everything the interface knows about the outside world. The plugin implements it over JUCE; the
// off-screen harness implements it with canned data. It is the studio kit's model over Tract Form's
// tables (hba/kit/typed_model.h).
#pragma once

#include <hba/kit/typed_model.h>

#include "tf/modulation.h"
#include "tf/modulators.h"
#include "tf/param_help.h"
#include "tf/params.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tf::ui {

// Display-ready data, refreshed by the model once per frame.
struct Visuals {
    static constexpr int kScopePoints = 512;
    static constexpr int kGonioPoints = 256;
    static constexpr int kSpectrumBands = 160;

    // Two periods of the master sine (the lock), the sub and the growl as they are summed into the
    // output (before the amp gate), and the output, phase-locked to the master. -1..1.
    std::array<float, kScopePoints> scopeMaster{};
    std::array<float, kScopePoints> scopeSub{};
    std::array<float, kScopePoints> scopeGrowl{};
    std::array<float, kScopePoints> scopeOut{};

    // Recent output sample pairs for the phase scope. -1..1.
    std::array<float, kGonioPoints> gonioLeft{};
    std::array<float, kGonioPoints> gonioRight{};
    float correlation = 0.0f;

    // Output spectrum in dBFS, log-spaced from 20 Hz to 20 kHz.
    std::array<float, kSpectrumBands> spectrumDb{};

    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float gainReductionDb = 0.0f; // the limiters', now
    float growlClipDb = 0.0f;     // the growl clipper's, mean over the last block
    float squashMakeupDb = 0.0f;  // Squash's make-up gain now

    // What the modulation is doing: each modulator's send and phase, every source, every route's
    // contribution, and every parameter as played.
    ModulationState mod{};

    float hz = 0.0f;
    int note = -1; // MIDI note, -1 when silent
    bool gate = false;

    // Where the engine runs: the host's tempo and sample rate, and Quality's oversampling factor.
    double bpm = 174.0;
    double sampleRate = 48000.0;
    int oversampling = 4;
};

enum class ResampleState { idle, rendering, ready, failed };

using PresetInfo = hba::kit::PresetInfo;

// What the studio kit reads of Tract Form beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = tf::ModMatrix;
    using Params = tf::Params;
    using Motion = tf::Motion;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static constexpr bool via = true;
    static constexpr std::array<std::string_view, kModSourceCount> tags{
        "Off",   "Mod 1", "Mod 2", "Mod 3", "Mod 4", "Mod 5", "Mod 6", "Env 2", "Pad X", "Pad Y", "Vel", "Note",
        "Wheel", "Press", "Slide", "Rand",  "M1",    "M2",    "M3",    "M4",    "M5",    "M6",    "M7",  "M8"};
    static std::string_view unit(Unit unit);
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    virtual Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const Curve& curve) = 0;

    virtual const Visuals& visuals() = 0;
    // The parameter values a preset would load. False if unavailable.
    virtual bool presetParams(int /*index*/, Params& /*out*/) const { return false; }
    // A library fingerprint for preset `index`: a key for its content, and a job (run on a worker thread)
    // that renders it through the engine and measures it. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    virtual ResampleState resampleState() const { return ResampleState::idle; }
    virtual void resample() {}
    // Starts a drag of the rendered file into the host, from a mouse drag once a render is ready.
    virtual void dragResampledFile() {}
    // Press-and-hold audition note from the interface.
    virtual void setAudition(bool /*down*/) {}

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return seen().gate; }
    // An off modulator's page still draws its depth on the OUT rail, so the depth being set reads while it is off.
    float curveDepth(int index) const final;

    float reportedSource(int s) const { return seen().mod.source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return seen().mod.effective[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;

  private:
    // The engine's report is read through a non-const call (it may refresh); reading it changes nothing here.
    const Visuals& seen() const { return const_cast<Model&>(*this).visuals(); }
};

} // namespace tf::ui
