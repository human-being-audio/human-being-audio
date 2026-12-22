// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What Lumenverb's pictures draw, computed strictly from ap/space.h: DVN non-exponential contour & boxcar
// spectral shaping, tempo-synced windows, four 8-line Kronecker FDN geometries, Jot multiband RT60-vs-Hz
// curve, nonlinear Drive transfer, and exact bilinear wet Tone response.
#pragma once

#include "theme.h"

#include "ap/space.h"

#include <hba/kit/graph.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ap::ui {

inline constexpr float kLowHz = 20.0f, kHighHz = 20000.0f;
inline constexpr int kCurvePoints = 240;
inline const hba::kit::Axis kFreqAxis{kLowHz, kHighHz, true};
float gridHz(int i);

inline constexpr float kFloorDb = -36.0f, kCeilingDb = 18.0f;
inline float dbUnit(float db) { return (std::clamp(db, kFloorDb, kCeilingDb) - kFloorDb) / (kCeilingDb - kFloorDb); }

inline constexpr float kTimeMaxSec = 3.0f;
inline const hba::kit::Axis kTimeAxis{0.0f, kTimeMaxSec, false, true};

using Curve = std::array<float, kCurvePoints>;

struct Pictures {
    Curve dvnEnv{};
    Curve fdnEnv{};
    Curve totalEnv{};

    Curve toneDb{};
    Curve dvnSpecDb{};
    Curve rt60Hz{}; // Jot multiband effective RT60 (seconds) across 20 Hz .. 20 kHz

    Curve driveTransfer{};

    FdnGeometry geometry = FdnGeometry::chamber;
    double bpm = 172.0;
    double gDvn = 0.707;
    double gFdn = 0.707;
    double dvnLengthSec = 0.48;
    double preDelaySec = 0.014;
    double decaySec = 2.4;
    double decayTilt = 0.0;
    double size = 1.0;
    double shape = 0.0;
    double darkness = 0.35;
    double density = 0.65;
    double diffusion = 0.78;
    double shimmer = 0.0;
    double drive = 0.12;
    double lowCutHz = 120.0;
    double highCutHz = 9500.0;
    double tiltDb = 0.0;
    bool dvnSync = false;
    bool subLock = true;
    bool freeze = false;
    bool choke = false;
};

void fillPictures(Pictures& out, const Params& params, double sampleRate, double bpm = 172.0);

class Pictured {
  public:
    explicit Pictured(Context& ctx) : ctx_(ctx) {}
    const Pictures& now() { return ctx_.model.sounding() ? get(ctx_.model.playedParams(), now_) : rest(); }
    const Pictures& rest() { return get(ctx_.model.restParams(), rest_); }
    float key() {
        return static_cast<float>(keyOf(ctx_.model.sounding() ? ctx_.model.playedParams() : ctx_.model.restParams()) %
                                  65521ull);
    }

  private:
    struct Cached {
        Pictures p{};
        std::uint64_t key = 0;
        bool valid = false;
    };
    std::uint64_t keyOf(const Params& params) const;
    const Pictures& get(const Params& params, Cached& cached);

    Context& ctx_;
    Cached now_{}, rest_{};
};

// Moves the velvet window to `x` on a picture that draws a window of `ms` milliseconds at `xOfMs(ms)`: Window, or while
// Window Sync is on the Window Beats drawn nearest, keeping the one set where others are drawn in the same place.
void setWindowAt(Context& ctx, float x, const std::function<float(double ms)>& xOfMs, double ms);
std::vector<hba::kit::GridLine> timeLines();
std::vector<hba::kit::GridLine> toneDbLines();
float spectrumAt(const std::array<float, Visuals::kSpectrumBands>& bands, float hz);
std::string hzText(double hz);
std::string timeText(double seconds);

} // namespace ap::ui
