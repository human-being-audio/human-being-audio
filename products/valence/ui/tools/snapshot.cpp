// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vl/engine.h"
#include "vl/preset.h"
#include "vl/ui/editor.h"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {
class SnapshotModel final : public vl::ui::Model {
  public:
    SnapshotModel() {
        // Synthesize a live chord snapshot so the oscilloscope & meters look alive
        vl::Engine eng;
        eng.prepare(48000.0, 256, 2);
        eng.noteOn(48, 0.9f);
        eng.noteOn(55, 0.85f);
        eng.noteOn(62, 0.85f);
        eng.noteOn(63, 0.85f);
        std::vector<float> l(256, 0.0f), r(256, 0.0f);
        vl::Transport tr{};
        for (int i = 0; i < 14; ++i)
            eng.process(params_, tr, l.data(), r.data(), 256);
        vis_ = eng.telemetry();
    }

    void loadPresetFile(const std::string& path) {
        std::ifstream f(path);
        std::ostringstream ss;
        ss << f.rdbuf();
        if (auto p = vl::parsePreset(ss.str())) {
            params_ = p->params;
            curves_ = p->curves;
            name_ = p->name;
            vl::Engine eng;
            eng.prepare(48000.0, 256, 2);
            eng.setCustomLfoCurves(curves_);
            eng.noteOn(48, 0.9f);
            eng.noteOn(55, 0.85f);
            eng.noteOn(62, 0.85f);
            eng.noteOn(63, 0.85f);
            std::vector<float> l(256, 0.0f), r(256, 0.0f);
            vl::Transport tr{};
            for (int i = 0; i < 18; ++i)
                eng.process(params_, tr, l.data(), r.data(), 256);
            vis_ = eng.telemetry();
        }
    }

    float get(vl::ParamId id) const override { return params_[id]; }
    void begin(vl::ParamId) override {}
    void set(vl::ParamId id, float real) override { params_[id] = vl::clampToRange(vl::spec(id), real); }
    void end(vl::ParamId) override {}
    const vl::TelemetrySnapshot& visuals() override { return vis_; }
    std::string presetName() const override { return name_; }
    std::vector<vl::ui::PresetInfo> presets() const override { return {{name_, "Leads"}}; }
    void loadPreset(int) override {}
    void stepPreset(int) override {}
    void savePreset() override {}

    hba::dsp::Curve customLfoCurve(int lane) const override {
        return curves_[static_cast<std::size_t>(std::clamp(lane, 0, vl::kLfoLaneCount - 1))];
    }

  private:
    vl::Params params_{};
    vl::LfoCurves curves_ = vl::defaultLfoCurves();
    vl::TelemetrySnapshot vis_{};
    std::string name_ = "HyperSaw Cathedral";
};
} // namespace

int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "valence-snapshot.png";
    SnapshotModel model;
    if (argc > 2)
        model.loadPresetFile(argv[2]);
    vl::ui::Editor editor(model, [] {});
    editor.renderToPng(out, vl::ui::kDefaultWidth, vl::ui::kDefaultHeight);
    std::cout << "Saved " << out << "\n";
    return 0;
}
