// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Vitrelith's engine as hba/core/test/held_laws.h plays it, built once holding its laws' answers and once not.
#include <hba/core/test/held_laws_player.h>
#include <hba/dsp/tuning.h>
#include <vt/engine.h>

namespace {

class EnginePlayer final : public held_laws::Player {
  public:
    std::vector<float> play(const held_laws::Step& step) override {
        for (std::size_t i = 0; i < step.params.size(); ++i)
            params_[vt::kParams[i].id] = step.params[i];
        if (rate_ != step.rate) {
            engine_.prepare(step.rate, 256);
            rate_ = step.rate;
        }
        if (step.reset)
            engine_.reset();
        engine_.setOversamplingOverride(step.quality);
        vt::ModRoutes routes{};
        if (step.route)
            routes[0] = vt::ModRoute{vt::ModSource::vel, *vt::Matrix::destFor(vt::ParamId::filtCutoff), 0.4f, {}};
        engine_.setRoutes(routes);
        auto tuning = hba::dsp::TuningTable::equal12();
        tuning.setRefPitch(step.a4);
        for (int note = 0; note < 128; note += 3)
            tuning.setNoteHz(note, tuning.keyHz[static_cast<std::size_t>(note)] * step.stretch, true);
        engine_.setTuning(tuning);
        return held_laws::playNotes(engine_, step, [&](float* left, float* right, int samples) {
            engine_.process(params_, {.bpm = 128.0, .ppq = 0.0, .playing = false}, {}, left, right, samples);
        });
    }

  private:
    vt::Engine engine_;
    vt::Params params_;
    double rate_ = 0.0;
};

} // namespace

std::unique_ptr<held_laws::Player> HBA_HELD_LAWS_PLAYER() { return std::make_unique<EnginePlayer>(); }
