// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Subprint 2.0 UI model interface extending hba::kit::Model with Strata & live visuals.
#pragma once

#include "ln/engine.h"
#include "ln/modulation.h"
#include "ln/modulators.h"
#include "ln/param_help.h"
#include "ln/params.h"

#include <hba/kit/typed_model.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ln::ui {

struct Visuals {
    static constexpr int kScopePoints = TelemetrySnapshot::kScopePoints;
    static constexpr int kGonioPoints = 256;
    static constexpr int kSpectrumBands = 160;

    std::array<float, kScopePoints> scope{};
    std::array<float, kGonioPoints> gonioLeft{};
    std::array<float, kGonioPoints> gonioRight{};
    std::array<float, kSpectrumBands> spectrumDb{};
    std::array<float, 7> voicePhases{};
    float correlation = 0.0f;

    float peakDbLeft = -100.0f;
    float peakDbRight = -100.0f;
    float rms = 0.0f;
    float subPeak = 0.0f;
    float gainReductionDb = 0.0f;

    int note = -1;
    float hz = 43.6535f;
    bool gate = false;
    bool padActive = false;

    double bpm = 172.0;
    double sampleRate = 48000.0;
    int oversampling = 4;

    bool hasPrint = false;
    int generation = 0;
    int printRootMidi = 29;
    float loopStartNorm = 0.0f;
    float loopEndNorm = 1.0f;
    float playheadNorm = 0.0f;
    int activeGrainCount = 0;
    std::array<TelemetrySnapshot::GrainVisual, TelemetrySnapshot::kMaxVisualGrains> grains{};

    ModulationState mod{};
};

enum class PrintState { idle, printing, ready, failed };

// One generation of the Strata's prints, as its tile shows it.
struct PrintTile {
    int generation = 2;
    std::string label;
    std::array<float, PrintBuffer::kWaveformPoints> peaks{};
    double samples = 0.0, sampleRate = 48000.0;
    bool opens = false;     // it keeps the recipe it was made from; an import does not
    bool rendering = false; // its wave is still that of the print it replaces
};
enum class ResampleState { idle, rendering, ready, failed };

using PresetInfo = hba::kit::PresetInfo;

// What the studio kit reads of Subprint beyond its tables (hba/kit/typed_model.h).
struct Kit {
    using Matrix = ln::ModMatrix;
    using Params = ln::Params;
    using Motion = ln::Motion;
    static constexpr auto& help = kParamHelp;
    static constexpr int macros = kMacroCount;
    static constexpr std::array<std::string_view, kModSourceCount> tags{
        "Off",   "Mod 1", "Mod 2", "Mod 3", "Mod 4", "Mod 5", "Mod 6", "Vel", "Note", "Wheel", "Press",
        "Slide", "Rand",  "M1",    "M2",    "M3",    "M4",    "M5",    "M6",  "M7",   "M8"};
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

    virtual PrintState printState() const { return PrintState::idle; }
    bool canResample() const {
        const auto state = printState();
        return state == PrintState::idle || state == PrintState::ready;
    }
    virtual std::uint64_t printRevision() const { return 0; }
    // The print the Strata's controls read: the last one, or the one below a stacked print while that one is open.
    virtual std::string printLabel() const { return "GEN 1 LIVE"; }
    virtual std::array<float, PrintBuffer::kWaveformPoints> printPeaks() const { return {}; }
    virtual bool canStepBackPrint() const { return false; }
    virtual bool hasClearablePrint() const { return printState() == PrintState::ready; }
    virtual void triggerPrint(bool /*stackGeneration*/) {}
    virtual void stepBackPrint() {}
    virtual void clearPrint() {}
    virtual void loadAudioFile() {}

    // Every generation, the first print's tile first. While one is open the controls are its own: they show and change
    // the sound it was made from, and it and every print over it are made again as the live sound plays on.
    virtual const std::vector<PrintTile>& prints() const;
    virtual int openPrint() const { return 0; } // 0: the live sound
    virtual void setOpenPrint(int /*generation*/) {}
    virtual bool printSolo() const { return false; }
    virtual void setPrintSolo(bool /*on*/) {}
    virtual bool canStackPrint() const { return true; }

    // What the Strata's controls read of `prints`: nothing, for the first print, open.
    const PrintTile* printRead() const;

    virtual ResampleState resampleState() const { return ResampleState::idle; }
    // Bounces the note last played. A file that is ready stays on offer through other notes: this makes the next one.
    virtual void resample() {}
    virtual int resampleNote() const { return -1; } // the MIDI note the file on offer sounds
    virtual void dragResampledFile() {}
    virtual void setAudition(bool /*down*/) {}

    std::string_view destGroup(int param) const final;
    std::vector<std::string> destGroupOrder() const final;
    bool sounding() const final { return seen().gate; }

    float reportedSource(int s) const { return seen().mod.source[static_cast<std::size_t>(s)]; }
    float reportedPlayed(ParamId id) const { return seen().mod.effective[static_cast<std::size_t>(id)]; }
    hba::kit::LaneReport reportedLane(int m) const;

  protected:
    // The visuals of an open print at rest: the controls where it is set, over the part of the print below it plays.
    void showOpenPrint(Visuals& visuals, const PrintRecipe& recipe, int root) const;

  private:
    // The engine's report is read through a non-const call (it may refresh); reading it changes nothing here.
    const Visuals& seen() const { return const_cast<Model&>(*this).visuals(); }
};

} // namespace ln::ui
