// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Hatflux's engine as hba/core/test/held_laws.h plays it, built once holding its laws' answers and once not.
#include <hba/core/test/held_laws_player.h>
#include <ss/engine.h>

namespace {

class EnginePlayer final : public held_laws::Player {
  public:
    std::vector<float> play(const held_laws::Step& step) override {
        for (std::size_t i = 0; i < step.params.size(); ++i)
            params_[ss::kParams[i].id] = step.params[i];
        if (rate_ != step.rate) {
            engine_.prepare(step.rate, 256);
            rate_ = step.rate;
        }
        if (step.reset)
            engine_.reset();
        engine_.setOversamplingOverride(step.quality);
        ss::ModRoutes routes{};
        if (step.route)
            routes[0] = ss::ModRoute{ss::ModSource::vel, *ss::Matrix::destFor(ss::ParamId::airColor), 0.4f, {}};
        engine_.setModRoutes(routes);
        engine_.syncParams(params_);
        return held_laws::playNotes(engine_, step, [&](float* left, float* right, int samples) {
            engine_.process(params_, {.bpm = 128.0, .ppq = 0.0, .playing = false}, {}, left, right, samples);
        });
    }

  private:
    ss::Engine engine_;
    ss::Params params_;
    double rate_ = 0.0;
};

} // namespace

std::unique_ptr<held_laws::Player> HBA_HELD_LAWS_PLAYER() { return std::make_unique<EnginePlayer>(); }
