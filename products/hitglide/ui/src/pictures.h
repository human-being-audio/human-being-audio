// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Exact analytical curves and snapshots for Hitglide's Stage and Deck pictures, computed directly
// from hba::dsp::computeBallisticPreview, hba::dsp::FilterResponse, and hba::dsp::response.
#pragma once

#include "theme.h"

#include <hba/dsp/ballistic.h>
#include <hba/dsp/filter.h>
#include <hba/dsp/picture_grid.h>
#include <hba/kit/graph.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace rc::ui {

inline constexpr int kCurvePoints = hba::dsp::kPicturePoints;
inline constexpr float kLowHz = 20.0f;
inline constexpr float kHighHz = 20000.0f;
inline constexpr float kFloorDb = -24.0f;
inline constexpr float kCeilingDb = 12.0f;
inline constexpr hba::kit::Axis kFreqAxis{kLowHz, kHighHz, true};

// Ballistic trajectory plot vertical axis: 2 Hz .. 1100 Hz log (spans 1/4-note beats to C6 pitch fusion).
inline constexpr float kTrajLowHz = 2.0f;
inline constexpr float kTrajHighHz = 1100.0f;
inline constexpr hba::kit::Axis kTrajAxis{kTrajLowHz, kTrajHighHz, true};

// Hit Offset is drawn and dragged on the captured hit's own 260 ms, and sets up to 150 of them.
inline constexpr hba::kit::Axis kHitAxis{0.0f, 260.0f};
inline constexpr double kMaxHitOffsetMs = 150.0;

using Curve = std::array<float, kCurvePoints>;

float gridHz(int index);
float dbUnit(float db);
std::vector<hba::kit::GridLine> filterDbLines();
std::vector<hba::kit::GridLine> trajHzLines();
std::string hzText(double hz);
std::string msText(double ms);

// Where the grain starts on the captured hit, and how much of it the window drawn over it covers, 0..1.
struct GrainSpan {
    float start, length;
};
GrainSpan grainSpan(double offsetMs, double grainWidth);

struct Pictures {
    Shape shape = Shape::accel;
    TriggerMode trigger = TriggerMode::autoBar;
    CarrierTone tone = CarrierTone::growl;
    ChordMode chord = ChordMode::mono;
    ReleaseMode release = ReleaseMode::cut;
    CaptureBand captureBand = CaptureBand::full;
    SubOctave subOctave = SubOctave::down;
    SourceMode source = SourceMode::automatic;
    KitHit kitHit = KitHit::snare;
    hba::dsp::FilterModel filterModel = hba::dsp::FilterModel::ladder12;

    double bpm = 140.0;
    double spanBeats = 2.0;
    double durSec = 0.857;
    double startHz = 11.6;
    double targetNote = 41.0;
    double targetHz = 87.307;
    double curve = 0.25;
    double apex = 0.70;
    double dynamics = 0.0;
    double audioThreshDb = -18.0;
    double fusionDrive = 0.62;
    double subLevel = 0.58;
    double subSplitHz = 115.0;
    double captureStartMs = 0.0;
    double grainWidth = 1.85;
    double grainPitch = 0.0;
    double filterCutoffHz = 3200.0;
    double filterFusedCutoffHz = 6400.0;
    double filterRes = 0.22;
    double filterShape = 0.0;
    double filterFusion = 0.45;
    double satDrive = 0.35;
    double character = 0.22;
    double stereoWidth = 1.15;
    double spaceMix = 0.16;
    double spaceDecayMs = 480.0;
    double spaceDampHz = 6400.0;
    double dryDuck = 0.85;
    double mix = 1.0;
    bool subLock = true;
    bool reverse = false;
    bool freeze = false;

    hba::dsp::BallisticPreview traj{};
    Curve filterRestDb{};
    Curve filterFusedDb{};
    Curve subLowDb{};
    Curve subHighDb{};
    std::array<float, 8> carrierHarmonics{};
};

class Pictured {
  public:
    explicit Pictured(Context& ctx) : ctx_(ctx) {}
    const Pictures& now();
    const Pictures& rest();
    float key();

  private:
    static Pictures compute(const Params& p, double sr, double bpm, const std::array<float, 8>& imprint);
    void refresh();

    Context& ctx_;
    Pictures now_{};
    Pictures rest_{};
    float key_ = -1.0f;
    std::uint64_t lastHash_ = 0;
    bool valid_ = false;
};

} // namespace rc::ui
