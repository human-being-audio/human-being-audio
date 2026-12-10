// SPDX-License-Identifier: AGPL-3.0-or-later
// What Continuum's pictures draw, computed from the laws the engine plays (cn/dsp_law.h) and the responses its
// filters play (hba/dsp/svf_response.h): where each pitch goes, the target's tones, the echo's repeats and the output
// tilt. The truth tests hold the engine to the same functions.
#pragma once

#include "cn/dsp_law.h"
#include "theme.h"

#include <hba/kit/graph.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace cn::ui {

inline constexpr int kCurvePoints = 160;
inline constexpr float kLowHz = kPictureLowHz;
inline constexpr float kHighHz = kPictureHighHz;
inline constexpr hba::kit::Axis kFreqAxis{kLowHz, kHighHz, true};
inline constexpr float kSpectrumFloorDb = -84.0f;
// What the host's analyser spans (hba/host/stereo_analysis.h).
inline constexpr float kAnalysisLowHz = 20.0f;
inline constexpr float kAnalysisHighHz = 20000.0f;

// The pitch map: where each input pitch from C2 to C6 plays, every quarter semitone.
inline constexpr float kMapLow = 36.0f;
inline constexpr float kMapHigh = 84.0f;
inline constexpr int kMapPoints = 193;
inline constexpr hba::kit::Axis kMapAxis{kMapLow, kMapHigh};

// The echo picture: repeats down to -48 dB, as many as fit in its span.
inline constexpr int kMaxRepeats = 16;
inline constexpr float kRepeatFloorDb = -48.0f;

// A centred sound of unit level through the echo (engine.cpp, echoSample): Ping-Pong sends the mono sum (L + R) /
// sqrt 2 to the left only and crosses what goes round. The louder side of the first repeat per unit Echo, and of
// the second per unit Echo times Feedback (before Echo Tilt): where the Echo and Feedback handles sit.
inline double firstRepeatGain(double ping) noexcept {
    const double p = std::clamp(ping, 0.0, 1.0);
    return (1.0 - p) + p * std::sqrt(2.0);
}
inline double secondRepeatGain(double ping) noexcept {
    const double p = std::clamp(ping, 0.0, 1.0);
    const double l = firstRepeatGain(p);
    const double r = 1.0 - p;
    return std::max((1.0 - p) * l + p * r, (1.0 - p) * r + p * l);
}

using Curve = std::array<float, kCurvePoints>;

float gridHz(int index);
float mapPitch(int index);
std::string hzText(double hz);
std::string noteText(double midi);
std::string pitchClassText(int pitchClass);
float spectrumAt(const std::array<float, Visuals::kSpectrumBands>& bands, float hz);
// The target in a few words, as the engine plays it: "A Minor", "Harmonics of C2", "Held: C E G", "Sidechain".
std::string targetLine(const Context& ctx);
float binsAt(const std::array<float, kSpectrumBins>& bins, float hz);

// Where one input pitch plays: each share of it, at its pitch, with the part of its energy heard there.
struct MapColumn {
    std::array<float, law::kMaxShares> pitch{};
    std::array<float, law::kMaxShares> share{};
    int count = 0;
};

// One repeat of a centred (mono) sound, on each side at the end of the spectrum Echo Tilt keeps at unity.
struct Repeat {
    double seconds = 0.0;
    double leftDb = 0.0;
    double rightDb = 0.0;
    double louderDb = 0.0;  // the louder side
    double quieterDb = 0.0; // the louder side at the end Echo Tilt darkens or brightens
    double pitchSt = 0.0;   // how far Resolve and Climb have taken it from what the echo is fed
    int side = 0;           // 0 both sides, 1 left, 2 right: the side 1 dB or more louder
};

// Stack as one partial on the root's lane plays it: [0] the partial, then each voice it is also sung at.
struct StackVoice {
    double semitones = 0.0; // from the partial, once risen
    double level = 0.0;     // its amplitude over the partial's coming in
    double pan = 0.0;       // -1 left .. +1 right
    double entersSec = 0.0; // after the partial starts (Strum)
    int voice = 0;          // 1.. its place in the voicing
};

struct Pictures {
    Target target = Target::notes;
    std::uint16_t classes = 0;
    int rootClass = 0;
    double pivotHz = 130.8;
    double sampleRate = 48000.0;
    law::Tones tones{};

    double morph = 1.0, reach = 1.5, shift = 0.0, stretch = 0.0;
    std::array<MapColumn, kMapPoints> map{};

    double echoSeconds = 0.25, send = 0.0, feedback = 0.0, echoTilt = 0.0, climb = 0.0, ping = 0.0;
    std::array<Repeat, kMaxRepeats> repeats{};
    int repeatCount = 0;

    double stackBaseHz = 523.25;
    double echoInHz = 523.25; // the root's partial as the main path moves it: what the echo is fed
    std::array<StackVoice, law::kMaxVoices + 1> voices{};
    int voiceCount = 0;
    double bloomSec = 0.0, strumSec = 0.0, driftCents = 0.0;

    bool guard = true;
    double guardHz = 110.0;
    double guardSplitHz = 110.0; // where the guard splits: the bins move whole (law::guardSplitHz)
    double tilt = 0.0;
    Curve tiltDb{};
};

// The pictures as set and as played, worked out again only when something they draw changes.
class Pictured {
  public:
    explicit Pictured(Context& ctx) : ctx_(ctx) {}
    const Pictures& now();
    const Pictures& rest();
    float key();

    // The parameters' pictures for `p` at this rate and tempo, the target held as `held`; a Sidechain target's tones
    // are what the engine reports it hears.
    static Pictures compute(const Params& p, law::Held held, double bendSt, double sr, double bpm,
                            const TelemetrySnapshot* heard);

  private:
    void refresh();

    Context& ctx_;
    Pictures now_{};
    Pictures rest_{};
    float key_ = -1.0f;
    std::uint64_t lastHash_ = 0;
    bool valid_ = false;
};

} // namespace cn::ui
