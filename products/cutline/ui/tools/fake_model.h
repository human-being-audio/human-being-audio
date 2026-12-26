// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The off-screen harness's model: the real engine playing inside it, one frame of audio (1/60 s at 48 kHz) per
// refresh, with a transport that a script starts and stops ("note on" / "note off"). Undo, A/B, presets from a
// folder, the factory library from patterns/ and fills/, and a count of open gestures.
#pragma once

#include "cl/engine.h"
#include "cl/preset.h"
#include "cl/render.h"
#include "cl/ui/model.h"

#include <hba/core/midi_learn.h>
#include <hba/kit/snapshot_gestures.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace cl::ui {

class FakeModel final : public hba::kit::SnapshotGestures<Model> {
  public:
    FakeModel();
    ~FakeModel() override;

    float get(ParamId id) const override { return params_[id]; }
    void begin(ParamId id) override;
    void set(ParamId id, float real) override;
    void end(ParamId id) override;

    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void beginMatrixEdit() override;
    void endMatrixEdit() override;
    Curve motionCurve(int motion) const override;
    void setMotionCurve(int motion, const Curve& curve) override;
    void endCurveEdit() override;
    MacroNames macroNames() const override { return names_; }
    void setMacroNames(const MacroNames& names) override;

    const Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override;

    const GrooveState& groove() const override { return groove_; }
    void setGrooveBank(const GrooveBank& bank) override;
    void beginGrooveEdit() override;
    void endGrooveEdit() override;
    bool grooveEditOpen() const override { return inGrooveEdit_; }
    const std::vector<LibraryPattern>& patternLibrary() const override { return patterns_; }
    const std::vector<LibraryFill>& fillLibrary() const override { return fills_; }

    void strikeLane(int lane, float velocity) override;
    // The harness draws its kits from a fixed sequence, so its screenshots repeat.
    std::uint32_t nextKitSeed() override { return ++kitSeeds_; }
    ExportState exportState(ExportKind kind) const override;
    void renderExport(ExportKind kind) override;
    void dragExport(ExportKind /*kind*/) override {}

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    std::string presetName() const override { return preset_.name; }
    std::vector<hba::kit::PresetInfo> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {}
    std::vector<std::string> favourites() const override { return favourites_; }
    bool setFavourites(const std::vector<std::string>& keys) override {
        favourites_ = keys;
        return true;
    }

    bool canUndo() const override { return undoAt_ > 0; }
    bool canRedo() const override { return undoAt_ + 1 < static_cast<int>(history_.size()); }
    void undo() override;
    void redo() override;
    bool isSlotB() const override { return slotB_; }
    void toggleAB() override;
    void copyAB() override;

    // MIDI learn as the processor keeps it (the sustain pedal held back), so a script can learn a controller and play
    // it.
    hba::core::MidiLearn* midiLearn() const override { return &learn_; }

    // Starts or stops the transport (from bar 1), as the script's "note on" and "note off" do.
    void note(bool on);
    // Loads a preset file, and the bank of presets in its folder (for the library).
    bool loadFile(const std::string& path);
    // Holds notes on the MIDI input (the MIDI Slicer's chord), as a keyboard would.
    void holdNotes(const std::vector<int>& notes);
    // Sets a parameter as automation would (no gesture, no undo step).
    void setParamLive(ParamId id, float value);
    // Open gestures: parameters begun and not ended, a matrix edit or a grid press not closed.
    int openGestures() const { return SnapshotGestures::openGestures() + inGrooveEdit_; }
    int undoSteps() const { return static_cast<int>(history_.size()) - 1; }

  private:
    struct Snapshot {
        Params params;
        ModRoutes routes{};
        MacroNames names{};
        MotionCurves curves = defaultMotionCurves();
        GrooveBank bank{};
        std::string name;
        bool operator==(const Snapshot&) const = default;
    };
    Snapshot capture() const;
    void apply(const Snapshot& s);
    // Takes an undo step if the state differs from the last one, dropping anything after it.
    void commit();
    void publish();

    Params params_;
    ModRoutes routes_{};
    MacroNames names_{};
    MotionCurves curves_ = defaultMotionCurves();
    GrooveState groove_{};
    Preset preset_;
    std::vector<std::string> presetFiles_;
    int presetIndex_ = -1;
    std::vector<std::string> favourites_;
    std::vector<LibraryPattern> patterns_;
    std::vector<LibraryFill> fills_;

    std::unique_ptr<Engine> engine_;
    double ppq_ = 0.0;
    bool playing_ = false;
    std::uint32_t seq_ = 0;
    Visuals visuals_;
    std::array<int, kDrumLaneCount> strikes_{};
    std::uint32_t kitSeeds_ = 0;
    std::array<ExportState, 2> exports_{ExportState::idle, ExportState::idle};
    mutable std::optional<RenderRequest> exportAsked_; // what exportEmpty_ was worked out for
    mutable std::array<bool, 2> exportEmpty_{};

    std::vector<Snapshot> history_;
    int undoAt_ = 0;
    bool slotB_ = false;
    Snapshot other_;
    bool inGrooveEdit_ = false;
    // As the plug-in's processor builds it (hba/host/midi_learn.h): every parameter by key, the ones the host does not
    // automate refused.
    mutable hba::core::MidiLearn learn_{[] {
                                            std::vector<std::string> keys;
                                            for (const auto& s : kParams)
                                                keys.emplace_back(s.key);
                                            return keys;
                                        }(),
                                        {hba::core::kSustainCc},
                                        [] {
                                            std::vector<hba::core::MidiLearn::Refused> refused;
                                            for (const auto& s : kParams)
                                                if (!s.automatable)
                                                    refused.push_back({std::string(s.key), hba::core::kNotAutomated});
                                            return refused;
                                        }()};
};

} // namespace cl::ui
