// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// A model with Pole Field's real engine behind it, for the off-screen harness and the UI tests: while it plays,
// every frame passes a frame of the test material (hba/core/test_signals.h: a bass line and drums at 172 BPM, a MIDI
// note held) through the engine, so the pictures show what it plays; stopped, it passes silence. It counts host
// gestures (and open matrix edits), so a script can check none is left open.
#pragma once

#include "pf/engine.h"
#include "pf/preset.h"
#include "pf/ui/model.h"

#include <hba/kit/snapshot_gestures.h>
#include <hba/kit/snapshot_spectrum.h>

#include <array>
#include <memory>
#include <string>
#include <vector>

namespace pf::ui {

class FakeModel final : public hba::kit::SnapshotGestures<Model> {
  public:
    FakeModel();

    float get(ParamId id) const override { return params_[id]; }
    void set(ParamId id, float real) override { params_.set(id, real); }

    ModRoute modRoute(int slot) const override { return routes_[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& route) override { routes_[static_cast<std::size_t>(slot)] = route; }
    hba::dsp::Curve modCurve(int mod) const override { return curves_[static_cast<std::size_t>(mod)]; }
    void setModCurve(int mod, const hba::dsp::Curve& curve) override { curves_[static_cast<std::size_t>(mod)] = curve; }
    std::string macroName(int k) const override { return names_[static_cast<std::size_t>(k)]; }
    void setMacroName(int k, const std::string& name) override { names_[static_cast<std::size_t>(k)] = name; }

    ImprintData imprint() const override { return imprint_; }
    std::string imprintSlotLabel(int slot) const override {
        return imprint_.slotEnabled(slot) ? labels_[static_cast<std::size_t>(slot)] : std::string();
    }
    bool captureLiveImprint(int slot) override;
    void clearImprintSlot(int slot) override { imprint_.clearSlot(slot); }

    const Visuals& visuals() const override { return visuals_; }
    void refreshVisuals() override; // a frame of audio through the engine

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    std::string presetName() const override { return name_; }
    std::vector<PresetInfo> presets() const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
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

    // Harness controls.
    bool loadFile(const std::string& path);
    void loadBank(const std::string& presetPath); // every preset in the same folder
    void play(bool on);
    void setParamLive(ParamId id, float real) { set(id, real); }
    void prepare(int oversampling); // as a host prepares the plug-in at another Quality

  private:
    void load(const Preset& preset);

    std::unique_ptr<Engine> engine_;
    hba::kit::SnapshotSpectrum<static_cast<std::size_t>(Visuals::kSpectrumBands)> spectrum_;
    Params params_ = Params::defaults();
    ModRoutes routes_ = defaultRoutes();
    ModCurves curves_ = defaultModCurves();
    MacroNames names_ = defaultMacroNames();
    ImprintData imprint_{};
    std::array<std::string, kNumImprintSlots> labels_{};
    std::vector<std::string> favourites_;
    hba::kit::ShapeLibrary shapes_;
    std::vector<Preset> bank_;
    std::string name_ = "Init";
    Visuals visuals_{};
    std::vector<float> material_, left_, right_, recent_;
    std::size_t cursor_ = 0;
    double ppq_ = 0.0;
    bool playing_ = false;
    int renderStep_ = -1;
};

} // namespace pf::ui
