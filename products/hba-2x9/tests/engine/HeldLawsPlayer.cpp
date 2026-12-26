// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// HBA-2X9's engine as hba/core/test/held_laws.h plays it, built once holding its laws' answers and once not.
#include <hba/core/test/held_laws_player.h>
#include <hba/dsp/tuning.h>
#include <vl/engine.h>

namespace {

class EnginePlayer final : public held_laws::Player {
  public:
    std::vector<float> play(const held_laws::Step& step) override {
        for (std::size_t i = 0; i < step.params.size(); ++i)
            params_[vl::kParams[i].id] = step.params[i];
        if (rate_ != step.rate || quality_ != step.quality) {
            engine_.prepare(step.rate, 256, step.quality);
            rate_ = step.rate;
            quality_ = step.quality;
        }
        if (step.reset)
            engine_.reset();
        auto matrix = vl::defaultModMatrix();
        if (step.route)
            matrix[0] = vl::ModSlot{vl::ModSource::macro1, vl::ModDest::cutoff1, 0.4f, {}};
        engine_.setModMatrix(matrix);
        auto tuning = hba::dsp::TuningTable::equal12();
        tuning.setRefPitch(step.a4);
        for (int note = 0; note < 128; note += 3)
            tuning.setNoteHz(note, tuning.keyHz[static_cast<std::size_t>(note)] * step.stretch, true);
        engine_.setTuning(tuning);
        return held_laws::playNotes(engine_, step, [&](float* left, float* right, int samples) {
            engine_.process(params_, {}, left, right, samples);
        });
    }

  private:
    vl::Engine engine_;
    vl::Params params_;
    double rate_ = 0.0;
    int quality_ = 0;
};

} // namespace

std::unique_ptr<held_laws::Player> HBA_HELD_LAWS_PLAYER() { return std::make_unique<EnginePlayer>(); }
