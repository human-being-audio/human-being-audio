// SPDX-License-Identifier: AGPL-3.0-or-later
// Analytical curves and physical state snapshots for Remanence's Stage and Deck pictures,
// computed exclusively from rm/tape.h and hba::dsp::response.
#pragma once

#include "rm/tape.h"
#include "theme.h"

#include <hba/kit/graph.h>

#include <array>
#include <string>
#include <vector>

namespace rm::ui {

inline constexpr int kCurvePoints = 160;
inline constexpr int kBhPoints = 96;
inline constexpr float kLowHz = 20.0f;
inline constexpr float kHighHz = 20000.0f;
inline constexpr float kFloorDb = -24.0f;
inline constexpr float kCeilingDb = 12.0f;
inline constexpr hba::kit::Axis kFreqAxis{kLowHz, kHighHz, true};

using Curve = std::array<float, kCurvePoints>;
using BhCurve = std::array<float, kBhPoints>;

float gridHz(int index);
float dbUnit(float db);
std::vector<hba::kit::GridLine> toneDbLines();
std::string hzText(double hz);
std::string msText(double ms);
float spectrumAt(const std::array<float, Visuals::kSpectrumBands>& bands, float hz);

struct Pictures {
    TapeFormulation formulation = TapeFormulation::ferric;
    TapeSpeed speed = TapeSpeed::ips15;
    HeadPattern pattern = HeadPattern::dotted;
    DubRouting routing = DubRouting::pingPong;

    double drive = 0.38;
    double bias = 0.0;
    double headBump = 0.32;
    double gapLoss = 0.24;
    double wow = 0.18;
    double flutter = 0.12;
    double feedback = 0.48;
    double crossFeed = 0.35;
    double dubCutoffHz = 4200.0;
    double dubRes = 0.18;
    double dubHpfHz = 140.0;
    double subAnchorHz = 110.0;
    double tiltDb = 0.0;
    double width = 1.15;
    double wear = 0.15;
    bool subLock = true;
    bool freeze = false;
    bool sendThrow = false;
    bool tapeInDry = false;

    std::array<double, kHeadCount> headMs{250.0, 375.0, 500.0, 750.0};
    std::array<double, kHeadCount> headLvl{0.85, 0.65, 0.45, 0.30};

    BhCurve bhH{};
    BhCurve bhM{};
    Curve toneDb{};
    Curve dubFilterDb{};
};

class Pictured {
  public:
    explicit Pictured(Context& ctx) : ctx_(ctx) {}
    const Pictures& now();
    const Pictures& rest();
    float key();

  private:
    static Pictures compute(const Params& p, double sr, double bpm);
    void refresh();

    Context& ctx_;
    Pictures now_{};
    Pictures rest_{};
    float key_ = -1.0f;
    std::uint64_t lastHash_ = 0;
    bool valid_ = false;
};

} // namespace rm::ui
