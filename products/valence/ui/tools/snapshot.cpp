// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vl/engine.h"
#include "vl/preset.h"
#include "vl/ui/editor.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <vector>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {
class SnapshotModel final : public vl::ui::Model {
  public:
    SnapshotModel() { render(); }

    void loadPresetFile(const std::string& path) {
        std::ifstream f(path);
        std::ostringstream ss;
        ss << f.rdbuf();
        if (auto p = vl::parsePreset(ss.str())) {
            params_ = p->params;
            curves_ = p->curves;
            name_ = p->name;
            render();
        }
    }

    // Holds a chord long enough for the editor's stage taps and telemetry to fill.
    void render() {
        engine_ = std::make_unique<vl::Engine>();
        engine_->prepare(48000.0, 256, 2);
        engine_->setCustomLfoCurves(curves_);
        float wake = 0.0f;
        engine_->stageScope().read(vl::StageTap::output, &wake,
                                   1); // the engine feeds the taps only once something reads them
        if (!silent_) {
            engine_->noteOn(39, 0.9f);
            engine_->noteOn(51, 0.85f);
        }
        std::vector<float> l(256, 0.0f), r(256, 0.0f);
        vl::Transport tr{};
        for (int i = 0; i < 60; ++i)
            engine_->process(params_, tr, l.data(), r.data(), 256);
        vis_ = engine_->telemetry();
    }

    void setSilent(bool silent) {
        silent_ = silent;
        render();
    }

    void setParam(vl::ParamId id, float real) {
        params_[id] = vl::clampToRange(vl::spec(id), real);
        render();
    }

    // Keep audio flowing between UI ticks, as a host would: the bench fades when the taps stop.
    void refreshVisuals() override {
        if (!engine_)
            return;
        std::array<float, 256> l{}, r{};
        vl::Transport tr{};
        for (int i = 0; i < 3; ++i)
            engine_->process(params_, tr, l.data(), r.data(), static_cast<int>(l.size()));
        vis_ = engine_->telemetry();
    }

    const vl::StageScope* stageScope() const override { return engine_ ? &engine_->stageScope() : nullptr; }
    double sampleRate() const override { return 48000.0; }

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
    std::unique_ptr<vl::Engine> engine_;
    bool silent_ = false;
    std::string name_ = "HyperSaw Cathedral";
};
} // namespace

// vl-ui-snapshot <out.png> [preset.json] [focus 0..6] [tab] [route 0..3] [satPost 0|1] [silent 0|1] [width height]
int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "valence-snapshot.png";
    SnapshotModel model;
    if (argc > 2 && std::string(argv[2]) != "-")
        model.loadPresetFile(argv[2]);
    if (argc > 5)
        model.setParam(vl::ParamId::filterRouting, static_cast<float>(std::atoi(argv[5])));
    if (argc > 6)
        model.setParam(vl::ParamId::satPost, static_cast<float>(std::atoi(argv[6])));
    if (argc > 7 && std::atoi(argv[7]) != 0)
        model.setSilent(true);
    vl::ui::Editor editor(model, [] {});
    if (argc > 3)
        editor.setFocus(std::atoi(argv[3]), argc > 4 ? std::atoi(argv[4]) : 0);
    const int width = argc > 8 ? std::atoi(argv[8]) : vl::ui::kDefaultWidth;
    const int height = argc > 9 ? std::atoi(argv[9]) : vl::ui::kDefaultHeight;
    editor.renderToPng(out, width, height);
    std::cout << "Saved " << out << "\n";
    return 0;
}
