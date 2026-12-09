// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "StudioHistory.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <cstddef>

namespace hba::host {

// Each axis needs its own host gesture. The editor records one sound snapshot for the whole edit.
template <class Model, class Id, class Snapshot, std::size_t Count> class ParameterGestureModel : public Model {
  public:
    void begin(Id id) override {
        if (records(id)) {
            history_.push(captureSnapshot());
            pushed_ = true;
        }
        beginJoined(id);
    }

    void beginNudge(Id id) override {
        if (records(id)) {
            history_.pushCoalesced(captureSnapshot(), studio::parameterTag(id), juce::Time::currentTimeMillis());
            pushed_ = true;
        }
        beginJoined(id);
    }

    void beginJoined(Id id) override {
        ++depth_;
        if (auto* p = params_[static_cast<std::size_t>(id)])
            p->beginChangeGesture();
    }

    void set(Id id, float real) override {
        if (auto* p = params_[static_cast<std::size_t>(id)])
            p->setValueNotifyingHost(p->convertTo0to1(clampValue(spec(id), real)));
    }

    void end(Id id) override {
        if (auto* p = params_[static_cast<std::size_t>(id)])
            p->endChangeGesture();
        if (depth_ > 0)
            --depth_;
        if (depth_ == 0 && pushed_) {
            pushed_ = false;
            dropIfUnchanged();
        }
    }

  protected:
    ParameterGestureModel(studio::History<Snapshot>& history, bool (*inHistory)(Id))
        : history_(history), inHistory_(inHistory) {}

    void dropIfUnchanged() {
        if (!applyingSnapshot_)
            history_.dropIfUnchanged(captureSnapshot());
    }

    std::array<juce::RangedAudioParameter*, Count> params_{};
    bool applyingSnapshot_ = false;

  private:
    virtual Snapshot captureSnapshot() const = 0;
    bool records(Id id) const { return !applyingSnapshot_ && inHistory_(id); }

    studio::History<Snapshot>& history_;
    bool (*inHistory_)(Id);
    int depth_ = 0;
    bool pushed_ = false;
};

} // namespace hba::host
