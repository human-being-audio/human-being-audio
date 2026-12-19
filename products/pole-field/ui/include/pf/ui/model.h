// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Everything the interface knows about the outside world. The plugin implements it over JUCE; the off-screen harness
// implements it with the real engine playing. It is the studio kit's model over
// Pole Field's tables (hba/kit/typed_model.h).
#pragma once

#include <hba/kit/typed_model.h>

#include "pf/cubes.h"
#include "pf/modulation.h"
#include "pf/modulators.h"
#include "pf/param_help.h"
#include "pf/params.h"
#include "pf/telemetry.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace pf::ui {

using PresetInfo = hba::kit::PresetInfo;

// What the editor reads once a frame: the engine's report, and the meters and input spectrum the plugin measures from
// the audio it passed (sample peaks with the shared ballistics; a Hann-windowed 4096-point FFT in dBFS, a full-scale
// sine reading 0 dB).
struct Visuals {
    static constexpr int kSpectrumBands = 160;
    static constexpr int kEnvHistoryPoints = 96;

    TelemetrySnapshot engine{};
    std::array<float, kSpectrumBands> inputSpectrumDb{}; // the input, before the filterbank
    std::array<float, kEnvHistoryPoints> envHistory{};   // the follower, newest last, one point a frame
    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float inPeakDbLeft = -100.0f;
    float inPeakDbRight = -100.0f;
    float gainReductionDb = 0.0f;
    int latencySamples = 0;
};

// What the studio kit reads of Pole Field beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = pf::Matrix;
    using Params = pf::Params;
    using Motion = pf::Motion;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static void engrave(const hba::kit::Engrave<ParamId>& engrave);
    static Params rest(const Params& set, const ModRoutes& routes, const ModSourceValues& sources);
};

class Model : public hba::kit::TypedModel<Model, Kit> {
  public:
    ~Model() override = default;

    virtual hba::dsp::Curve modCurve(int mod) const = 0;
    virtual void setModCurve(int mod, const hba::dsp::Curve& curve) = 0;

    // The Imprint Cube's four front corners (A..D), each imprinted from audio: a file (browsed or dropped), or the
    // last 32,768 samples of what came in (0.68 s at 48 kHz). Each is one undo step and switches the cube to the
    // Imprint Cube.
    virtual ImprintData imprint() const = 0;
    virtual std::string imprintSlotLabel(int slot) const = 0;
    virtual void browseImprintAudioSlot(int /*slot*/) {}
    // False when nothing has come in to imprint from.
    virtual bool captureLiveImprint(int /*slot*/) { return false; }
    virtual void clearImprintSlot(int slot) = 0;

    // What the engine and the plugin reported, read once a frame (refreshVisuals).
    virtual const Visuals& visuals() const = 0;
    // The rate the engine runs at (the filterbank runs at it times the oversampling), so a picture of a filter draws
    // the digital filter that plays.
    double sampleRate() const { return static_cast<double>(std::max(8000.0f, visuals().engine.sampleRate)); }
    int oversampling() const { return std::max(1, visuals().engine.oversampling); }

    // A library fingerprint for preset `index`: a key for its content, and a job (run on a worker thread) that
    // renders the preset through the engine and measures it. False when it cannot be measured.
    virtual bool presetPrint(int /*index*/, std::uint64_t& /*key*/,
                             std::function<std::array<float, 24>()>& /*job*/) const {
        return false;
    }

    bool sounding() const final { return visuals().engine.active; }
    // Changes whenever an Imprint corner is imprinted, replaced or cleared (each enabled corner's sections).
    std::uint64_t imprintKey() const;
    float wiredKey() const final;

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;

    float reportedSource(int s) const { return visuals().engine.source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return visuals().engine.played[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;
    // The modulators and the follower at rest, the MIDI sources where the engine holds them.
    ModSourceValues sourcesAtRest(const Params& set) const;
};

} // namespace pf::ui
