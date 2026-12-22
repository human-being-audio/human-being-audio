// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A model with Kick Stencil's real engine behind it, for the off-screen harness and the UI tests: the pictures show
// what it plays, and a bass on its sidechain (a 49 Hz tone, as a demo) gives Sub-Link something to measure. It
// counts host gestures per parameter (a second begin on an open one, or an end on a closed one, is a fault) and
// open matrix edits, so a script can check none is left open. It starts, as the plugin does, from the default
// routes (Velocity on Force, Beater tone and Noise tone).
#pragma once

#include "dt/engine.h"
#include "dt/hit_render.h"
#include "dt/preset.h"
#include "dt/ui/model.h"

#include <hba/kit/snapshot_gestures.h>

#include <array>
#include <string>
#include <vector>

namespace dt::ui {

class FakeModel final : public hba::kit::SnapshotGestures<Model> {
  public:
    FakeModel();

    float get(ParamId id) const override { return params_[id]; }
    void set(ParamId id, float real) override;

    ModRoute modRoute(int slot) const override { return patch_.routes[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& route) override {
        patch_.routes[static_cast<std::size_t>(slot)] = route;
    }
    hba::dsp::Curve modCurve(int index) const override { return patch_.curves[static_cast<std::size_t>(index)]; }
    void setModCurve(int index, const hba::dsp::Curve& curve) override {
        patch_.curves[static_cast<std::size_t>(index)] = curve;
    }

    std::string macroName(int k) const override { return names_[static_cast<std::size_t>(k)]; }
    void setMacroName(int k, const std::string& name) override { names_[static_cast<std::size_t>(k)] = name; }
    std::vector<std::string> favourites() const override { return favourites_; }
    bool setFavourites(const std::vector<std::string>& keys) override {
        favourites_ = keys;
        return true;
    }
    std::vector<hba::kit::Shape> userShapes() const override { return shapes_; }
    bool setUserShapes(const std::vector<hba::kit::Shape>& shapes) override {
        shapes_ = shapes;
        return true;
    }

    const TelemetrySnapshot& visuals() const override { return visuals_; }
    void refreshVisuals() override; // a frame of audio through the engine, and the hit rendered when it changed
    std::shared_ptr<const HitPicture> hitPicture() const override { return picture_; }

    hba::dsp::EnvelopeCurve pitchCurve() const override { return patch_.pitchCurve; }
    hba::dsp::EnvelopeCurve ampCurve() const override { return patch_.ampCurve; }
    void setPitchCurve(const hba::dsp::EnvelopeCurve& curve) override { patch_.pitchCurve = curve; }
    void setAmpCurve(const hba::dsp::EnvelopeCurve& curve) override { patch_.ampCurve = curve; }
    ComposePattern pattern() const override { return patch_.pattern; }
    void setPattern(const ComposePattern& pattern) override { patch_.pattern = pattern; }

    void triggerAudition(int slot, float velocity) override;
    std::string clickSampleName() const override { return clickName_; }
    bool hasClickSample() const override { return !clickName_.empty(); }
    void browseClickSample() override { clickName_ = "demo-click.wav"; }
    void clearClickSample() override { clickName_.clear(); }
    void matchSubLinkPhase() override;

    ExportState exportState(ExportKind kind) const override {
        return exported_[static_cast<std::size_t>(kind)] ? ExportState::ready : ExportState::idle;
    }
    void startExport(ExportKind kind) override { exported_[static_cast<std::size_t>(kind)] = true; }

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;

    std::string presetName() const override { return name_; }
    std::vector<PresetInfo> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {}

    // Harness controls.
    bool loadFile(const std::string& path);
    void loadBank(const std::string& presetPath); // every preset in the same folder
    void strike() { triggerAudition(-1, kFullVelocity); }
    void setParamLive(ParamId id, float real) { set(id, real); }
    void beginPatternEdit() override { gesture(patternOpen_, true); }
    void endPatternEdit() override { gesture(patternOpen_, false); }
    void beginEnvelopeEdit() override { gesture(envelopeOpen_, true); }
    void endEnvelopeEdit() override { gesture(envelopeOpen_, false); }
    int openGestures() const { return SnapshotGestures::openGestures() + patternOpen_ + envelopeOpen_; }

  private:
    void load(const Preset& preset);

    Engine engine_;
    Params params_ = Params::defaults();
    Patch patch_{};
    MacroNames names_ = defaultMacroNames();
    std::vector<std::string> favourites_;
    std::vector<hba::kit::Shape> shapes_;
    std::vector<Preset> bank_;
    std::string name_ = "Kick Stencil Neuro 52Hz", clickName_;
    TelemetrySnapshot visuals_{};
    std::shared_ptr<const HitPicture> picture_;
    std::vector<float> left_, right_, scLeft_, scRight_;
    double bassPhase_ = 0.0;
    std::array<bool, 2> exported_{};
    bool patternOpen_ = false, envelopeOpen_ = false;
    int renderStep_ = -1;
};

} // namespace dt::ui
