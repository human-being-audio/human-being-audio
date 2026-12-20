// SPDX-License-Identifier: GPL-3.0-or-later
// The off-screen harness's model: the real plug-in (its processor and its PluginModel) with a break playing through it.
// Every frame it plays a frame's worth of audio (48 kHz, 800 samples) of the showcase's amen break through the
// processor with the host's transport running (172 BPM), then reads the telemetry, so every picture shows what the
// plug-in plays. It forwards Livecut's model to the plug-in's and counts host gestures (and open matrix edits), so a
// script can check none is left open.
#pragma once

#include "PluginModel.h"
#include "PluginProcessor.h"

#include <hba/kit/snapshot_gestures.h>

#include <juce_events/juce_events.h>

#include <memory>
#include <string>
#include <vector>

namespace lc::ui {

class Harness final : public hba::kit::SnapshotGestures<Model> {
  public:
    Harness();
    ~Harness() override;

    // Loads a preset file into the plug-in (its parameters, routes, curves and macro names).
    bool loadFile(const std::string& path);
    // The transport: running (the default) or stopped.
    void setPlaying(bool playing) { playing_ = playing; }
    // Plays `frames` frames of audio without drawing.
    void play(int frames);
    int openGestures() const { return SnapshotGestures::openGestures() + cutHeld_; }
    void setParamLive(ParamId id, float real);

    float get(ParamId id) const override { return inner_->get(id); }
    void begin(ParamId id) override;
    void beginNudge(ParamId id) override;
    void beginJoined(ParamId id) override;
    void set(ParamId id, float real) override { inner_->set(id, real); }
    void end(ParamId id) override;
    ModRoute modRoute(int slot) const override { return inner_->modRoute(slot); }
    void setModRoute(int slot, const ModRoute& route) override { inner_->setModRoute(slot, route); }
    void beginMatrixEdit() override {
        SnapshotGestures::beginMatrixEdit();
        inner_->beginMatrixEdit();
    }
    void endMatrixEdit() override {
        SnapshotGestures::endMatrixEdit();
        inner_->endMatrixEdit();
    }
    hba::dsp::Curve modCurve(int mod) const override { return inner_->modCurve(mod); }
    void setModCurve(int mod, const hba::dsp::Curve& curve) override { inner_->setModCurve(mod, curve); }
    void beginCurveEdit() override { inner_->beginCurveEdit(); }
    void endCurveEdit() override { inner_->endCurveEdit(); }
    std::string macroName(int k) const override { return inner_->macroName(k); }
    void setMacroName(int k, const std::string& name) override { inner_->setMacroName(k, name); }
    const Telemetry& visuals() const override { return inner_->visuals(); }
    void refreshVisuals() override;
    void setPad(int pad) override {
        inner_->setPad(pad);
        cutHeld_ = pad >= 0;
    }
    void setCutHeld(bool held) override {
        cutHeld_ = held;
        inner_->setCutHeld(held);
    }
    void reseed() override { inner_->reseed(); }
    bool canStepSeed(int delta) const override { return inner_->canStepSeed(delta); }
    void stepSeed(int delta) override { inner_->stepSeed(delta); }
    bool phraseKept() const override { return inner_->phraseKept(); }
    void dragKeptPhrase() override {}
    std::uint64_t barHistoryRevision() const override { return inner_->barHistoryRevision(); }
    bool hasAnyBar() const override { return inner_->hasAnyBar(); }
    lc::BarHistoryView barHistory() const override { return inner_->barHistory(); }
    void togglePinBar(std::uint64_t serial) override { inner_->togglePinBar(serial); }
    void unpinBar(std::uint64_t pinId) override { inner_->unpinBar(pinId); }
    void auditionBar(std::uint64_t id, bool isPin) override { inner_->auditionBar(id, isPin); }
    void stopAudition() override { inner_->stopAudition(); }
    void dragBarRange(std::uint64_t, std::uint64_t) override {}
    void dragPinnedBar(std::uint64_t) override {}
    void dragRecentBars(int) override {}
    float mutateAmount() const override { return inner_->mutateAmount(); }
    void setMutateAmount(float amount) override { inner_->setMutateAmount(amount); }
    std::optional<hba::core::Level> mutateLevel(std::span<const float> values) const override {
        return inner_->mutateLevel(values);
    }
    bool presetPrint(int, std::uint64_t&, std::function<std::array<float, 24>()>&) const override { return false; }
    std::string presetName() const override { return inner_->presetName(); }
    std::vector<PresetEntry> presets() const override { return inner_->presets(); }
    void loadPreset(int index) override { inner_->loadPreset(index); }
    void stepPreset(int delta) override { inner_->stepPreset(delta); }
    void savePreset() override {}
    std::vector<std::string> favourites() const override { return favourites_; }
    bool setFavourites(const std::vector<std::string>& keys) override {
        favourites_ = keys;
        return true;
    }
    std::vector<hba::kit::Shape> userShapes() const override { return shapes_.shapes; }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override {
        shapes_.shapes = shapes;
        return true;
    }
    hba::kit::ShapeLibrary shapeLibrary() const override { return shapes_; }
    bool setShapeLibrary(const hba::kit::ShapeLibrary& library) override {
        shapes_ = library;
        return true;
    }
    bool canUndo() const override { return inner_->canUndo(); }
    bool canRedo() const override { return inner_->canRedo(); }
    void undo() override { inner_->undo(); }
    void redo() override { inner_->redo(); }
    bool isSlotB() const override { return inner_->isSlotB(); }
    void toggleAB() override { inner_->toggleAB(); }
    void copyAB() override { inner_->copyAB(); }

  private:
    struct Head;
    juce::ScopedJuceInitialiser_GUI juce_;
    std::unique_ptr<Head> head_;
    std::unique_ptr<LivecutAudioProcessor> processor_;
    std::unique_ptr<livecut::PluginModel> inner_;
    std::vector<float> left_, right_;
    std::size_t at_ = 0; // where in the break the next frame reads
    double ppq_ = 0.0;   // the host's position at the next frame
    bool playing_ = true;
    bool cutHeld_ = false; // a Cut the editor holds counts as open until it lets go
    std::vector<std::string> favourites_;
    hba::kit::ShapeLibrary shapes_;
};

} // namespace lc::ui
