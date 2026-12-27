// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "PluginProcessor.h"
#include "ln/renamed.h"
#include "ln/ui/model.h"

#include <hba/host/studio_plugin_model.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <memory>

namespace ln {

class PluginModel final : public hba::host::StudioPluginModel<ui::Model, PluginProcessor, ParamId> {
  public:
    explicit PluginModel(PluginProcessor& processor);
    ~PluginModel() override;

    void refreshVisuals() override;
    const ui::Visuals& visuals() override { return visuals_; }

    // While a print is open these are its own: a control shows and changes the sound the print was made from, and the
    // host, its automation and MIDI learn keep moving the live one. What a print does not hold stays the live sound's.
    float get(ParamId id) const override;
    void set(ParamId id, float real) override;
    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;
    Curve modCurve(int mod) const override;
    void setModCurve(int mod, const Curve& curve) override;
    bool inPlay(int id) const override;

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    ui::PrintState printState() const override { return processor_.printStore.state(); }
    std::uint64_t printRevision() const override { return processor_.printStore.revision(); }
    std::string printLabel() const override;
    std::array<float, PrintBuffer::kWaveformPoints> printPeaks() const override;
    bool canStepBackPrint() const override { return processor_.printStore.canStepBack(); }
    bool hasClearablePrint() const override { return processor_.printStore.hasClearablePrint(); }
    void triggerPrint(bool stackGeneration) override;
    void stepBackPrint() override;
    void clearPrint() override;
    void loadAudioFile() override;
    bool loadAudioFile(const juce::File& file);
    const std::vector<ui::PrintTile>& prints() const override { return shown().tiles; }
    int openPrint() const override { return shown().open; }
    void setOpenPrint(int generation) override;
    bool printSolo() const override { return shown().solo; }
    void setPrintSolo(bool on) override;
    bool canStackPrint() const override { return processor_.printStore.canStack(); }

    ui::ResampleState resampleState() const override { return processor_.resampler.state(); }
    void resample() override;
    int resampleNote() const override { return processor_.resampler.note(); }
    void dragResampledFile() override;
    // A sound that differs from the resample's makes the file stale only once it has held for this long: automation
    // moves it every frame, faster than a bounce renders.
    static constexpr double kExportSettleMs = 150.0;
    void setAudition(bool down) override { processor_.setAudition(down); }

    // A variation is measured as a held note plays.
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override;
    // A bar of the held F1 the library's prints play, at 2x at `params` with the matrix, curves and print as they are:
    // what mutateLevel measures.
    hba::core::Level noteLevel(const Params& params) const;

  private:
    // The prints as the editor shows them, read from the store when it has changed.
    struct Shown {
        std::vector<ui::PrintTile> tiles;
        PrintStore::Recipe recipe; // the open print's
        int open = 0;
        bool solo = false;
        PrintHandle playing;
        std::optional<std::uint64_t> revision;
    };
    const Shown& shown() const;
    PrintKind openKind() const;
    // The bounce as it would be made now.
    ExportRequest exportRequest() const;
    // Invalidates the resample once what is set has moved away from what it rendered and held still (above).
    void keepResampleCurrent();
    void edit(const PrintRecipe& recipe);
    // An open print plays its recipe's own depths: the host's Route Depths hold the live sound's.
    hba::core::DepthControls* depthControls() const override {
        return shown().recipe ? nullptr : StudioPluginModel::depthControls();
    }
    bool movesHost(ParamId id) const override { return !shown().recipe || !printHolds(id); }

    // The print is part of the sound Undo and A/B take back.
    Snapshot captureSnapshot() const override;
    void applySnapshot(const Snapshot& snapshot) override;
    // A finished resample no longer plays what is set.
    void restored() override { processor_.resampler.invalidate(); }

    ui::Visuals visuals_{};
    mutable Shown shown_;
    juce::int64 lastUpdateTicks_ = 0;
    ExportRequest resampleSeen_;
    double resampleSeenAt_ = 0.0;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};

} // namespace ln
