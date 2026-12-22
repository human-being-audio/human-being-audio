// SPDX-License-Identifier: GPL-3.0-or-later
// The Motion modulators every product runs the same way, on the shared lane timing (hba/dsp/lane_math.h): a
// length in note values with a feel, a stepped speed, swing and phase, the lane shapes (a drawn curve among
// them), and the lane modes (Sync, Retrig, Envelope with Sustain and Loop, Free and Free R in Hz). One
// parameter (Motion) scales what all of them send, and the matrix reaches their own settings.
//
// A product describes its modulators with a struct of statics, `M`:
//   using Matrix = hba::core::ModMatrix<...>;                     the matrix they are routed through
//   static constexpr int count;                                   how many
//   static constexpr auto& rates = ...;                           their lengths in quarter notes, by Rate index
//   using Field = ModField;                                       the product's field type, used by modParam
//   static constexpr ParamId scale;                               optional: scales every send (Motion; 1 if absent)
//   static constexpr Source source(int mod);                      each modulator's matrix source (for runModulators)
// and its parameters (`Params`) answer on(id) or flag(id), choice(id) and [id].
//
// Nothing here allocates.
#pragma once

#include <hba/core/matrix.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>

#include <array>
#include <cstddef>

namespace hba::core {

template <typename M> using ModConfigs = std::array<hba::dsp::LaneConfig, static_cast<std::size_t>(M::count)>;
template <typename M> using ModPlayback = std::array<hba::dsp::LanePlayback, static_cast<std::size_t>(M::count)>;
template <typename M> using ModCurves = std::array<hba::dsp::Curve, static_cast<std::size_t>(M::count)>;

// The modulators as shared lanes, from the parameters (as set, or as the routes move them).
template <typename M, typename Params> inline ModConfigs<M> modConfigs(const Params& params) noexcept HBA_NONBLOCKING {
    return hba::dsp::laneConfigs<M::count, typename M::Field>(params, M::rates);
}

// A modulator's time as played (what an editor draws its grid, timeline and playhead from).
template <typename M, typename Params>
inline hba::dsp::LaneTime modTime(const Params& params, int mod) noexcept HBA_NONBLOCKING {
    return hba::dsp::resolveLaneTime(modConfigs<M>(params), mod);
}

// The modulators' own settings (phase, depth, rate in Hz, sustain, speed, swing) moved by `sums`.
template <typename M, typename Params>
inline ModConfigs<M> moveModulators(const Params& params,
                                    const typename M::Matrix::Sums& sums) noexcept HBA_NONBLOCKING {
    using Matrix = typename M::Matrix;
    using Field = typename M::Field;
    ModConfigs<M> live = modConfigs<M>(params);
    for (int m = 0; m < M::count; ++m) {
        auto& cfg = live[static_cast<std::size_t>(m)];
        cfg.phaseDeg = hba::dsp::frac(Matrix::moved(params, sums, modParam(m, Field::phase)) / 360.0) * 360.0;
        cfg.depth = Matrix::moved(params, sums, modParam(m, Field::depth));
        cfg.hz = Matrix::moved(params, sums, modParam(m, Field::hz));
        cfg.sustain = Matrix::moved(params, sums, modParam(m, Field::sustain));
        cfg.speed = Matrix::moved(params, sums, modParam(m, Field::speed));
        cfg.swing = Matrix::moved(params, sums, modParam(m, Field::swing));
    }
    return live;
}

// The modulators as they play for `sources`, without evaluating their sends.
template <typename M, typename Params>
inline ModConfigs<M> liveModConfigs(const Params& params, const typename M::Matrix::Routes& routes,
                                    const typename M::Matrix::SourceValues& sources) noexcept HBA_NONBLOCKING {
    return moveModulators<M>(params, M::Matrix::sums(routes, sources));
}

// The matrix's first pass, as an engine runs it every control tick: the routes (with the sources' previous
// values in `sources`) move the modulators' own settings (phase, depth, rate in Hz, sustain, speed, swing) and
// Motion (when M names `scale`, else 1); then each modulator's send at `clock` (its shape times its depth times
// Motion) replaces its source in `sources`. Returns the modulators as they played; `motion` is Motion as played.
template <typename M, typename Params>
inline ModConfigs<M> runModulators(const Params& params, const typename M::Matrix::Routes& routes,
                                   const ModCurves<M>& curves, const hba::dsp::LaneClock& clock,
                                   typename M::Matrix::SourceValues& sources, double& motion,
                                   ModPlayback<M>* playback = nullptr) noexcept HBA_NONBLOCKING {
    using Matrix = typename M::Matrix;
    const auto sums = Matrix::sums(routes, sources);
    ModConfigs<M> live = moveModulators<M>(params, sums);
    if constexpr (requires { M::scale; })
        motion = Matrix::moved(params, sums, M::scale);
    else
        motion = 1.0;
    for (int m = 0; m < M::count; ++m)
        sources[static_cast<std::size_t>(M::source(m))] =
            playback ? (*playback)[static_cast<std::size_t>(m)].send(live, curves, m, clock, motion)
                     : hba::dsp::evaluateLaneSend(live, curves, m, clock, motion);
    return live;
}

template <typename M, typename Params>
inline ModConfigs<M> runModulators(const Params& params, const typename M::Matrix::Routes& routes,
                                   const ModCurves<M>& curves, const hba::dsp::LaneClock& clock,
                                   typename M::Matrix::SourceValues& sources,
                                   ModPlayback<M>* playback = nullptr) noexcept HBA_NONBLOCKING {
    double motion = 1.0;
    return runModulators<M>(params, routes, curves, clock, sources, motion, playback);
}

} // namespace hba::core
