// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// What the pictures draw, worked out from the formulas the engine renders with (pf/response.h): the whole effect's
// response in each channel on a fixed log grid (the oversampler's own round trip included), the sections one by
// one, the z-plane's poles and zeros, the morph cube's projection, the drive's transfer and the live spectra.
#pragma once

#include "theme.h"

#include "pf/response.h"

#include <hba/kit/graph.h>

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace pf::ui {

// The response pictures' frequency axis: 20 Hz to 20 kHz, log, and how many points a curve has.
inline constexpr float kLowHz = 20.0f, kHighHz = 20000.0f;
inline constexpr int kCurvePoints = 220;
inline const hba::kit::Axis kFreqAxis{kLowHz, kHighHz, true};
float gridHz(int i); // the i-th point's frequency

// The magnitude axis of the response pictures, dB.
inline constexpr float kFloorDb = -36.0f, kCeilingDb = 30.0f;

using Curve = std::array<float, kCurvePoints>;

// Everything a response picture draws for one setting of the parameters.
struct Responses {
    Curve left{}, right{};                    // the whole effect, dB, each channel (mono in)
    Curve phaseLeft{};                        // the filterbank's phase, left, degrees, wrapped
    Curve latticeLeft{};                      // the filterbank alone, dB
    std::array<Curve, kNumStages> sections{}; // each section's own response, dB (with its share of the makeup)
    int stages = kNumStages;
    bool parts = false; // left and right differ (Spread, or a routing that treats them apart)
    pf::ResolvedLattice latticeL{}, latticeR{};
    double sampleRate = 48000.0;
    double osRate = 192000.0;
    float centreHz = 1000.0f; // where Freq's handles sit (response::poleCentreHz)
};

// A curve read at `hz` between its points as it is drawn (straight between them on the log axis): a handle placed
// with it sits on the line.
float curveAt(const Curve& curve, float hz);
// A wrapped phase curve (degrees) read the same way, the short way round between two points.
float phaseAt(const Curve& phase, float hz);

// A Freq handle dropped at `unitX` across a response picture: every pole slides so that their centre lands at that
// frequency (or as near as the poles go), and Freq is set through the routes that play it.
void dropFreqAt(Model& model, float unitX);

// Where the Fit picture's handle sits, 0..1 across: on a crest of the sub turned by `fitDegrees` (two of the body's
// cycles span the plot, so there are two or three), the one nearest `last` so it never leaps away from the hand as Fit
// wraps through 0.
float fitCrestUnit(float fitDegrees, float last);

// The responses for `params` (as played or at rest), at the engine's rate and oversampling.
Responses computeResponses(const Params& params, const ImprintData& imprint, double sampleRate, int oversampling);

// A key that changes whenever computeResponses would draw something else.
float responsesKey(const Params& params, const ImprintData& imprint, double sampleRate, int oversampling);

// The responses at rest and as played, worked out again only when what they show moves. The editor has one
// (Context::responses), so a picture on the stage and one on the deck share what either worked out.
class ResponseCache {
  public:
    explicit ResponseCache(Context& ctx) : ctx_(ctx) {}
    // At rest: where a handle's ring sits.
    const Responses& rest() { return get(ctx_.model.restParams(), rest_); }
    // As played while the engine sounds, else at rest.
    const Responses& now() { return ctx_.model.sounding() ? get(ctx_.model.playedParams(), now_) : rest(); }

  private:
    struct Cached {
        Responses r{};
        float key = 0.0f;
        bool valid = false;
    };
    const Responses& get(const Params& params, Cached& cached);

    Context& ctx_;
    Cached now_{}, rest_{};
};

// Where `db` sits from `lo` to `hi`, 0..1.
inline float dbUnit(float db, float lo, float hi) { return (std::clamp(db, lo, hi) - lo) / (hi - lo); }

// A corner's name on `cube`: the cube's own, or on the Imprint Cube's front corners what its imprint is called.
std::string cornerName(const Context& ctx, int corner, int cube, const ImprintData& imprint);
std::string cornerName(const Context& ctx, int corner);

// The live spectrum (dBFS per band, 20 Hz..20 kHz log in Visuals::kSpectrumBands) read at `hz`.
float spectrumAt(const std::array<float, Visuals::kSpectrumBands>& bands, float hz);

// The cube in a picture's unit square, drawn in an oblique projection: the front face (Z 0) bottom left, the back
// (Z 1) up and to the right; X across, Y down the face (corner 0, X 0 Y 0, top left of the front), as the cube's
// corners are named.
struct CubeView {
    float faceW = 0.62f, faceH = 0.66f;   // the front face, in plot units
    float depthU = 0.30f, depthV = 0.30f; // how far back Z 1 sits
    visage::Point at(float x, float y, float z) const {
        return {faceW * x + depthU * z, faceH * (1.0f - y) + depthV * z};
    }
    // X and Y (0..1) under a point on the slice at depth z.
    void slice(visage::Point unit, float z, float& x, float& y) const {
        x = (unit.x - depthU * z) / faceW;
        y = 1.0f - (unit.y - depthV * z) / faceH;
    }
    // Depth (0..1) along the receding edge through (X 1, Y 1) nearest a point.
    float depthOf(visage::Point unit) const {
        const visage::Point a = at(1.0f, 1.0f, 0.0f);
        const float du = unit.x - a.x, dv = unit.y - a.y;
        return (du * depthU + dv * depthV) / (depthU * depthU + depthV * depthV);
    }
};
// How much each of the eight corners contributes at (x, y, z): the trilinear weights the cube is morphed with.
std::array<float, kNumCorners> cornerWeights(float x, float y, float z);

// The dB lines both responses are drawn over, every other one named where the plot is short.
std::vector<hba::kit::GridLine> dbLines(const hba::kit::Graph& graph);

void drawPole(visage::Canvas& canvas, float x, float y, float r, float thickness, unsigned argb);
void drawZero(visage::Canvas& canvas, float x, float y, float r, float thickness, unsigned argb);
// "1.42 kHz" / "86 Hz".
std::string hzText(double hz);

} // namespace pf::ui
