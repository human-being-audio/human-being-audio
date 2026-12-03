// SPDX-License-Identifier: AGPL-3.0-or-later
// Deterministic off-screen UI model for Bench snapshots, scripted UI tests, and headless verification.
#pragma once

#include "bn/preset.h"
#include "bn/ui/model.h"

#include <string>
#include <vector>

namespace bn::ui {

class FakeModel final : public Model {
  public:
    explicit FakeModel(double time = 0.65);

    bool loadFile(const std::string& path);
    void loadBank(const std::string& samplePresetPath);
    void note(bool on);
    void setParamLive(ParamId id, float real);
    int openGestures() const noexcept { return std::abs(openGestures_) + std::abs(matrixEdits_); }

    // Model overrides
    float get(ParamId id) const override { return params_[id]; }
    void begin(ParamId id) override;
    void beginJoined(ParamId id) override;
    void set(ParamId id, float real) override;
    void end(ParamId id) override;

    ModRoute modRoute(int slot) const override;
    void setModRoute(int slot, const ModRoute& route) override;
    void beginMatrixEdit() override { ++matrixEdits_; }
    void endMatrixEdit() override { --matrixEdits_; }
    Curve modCurve(int mod) const override;
    void setModCurve(int mod, const Curve& curve) override;
    void beginCurveEdit() override { pushUndo(); }

    MapCurve lutCurve() const override { return lutCurve_; }
    void setLutCurve(const MapCurve& curve) override;
    void beginLutEdit() override { pushUndo(); }
    std::uint64_t lutRevision() const override { return lutRevision_; }

    const Visuals& visuals() override { return visuals_; }
    void refreshVisuals() override {
        time_ += 1.0 / 60.0;
        compute();
    }

    std::string macroName(int k) const override;
    void setMacroName(int k, const std::string& name) override;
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

    std::string presetName() const override { return presetName_; }
    std::vector<PresetInfo> presets() const override;
    bool presetPrint(int index, std::uint64_t& key, std::function<std::array<float, 24>()>& job) const override;
    void loadPreset(int index) override;
    void stepPreset(int delta) override;
    void savePreset() override {}

    bool isSlotB() const override { return activeSlot_ == 1; }
    void toggleAB() override;
    void copyAB() override;
    bool canUndo() const override { return !undoStack_.empty(); }
    bool canRedo() const override { return !redoStack_.empty(); }
    void undo() override;
    void redo() override;

    ExportState exportState() const override { return exportState_; }
    void bounceExport() override { exportState_ = ExportState::ready; }
    void dragExportedFile() override {}

  private:
    struct Snapshot {
        Params params;
        ModRoutes routes;
        ModCurves curves;
        MapCurve lutCurve;
        MacroNames macroNames;
        std::string name;
    };

    void pushUndo();
    void compute();

    double time_ = 0.65;
    bool sounding_ = true;
    int openGestures_ = 0;
    int matrixEdits_ = 0;
    Params params_ = Params::defaults();
    ModRoutes routes_ = defaultRoutes();
    ModCurves curves_ = defaultModCurves();
    MapCurve lutCurve_ = defaultLutCurve();
    std::uint64_t lutRevision_ = 1;
    MacroNames macroNames_ = defaultMacroNames();
    std::vector<std::string> favourites_;
    hba::kit::ShapeLibrary shapes_;
    std::string presetName_{"STN Surgical Sculpt"};

    int activeSlot_ = 0;
    Snapshot otherSlot_{Params::defaults(), defaultRoutes(),     defaultModCurves(),
                        defaultLutCurve(),  defaultMacroNames(), "Init"};
    std::vector<Snapshot> undoStack_;
    std::vector<Snapshot> redoStack_;

    std::vector<Preset> bank_;
    int currentPreset_ = -1;
    ExportState exportState_ = ExportState::ready;

    Visuals visuals_{};
};

} // namespace bn::ui
