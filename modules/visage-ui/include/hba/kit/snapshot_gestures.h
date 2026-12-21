// SPDX-License-Identifier: GPL-3.0-or-later
// The snapshot harness counts every open host gesture and every mismatched begin or end.
// A later matching pair must not hide a fault from the script's exit status.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <utility>

namespace hba::kit {

template <class Base, class Id = typename Base::ParamId> class SnapshotGestures : public Base {
  public:
    using Base::begin;
    using Base::beginJoined;
    using Base::end;

    void begin(Id id) override { parameter(id, true); }
    // A joined gesture opens its own parameter without starting a new undo step.
    void beginJoined(Id id) override { parameter(id, true); }
    void end(Id id) override { parameter(id, false); }

    void beginMatrixEdit() override { gesture(matrixOpen_, true); }
    void endMatrixEdit() override { gesture(matrixOpen_, false); }
    void beginCurveEdit() override { gesture(curveOpen_, true); }
    void endCurveEdit() override { gesture(curveOpen_, false); }
    int openGestures() const noexcept { return openParameters() + matrixOpen_ + curveOpen_ + faults_; }

  protected:
    int openParameters() const noexcept {
        return static_cast<int>(std::count_if(open_.begin(), open_.end(), [](int held) { return held > 0; }));
    }
    bool editingCurve() const noexcept { return curveOpen_; }
    bool editingMatrix() const noexcept { return matrixOpen_; }

    void gesture(bool& open, bool down) noexcept {
        if (std::exchange(open, down) == down)
            ++faults_;
    }

  private:
    // As the plug-in model counts them (hba/host/parameter_gestures.h): two controls can hold one parameter, two
    // fingers on two handles of one graph, and it is one gesture until the last lets go. Only an end with none open
    // is a fault.
    void parameter(Id id, bool down) {
        const auto i = static_cast<std::size_t>(id);
        if (i >= open_.size()) {
            ++faults_;
            return;
        }
        if (down)
            ++open_[i];
        else if (open_[i] > 0)
            --open_[i];
        else
            ++faults_;
    }

    std::array<int, static_cast<std::size_t>(Id::count)> open_{};
    bool curveOpen_ = false;
    bool matrixOpen_ = false;
    int faults_ = 0;
};

} // namespace hba::kit
