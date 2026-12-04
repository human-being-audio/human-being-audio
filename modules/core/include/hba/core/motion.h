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
//   using Field = ModField;                                      the product's field type, used by modParam
//   static constexpr ParamId scale;                               the parameter scaling every send (Motion)
//   static constexpr Source source(int mod);                      each modulator's matrix source
// and its parameters (`Params`) answer on(id), choice(id) and [id].
//
// The engine plays them and the editor draws them from these functions. Nothing here allocates.
#pragma once

#include <hba/core/matrix.h>
#include <hba/dsp/curve.h>
#include <hba/dsp/lane_math.h>
#include <hba/dsp/nonblocking.h>

#include <array>
#include <cstddef>

namespace hba::core {

template <typename M> using ModConfigs = std::array<hba::dsp::LaneConfig, static_cast<std::size_t>(M::count)>;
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

// The matrix's first pass, as an engine runs it every control tick: the routes (with the sources' previous
// values in `sources`) move the modulators' own settings (phase, depth, rate in Hz, sustain, speed, swing) and
// Motion; then each modulator's send at `clock` (its shape times its depth times Motion) replaces its source in
// `sources`. Returns the modulators as they played; `motion` is Motion as played.
template <typename M, typename Params>
inline ModConfigs<M> runModulators(const Params& params, const typename M::Matrix::Routes& routes,
                                   const ModCurves<M>& curves, const hba::dsp::LaneClock& clock,
                                   typename M::Matrix::SourceValues& sources, double& motion) noexcept HBA_NONBLOCKING {
    using Matrix = typename M::Matrix;
    using Field = typename M::Field;
    ModConfigs<M> live = modConfigs<M>(params);
    const auto sums = Matrix::sums(routes, sources);
    for (int m = 0; m < M::count; ++m) {
        auto& cfg = live[static_cast<std::size_t>(m)];
        cfg.phaseDeg = hba::dsp::frac(Matrix::moved(params, sums, modParam(m, Field::phase)) / 360.0) * 360.0;
        cfg.depth = Matrix::moved(params, sums, modParam(m, Field::depth));
        cfg.hz = Matrix::moved(params, sums, modParam(m, Field::hz));
        cfg.sustain = Matrix::moved(params, sums, modParam(m, Field::sustain));
        cfg.speed = Matrix::moved(params, sums, modParam(m, Field::speed));
        cfg.swing = Matrix::moved(params, sums, modParam(m, Field::swing));
    }
    motion = Matrix::moved(params, sums, M::scale);
    for (int m = 0; m < M::count; ++m)
        sources[static_cast<std::size_t>(M::source(m))] =
            live[static_cast<std::size_t>(m)].on ? hba::dsp::evaluateLaneSend(live, curves, m, clock, motion) : 0.0;
    return live;
}

} // namespace hba::core
