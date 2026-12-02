// SPDX-License-Identifier: AGPL-3.0-or-later
// A model with Prism Vein's real engine behind it, for the off-screen harness and the UI tests: every frame plays a
// frame of audio through the engine (the built-in demo loop while `note on`, silence otherwise; 172 BPM, the
// transport running), so the pictures show what it plays. It counts host gestures (and open matrix edits), so a
// script can check none is left open.
#pragma once

#include "pv/engine.h"
#include "pv/preset.h"
#include "pv/ui/model.h"

#include <memory>
#include <string>
#include <vector>

namespace pv::ui {

class FakeModel final : public Model {
  public:
    FakeModel();

    float get(ParamId id) const override { return params_.real(id); }
    void begin(ParamId id) override {
        auto& n = open_[static_cast<std::size_t>(id)];
        faults_ += n > 0 ? 1 : 0;
        ++n;
    }
    void set(ParamId id, float real) override { params_.set(id, real); }
    void end(ParamId id) override {
        auto& n = open_[static_cast<std::size_t>(id)];
        faults_ += n <= 0 ? 1 : 0;
        n = n > 0 ? n - 1 : 0;
    }

    ModRoute modRoute(int slot) const override { return routes_[static_cast<std::size_t>(slot)]; }
    void setModRoute(int slot, const ModRoute& route) override { routes_[static_cast<std::size_t>(slot)] = route; }
    hba::dsp::Curve modCurve(int mod) const override { return curves_[static_cast<std::size_t>(mod)]; }
    void setModCurve(int mod, const hba::dsp::Curve& curve) override { curves_[static_cast<std::size_t>(mod)] = curve; }
    std::string macroName(int k) const override { return names_[static_cast<std::size_t>(k)]; }
    void setMacroName(int k, const std::string& name) override { names_[static_cast<std::size_t>(k)] = name; }
    Chords chords() const override { return chords_; }
    void setChord(int slot, const Chord& chord) override { chords_[static_cast<std::size_t>(slot)] = sanitised(chord); }

    const TelemetrySnapshot& visuals() const override { return visuals_; }
    void refreshVisuals() override; // a frame of audio through the engine

    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    std::string presetName() const override { return name_; }
    std::vector<PresetEntry> presets() const override;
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
    void beginCurveEdit() override {}

    // Harness controls.
    bool loadFile(const std::string& path);
    void loadBank(const std::string& presetPath); // every preset in the same folder
    // Plays the demo loop through it (and, with `chord`, holds a MIDI chord: F A C E).
    void play(bool on, bool chord = false);
    void setParamLive(ParamId id, float real) { set(id, real); }
    void beginMatrixEdit() override { ++matrixEdits_; }
    void endMatrixEdit() override { --matrixEdits_; }
    int openGestures() const {
        int n = std::abs(matrixEdits_) + faults_;
        for (int o : open_)
            n += o;
        return n;
    }

  private:
    void load(const PresetData& preset);

    std::unique_ptr<Engine> engine_;
    Params params_ = Params::defaults();
    ModRoutes routes_ = defaultRoutes();
    ModCurves curves_ = defaultModCurves();
    MacroNames names_ = defaultMacroNames();
    Chords chords_ = defaultChords();
    std::vector<std::string> favourites_;
    hba::kit::ShapeLibrary shapes_;
    std::vector<PresetData> bank_;
    std::string name_ = "Init";
    TelemetrySnapshot visuals_{};
    std::vector<float> silence_, left_, right_;
    double ppq_ = 0.0;
    bool playing_ = false, chord_ = false;
    std::array<int, kParamCount> open_{};
    int faults_ = 0, matrixEdits_ = 0;
};

} // namespace pv::ui
