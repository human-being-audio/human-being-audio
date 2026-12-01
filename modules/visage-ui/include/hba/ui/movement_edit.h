// SPDX-License-Identifier: GPL-3.0-or-later
// Shared modulation-curve interactive editor geometry & gesture state machine.
#pragma once

#include <algorithm>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>

namespace hba::ui::edit {

inline constexpr int kSnapDivisions = 16;

// The editable curve a lane starts from when its built-in shape is turned into a custom curve. LaneShapeT
// is a product's lane-shape enum with sine / triangle / rampUp / rampDown / square / steps / custom.
template <typename LaneShapeT> hba::dsp::Curve startingCurve(LaneShapeT shape, int lane) {
    namespace dsp = hba::dsp;
    switch (shape) {
    case LaneShapeT::sine:
        return dsp::curves::sine();
    case LaneShapeT::triangle:
        return dsp::curves::triangle();
    case LaneShapeT::rampUp:
        return dsp::curves::rampUp();
    case LaneShapeT::rampDown:
        return dsp::curves::rampDown();
    case LaneShapeT::square:
        return dsp::curves::square();
    case LaneShapeT::steps: {
        dsp::Curve curve;
        for (int step = 0; step < dsp::kLaneStepsPerCycle; ++step) {
            dsp::addPoint(curve, {static_cast<float>(step) / static_cast<float>(dsp::kLaneStepsPerCycle),
                                  static_cast<float>(dsp::laneStepValue(lane, step)), 0.0f, dsp::Segment::hold});
        }
        return curve;
    }
    default: // custom, and shapes with no fixed cycle (a random walk): start from a sine
        break;
    }
    return dsp::curves::sine();
}

struct Pos {
    float x = 0.0f;
    float y = 0.0f;
};

struct Area {
    float x = 0.0f;
    float y = 0.0f;
    float width = 1.0f;
    float height = 1.0f;
};

struct Reach {
    float handle = 8.0f;
    float line = 5.0f;
    float slop = 3.0f;
};

float toX(const Area& area, float cycle);
float toY(const Area& area, float value);
float cycleAt(const Area& area, float x);
float valueAt(const Area& area, float y);
Pos pointPos(const Area& area, const hba::dsp::CurvePoint& point);
float snap(float cycle, bool free);

int pickPoint(const hba::dsp::Curve& curve, const Area& area, Pos at, float radius);
int segmentAt(const hba::dsp::Curve& curve, float cycle);
int pickSegment(const hba::dsp::Curve& curve, const Area& area, Pos at, float tolerance);
float bend(float tensionAtPress, float fromY, float toY, float dragValue);

class Gesture {
  public:
    // Opt-in: point heights also snap, to `divisions` equal steps across -1..1 (8 gives quarters of
    // the half-range). Free (Shift) still moves freely. Off by default.
    void setValueDivisions(int divisions) { valueDivisions_ = std::max(0, divisions); }
    // Opt-in: the curve does not repeat (a route's response map). Points run 0..1 with the last allowed at 1,
    // there is no segment before the first point or after the last, and nothing wraps around.
    void setPeriodic(bool periodic) { periodic_ = periodic; }
    // Opt-in: how many equal steps across a cycle a point snaps to (kSnapDivisions, sixteenths, unless set;
    // 0 or less: free). A two-bar shape snaps to its 32 sixteenths.
    void setSnapDivisions(int divisions) { snapDivisions_ = divisions; }
    int snapDivisions() const { return snapDivisions_; }
    float snapValue(float value, bool free) const;
    float snapCycle(float cycle, bool free) const;

    bool press(hba::dsp::Curve& curve, const Area& area, Pos at, int clicks, bool free, const Reach& reach);
    bool drag(hba::dsp::Curve& curve, const Area& area, Pos at, bool free);
    bool release(hba::dsp::Curve& curve, const Area& area, bool free);
    bool active() const { return mode_ != Mode::none; }
    int movingPoint() const { return mode_ == Mode::point ? index_ : -1; }

  private:
    enum class Mode { none, point, segment };
    Mode mode_ = Mode::none;
    int index_ = -1;
    Pos offset_{};
    Pos press_{};
    float tension_ = 0.0f;
    float slop_ = 3.0f;
    bool moved_ = false;
    int valueDivisions_ = 0;
    int snapDivisions_ = kSnapDivisions;
    bool periodic_ = true;
};

} // namespace hba::ui::edit
