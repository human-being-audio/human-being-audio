// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Cached analytical DSP curves shared between Stage and Deck, computed directly from cr/crest.h:
//   - Stage 1 Chirp group delay (ms) across log frequency 20 Hz .. 20 kHz
//   - Stage 2 3-Band OTT crossover magnitudes (LR4 or linear-phase) and upward/downward transfer curves
//   - Stage 3 Clipper transfer curve (-1..+1 -> -1..+1)
//   - Stage 4 Safety Limiter static transfer curve (-36..+6 dBFS)
#pragma once

#include "theme.h"

#include <hba/kit/graph.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace cr::ui {

inline constexpr int kCurvePoints = 160;
inline constexpr float kLowHz = 20.0f;
inline constexpr float kHighHz = 20000.0f;
inline constexpr float kXoverFloorDb = -24.0f;
inline constexpr float kXoverCeilDb = 12.0f;
inline constexpr float kOttMinDb = -72.0f;
inline constexpr float kOttMaxDb = 0.0f;
inline constexpr float kLimMinDb = -36.0f;
inline constexpr float kLimMaxDb = 6.0f;
inline constexpr float kHorizonMinDb = -48.0f;
inline constexpr float kHorizonMaxDb = 6.0f;

inline constexpr hba::kit::Axis kFreqAxis{kLowHz, kHighHz, true};
inline constexpr hba::kit::Axis kHorizonAxis{kHorizonMinDb, kHorizonMaxDb};
inline constexpr hba::kit::Axis kOttAxis{kOttMinDb, kOttMaxDb};
inline constexpr hba::kit::Axis kLimAxis{kLimMinDb, kLimMaxDb};

using Curve = std::array<float, kCurvePoints>;

struct Pictures {
    // Stage 1: Dispersive Chirp
    law::ChirpPlan chirpPlan{};
    Curve chirpGdMs{};
    float chirpMaxGdMs = 4.0f;
    double dispersion = 0.0;
    double chirpFocusHz = 650.0;
    double chirpSpread = 0.72;
    double subAnchorHz = 90.0;
    int chirpOrderChoice = 1;
    bool chirpOn = true;

    // Stage 2: 3-Band OTT
    bool precisionMode = true;
    double ottDepth = 0.0;
    double ottTilt = 0.0;
    double lowXoverHz = 160.0;
    double highXoverHz = 2600.0;
    std::array<double, 3> bandGainDb{};
    std::array<double, 3> bandDownThresh{-18.0, -18.0, -18.0};
    std::array<double, 3> bandUpThresh{-38.0, -38.0, -38.0};
    double downRatio = 4.0;
    double upRatio = 3.0;
    std::array<Curve, 3> xoverDb{};
    std::array<Curve, 3> ottTransferDb{};

    // Stage 3: 24-Band Bark Perceptual Clipper
    ClipMode clipMode = ClipMode::perceptual;
    double clipDriveDb = 0.0;
    double clipThreshDb = -1.0;
    double clipKnee = 0.35;
    double clipMasking = 0.85;
    double clipMix = 1.0;
    double clipPostTiltDb = 0.0;
    bool clipOn = true;
    Curve clipTransfer{};

    // Stage 4: Safety Limiter
    double ceilingDb = -0.3;
    double limReleaseMs = 65.0;
    bool limitOn = true;
    Curve limiterTransferDb{};
};

float gridHz(int index);
std::string hzText(double hz);
std::string dbText(double db, bool plusSign = false);
// How the chirp moved the peak, from how far the peak fell: "-3.2" where it fell, "+1.3" where it rose.
std::string chirpPeakText(float reductionDb);
std::vector<hba::kit::GridLine> xoverDbLines();
std::vector<hba::kit::GridLine> ottDbLines();
std::vector<hba::kit::GridLine> horizonDbLines();

void fillPictures(Pictures& out, const Params& params, double sampleRate);

class Pictured {
  public:
    explicit Pictured(Context& ctx) : ctx_(ctx) {}
    const Pictures& now() {
        refresh();
        return now_;
    }
    const Pictures& rest() {
        refresh();
        return rest_;
    }
    float key() {
        refresh();
        return key_;
    }

  private:
    void refresh();
    Context& ctx_;
    Pictures now_{}, rest_{};
    std::uint64_t nowHash_ = 0, restHash_ = 0;
    float key_ = 0.0f;
};

} // namespace cr::ui
