// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The circuit the two filters make: how each is driven, where each sits in the left and the right channel, how
// Filter 2 follows Filter 1 (Link), which of the two the circuit leans on (Balance), and how they are wired
// (Routing). The engine plays these formulas and the editor draws them: the wiring is written once, for any
// value that adds and scales, so a sample through it is the sound and a complex gain through it is the picture
// (CircuitResponse, with each model's exact response from hba/dsp/filter_response.h).
//
//   Serial      x -> [1] -> [2] -> out        a filter that is out of the circuit is a wire
//   Parallel    x -> [1] + [2] -> out         ... is an open branch (both out: the wire)
//   Left/Right  left -> [1], right -> [2]     Balance is the stereo balance
//   Mid/Side    mid -> [1], side -> [2]       Balance is the width
#pragma once

#include "dp/instrument.h"
#include "dp/modulation.h"
#include "dp/params.h"

#include <hba/dsp/filter.h>
#include <hba/dsp/filter_response.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace dp {

// Drive is gain into a soft clipper ahead of the filter (up to +30 dB), with four fifths of it taken back after:
// a programme at -18 dBFS RMS keeps its level within a few dB across the whole travel (the engine's tests measure
// it), and a quiet signal, which the clipper leaves alone, comes up by the fifth that is left (+6 dB at 100%):
// the drawn response rises with it. The clipper is a straight line to full scale and never passes +6 dBFS, so
// Drive at 0 is clean for anything under 0 dBFS and the filter's own saturation is what a hot signal meets next.
inline constexpr double kDriveMaxDb = 30.0;
inline constexpr double kDriveMakeupShare = 0.8;
inline constexpr double kDriveKnee = 1.0;
inline constexpr double kDriveBound = 2.0;

inline double driveGain(double drive01) noexcept HBA_NONBLOCKING {
    return hba::dsp::dbToGain(kDriveMaxDb * std::clamp(drive01, 0.0, 1.0));
}
inline double driveMakeup(double drive01) noexcept HBA_NONBLOCKING {
    return hba::dsp::dbToGain(-kDriveMakeupShare * kDriveMaxDb * std::clamp(drive01, 0.0, 1.0));
}
inline double driveShape(double u) noexcept HBA_NONBLOCKING { return hba::dsp::softClip(u, kDriveKnee, kDriveBound); }

// Where both filters play in both channels (Serial, Parallel), Spread sets a filter's cutoff apart in the two:
// at +100% the left is half an octave below and the right half an octave above (an octave apart). Where each
// filter has a channel to itself (Left/Right, Mid/Side) there is nothing to set apart.
inline constexpr double kSpreadOctaves = 1.0;
constexpr bool sharesChannels(Routing routing) noexcept {
    return routing == Routing::serial || routing == Routing::parallel;
}
inline double channelCutoff(double cutoffHz, double spread, Routing routing, int channel) noexcept HBA_NONBLOCKING {
    if (!sharesChannels(routing) || spread == 0.0)
        return cutoffHz;
    const double octaves = 0.5 * kSpreadOctaves * std::clamp(spread, -1.0, 1.0) * (channel == 0 ? -1.0 : 1.0);
    return std::clamp(cutoffHz * std::exp2(octaves), static_cast<double>(kCutoffMinHz),
                      static_cast<double>(kCutoffMaxHz));
}

// Linked, Filter 2's cutoff moves by the interval Filter 1's has been moved from where it is set: a modulator, a
// macro or the played note on Filter 1 carries Filter 2 with it, and the two keep the interval they were set at.
inline double linkedCutoff(double own2Hz, double played1Hz, double set1Hz) noexcept HBA_NONBLOCKING {
    return std::clamp(own2Hz * played1Hz / std::max(set1Hz, 1.0), static_cast<double>(kCutoffMinHz),
                      static_cast<double>(kCutoffMaxHz));
}

// `set` as it plays: every destination moved by the routes' sums, then Link.
inline Params playedParams(const Params& set, const Matrix::Sums& sums) noexcept HBA_NONBLOCKING {
    Params played = Matrix::apply(set, sums);
    if (set.on(ParamId::link))
        played[ParamId::f2Cutoff] = static_cast<float>(linkedCutoff(static_cast<double>(played[ParamId::f2Cutoff]),
                                                                    static_cast<double>(played[ParamId::f1Cutoff]),
                                                                    static_cast<double>(set[ParamId::f1Cutoff])));
    return played;
}

// How much of each filter Balance leaves: both whole at the centre, one fading out as it leans to the other.
struct Lean {
    double first = 1.0;
    double second = 1.0;
};
constexpr Lean lean(double balance) noexcept {
    const double b = std::clamp(balance, -1.0, 1.0);
    return {std::min(1.0, 1.0 - b), std::min(1.0, 1.0 + b)};
}

// T is a sample (the engine) or a complex gain (the picture). `in` is how much of a filter is in the circuit: its
// On (0..1: the engine fades it) times its lean. x is what the circuit is fed, y1 and y2 what the filters give.

// Serial: what Filter 2 is fed, and what comes out.
template <typename T> constexpr T serialFeed(const T& x, const T& y1, double in1) noexcept {
    return x + in1 * (y1 - x);
}
template <typename T> constexpr T serialOut(const T& feed, const T& y2, double in2) noexcept {
    return feed + in2 * (y2 - feed);
}
// Parallel: the two branches, and the wire when neither filter is on.
template <typename T>
constexpr T parallelOut(const T& x, const T& y1, const T& y2, double in1, double in2, double on1, double on2) noexcept {
    return in1 * y1 + in2 * y2 + ((1.0 - on1) * (1.0 - on2)) * x;
}
// Left/Right and Mid/Side: a filter alone in its channel, which Balance turns down.
template <typename T> constexpr T sideOut(const T& x, const T& y, double on, double leaning) noexcept {
    return leaning * (x + on * (y - x));
}

// The host keeps its original 23 equally spaced Model steps. While an instrument is selected,
// moving that dormant control must not restart the filter or interrupt its tail.
struct FilterChoice {
    int index = 0;
    static constexpr FilterChoice from(int model, int instrument) noexcept {
        return {instrument == 0 ? model : kModelCount + instrument - 1};
    }
    static FilterChoice of(const Params& params, int filter) noexcept HBA_NONBLOCKING {
        return from(params.choice(filterParam(filter, FilterField::model)), params.choice(instrumentParam(filter)));
    }
    constexpr int instrument() const noexcept { return std::max(0, index - kModelCount + 1); }
    constexpr hba::dsp::FilterModel studio() const noexcept { return modelAt(index); }
    constexpr bool operator==(const FilterChoice&) const = default;
};

struct FilterSetting {
    FilterChoice model{modelChoice(hba::dsp::FilterModel::lp24)};
    double cutoffHz = 1000.0; // with Link, before Spread
    double res = 0.0;
    double shape = 0.5;
    double spread = 0.0;
    double pre = 1.0;  // the drive's gain into the clipper
    double post = 1.0; // the drive's makeup times the level
    double on = 1.0;

    // The model's setting in a channel (0 left or mid, 1 right or side).
    hba::dsp::FilterSpec spec(Routing routing, int channel) const noexcept HBA_NONBLOCKING {
        return {model.studio(), channelCutoff(cutoffHz, spread, routing, channel), res, shape, true};
    }
    // What a signal too quiet to clip is scaled by, apart from the model's own response.
    double gain() const noexcept HBA_NONBLOCKING { return pre * post; }
};

struct Circuit {
    Routing routing = Routing::serial;
    std::array<FilterSetting, kFilterCount> filter{};
    Lean lean{};
    double mix = 1.0;
    double inputGain = 1.0;
    double outputGain = 1.0;

    double in(int which) const noexcept HBA_NONBLOCKING {
        return filter[static_cast<std::size_t>(which)].on * (which == 0 ? lean.first : lean.second);
    }

    // From the parameters as played (playedParams: the routes and Link applied).
    static Circuit of(const Params& played) noexcept HBA_NONBLOCKING {
        Circuit c;
        c.routing = static_cast<Routing>(played.choice(ParamId::routing));
        for (int f = 0; f < kFilterCount; ++f) {
            const auto at = [&played, f](FilterField field) noexcept HBA_NONBLOCKING {
                return static_cast<double>(played[filterParam(f, field)]);
            };
            FilterSetting& s = c.filter[static_cast<std::size_t>(f)];
            s.model = FilterChoice::of(played, f);
            s.cutoffHz = at(FilterField::cutoff);
            s.res = std::clamp(at(FilterField::res), 0.0, 1.0);
            s.shape = std::clamp(at(FilterField::shape), 0.0, 1.0);
            s.spread = std::clamp(at(FilterField::spread), -1.0, 1.0);
            const double drive = at(FilterField::drive);
            s.pre = driveGain(drive);
            s.post = driveMakeup(drive) * hba::dsp::dbToGain(at(FilterField::level));
            s.on = played.on(filterParam(f, FilterField::on)) ? 1.0 : 0.0;
        }
        c.lean = dp::lean(static_cast<double>(played[ParamId::balance]));
        c.mix = std::clamp(static_cast<double>(played[ParamId::mix]), 0.0, 1.0);
        c.inputGain = hba::dsp::dbToGain(static_cast<double>(played[ParamId::inputGain]));
        c.outputGain = hba::dsp::dbToGain(static_cast<double>(played[ParamId::outputGain]));
        return c;
    }
};

// What a circuit plays at a frequency, exactly, for a signal under the clipper's knee: each filter's model at the
// rate it runs at (the host's rate times Quality), through the wiring above. Channel 0 is the left (the mid
// under Mid/Side), 1 the right (the side). Not for the audio thread.
class CircuitResponse {
  public:
    using Complex = std::complex<double>;

    CircuitResponse() { set(Circuit{}, 192000.0); }
    CircuitResponse(const Circuit& circuit, double filterRate) { set(circuit, filterRate); }
    CircuitResponse(const CircuitResponse&) = delete; // the coefficients point into rate_
    CircuitResponse& operator=(const CircuitResponse&) = delete;

    void set(const Circuit& circuit, double filterRate) {
        circuit_ = circuit;
        if (rate_.sampleRate != filterRate || !made_) {
            rate_ = hba::dsp::FilterRate::make(filterRate);
            made_ = true;
        }
        for (std::size_t f = 0; f < kFilterCount; ++f)
            for (std::size_t ch = 0; ch < 2; ++ch) {
                const auto& setting = circuit_.filter[f];
                const auto spec = setting.spec(circuit_.routing, static_cast<int>(ch));
                if (const int id = setting.model.instrument()) {
                    instrument_[f][ch].set({id, spec.cutoffHz, setting.res, setting.shape}, filterRate);
                    continue;
                }
                coefs_[f][ch].set(spec, rate_);
                model_[f][ch].set(coefs_[f][ch]);
            }
    }

    const Circuit& circuit() const noexcept { return circuit_; }
    double filterRate() const noexcept { return rate_.sampleRate; }

    // Whether a filter's model has a response to draw (the frequency shifter has none: it is not a filter).
    bool hasResponse(int which) const noexcept {
        const auto model = circuit_.filter[index(which)].model;
        return model.instrument() != 0 || hba::dsp::filterInfo(model.studio()).response;
    }
    // Whether a filter plays in a channel: under Left/Right and Mid/Side each has one of the two.
    bool playsIn(int which, int channel) const noexcept {
        return sharesChannels(circuit_.routing) || (which != 0) == (channel != 0);
    }
    double singsAtHz(int which, int channel) const noexcept {
        const auto& response = model_[index(which)][index(channel)];
        return !circuit_.filter[index(which)].model.instrument() && response.selfOscillates() ? response.singsAtHz()
                                                                                              : 0.0;
    }

    // One filter alone: its drive's and its level's gain times its model's response.
    Complex filter(int which, int channel, double hz) const noexcept {
        const auto f = index(which), ch = index(channel);
        const auto& setting = circuit_.filter[f];
        return setting.gain() * (setting.model.instrument() ? instrument_[f][ch](hz) : model_[f][ch](hz));
    }

    // Where a picture whose points are `step` apart reads one filter at `hz` (hba/dsp/picture_grid.h).
    hba::dsp::PictureRead pictureRead(int which, int channel, double hz, double step) const noexcept {
        const auto f = index(which);
        if (circuit_.filter[f].model.instrument())
            return {hz};
        return model_[f][index(channel)].pictureRead(hz, step);
    }

    // The circuit, from what it is fed to what it gives, before Mix.
    Complex wet(int channel, double hz) const noexcept {
        const Complex x{1.0, 0.0};
        const double on1 = circuit_.filter[0].on, on2 = circuit_.filter[1].on;
        switch (circuit_.routing) {
        case Routing::serial: {
            const Complex feed = serialFeed(x, filter(0, channel, hz), circuit_.in(0));
            return serialOut(feed, filter(1, channel, hz) * feed, circuit_.in(1));
        }
        case Routing::parallel:
            return parallelOut(x, filter(0, channel, hz), filter(1, channel, hz), circuit_.in(0), circuit_.in(1), on1,
                               on2);
        case Routing::leftRight:
        case Routing::midSide:
            break;
        }
        return channel == 0 ? sideOut(x, filter(0, 0, hz), on1, circuit_.lean.first)
                            : sideOut(x, filter(1, 1, hz), on2, circuit_.lean.second);
    }
    // Whether wet() is the whole story in a channel: not when a filter that plays there is the shifter.
    bool drawable(int channel) const noexcept {
        for (int f = 0; f < kFilterCount; ++f)
            if (playsIn(f, channel) && circuit_.filter[index(f)].on > 0.0 && !hasResponse(f))
                return false;
        return true;
    }

    // The plug-in, in to out (the limiter aside): the circuit at Input's gain mixed with the dry, at Output's.
    Complex total(int channel, double hz) const noexcept {
        return circuit_.outputGain * (circuit_.mix * circuit_.inputGain * wet(channel, hz) + (1.0 - circuit_.mix));
    }

  private:
    static constexpr std::size_t index(int i) noexcept { return i <= 0 ? 0u : 1u; }

    Circuit circuit_{};
    hba::dsp::FilterRate rate_{};
    bool made_ = false;
    std::array<std::array<hba::dsp::FilterCoefs, 2>, kFilterCount> coefs_{};
    std::array<std::array<InstrumentResponse, 2>, kFilterCount> instrument_{};
    std::array<std::array<hba::dsp::FilterResponse, 2>, kFilterCount> model_{};
};

} // namespace dp
