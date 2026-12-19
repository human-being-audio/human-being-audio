// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// 7-stage (14-pole + 14-zero) TPT Cytomic Pole-Zero SVF Lattice with:
//   - Provably passive nonlinear OTA resonance damping (singing Q up to 45)
//   - Per-sample oversampled Audio-Rate Filter FM
//   - Per-stage distributed gain scaling (zero premature internal headroom clipping)
//   - True resonant bandpass Parallel topology
//   - Smooth per-stage bypass for click-free 4P/8P/12P/14P switching
//   - Exact 2-oversampled-sample latency across all DrivePos & Topology modes
#pragma once

#include "fold.h"
#include "pf/cubes.h"
#include "pf/response.h"

#include <hba/dsp/control.h>
#include <hba/dsp/svf.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace pf::dsp {

struct PoleZeroCoefs {
    hba::dsp::SvfCoefs svf{};
    double m0 = 1.0;
    double m1 = 0.0;
    double m2 = 0.0;
    double bpGain = 1.0;

    // The section's coefficients at the oversampled rate, from the formula the editor draws (pf/response.h).
    static PoleZeroCoefs make(const SectionSpec& s, double sampleRate) noexcept HBA_NONBLOCKING {
        const auto r = response::sectionCoefs(s, sampleRate);
        PoleZeroCoefs c;
        c.svf = hba::dsp::SvfCoefs::fromGK(r.g, r.k);
        c.m0 = r.m0;
        c.m1 = r.m1;
        c.m2 = r.m2;
        c.bpGain = r.bpGain;
        return c;
    }
};

class PoleZeroLattice {
public:
  static constexpr int kFixedOsLatency = 2;
  // The Drive from which the serial cascade's stage limiting plays in full.
  static constexpr double kS1FullDrive = 0.05;

  void prepare(double osSampleRate) noexcept HBA_NONBLOCKING {
      for (auto& sat : sat_)
          sat.prepare(osSampleRate);
      exitDc_.prepare(10.0, osSampleRate);
      reset();
  }

  void reset() noexcept HBA_NONBLOCKING {
      for (auto& st : states_)
          st.reset();
      for (auto& sat : sat_)
          sat.reset();
      exitDc_.reset();
      padDelay_ = 0.0;
  }

  using Coefs = std::array<PoleZeroCoefs, kNumStages>;

  double process(double x, const Coefs& coefs, const std::array<double, kNumStages>& stageMix, double activeWeight,
                 Topology topology, double makeup, double drive01, double asym01, FoldType foldType, DrivePos drivePos,
                 double fmScale = 1.0) noexcept HBA_NONBLOCKING {
      std::array<double, 1> io{x};
      processEach<1>({this}, io, {&coefs}, {makeup}, stageMix, activeWeight, topology, drive01, asym01, foldType,
                     drivePos, fmScale);
      return io[0];
  }

  // N lattices, each with its own signal (`io`), coefficients and makeup, through the same settings. They step
  // stage by stage together: each lattice's arithmetic is its own, and its dependency chain runs beside the others'.
  template <std::size_t N>
  static void processEach(const std::array<PoleZeroLattice*, N>& lats, std::array<double, N>& io,
                          const std::array<const Coefs*, N>& coefs, const std::array<double, N>& makeup,
                          const std::array<double, kNumStages>& stageMix, double activeWeight, Topology topology,
                          double drive01, double asym01, FoldType foldType, DrivePos drivePos,
                          double fmScale) noexcept HBA_NONBLOCKING {
      if (drivePos == DrivePos::pre)
          for (std::size_t c = 0; c < N; ++c)
              io[c] = lats[c]->sat_[0].process(io[c], drive01, asym01, foldType);

      const bool hasFm = (fmScale != 1.0);
      // The shapers inside the cascade play a little less drive, by topology (pf/response.h).
      const double betweenDrive = response::shaperDrive(drive01, topology, DrivePos::inter);

      std::array<double, N> out{};
      bool usedTwoSats = false;

      if (topology == Topology::serial) {
          std::array<double, N> stageScale{};
          for (std::size_t c = 0; c < N; ++c)
              stageScale[c] = lats[c]->scaleCache_[0].get(makeup[c], activeWeight);
          // Subtle S1-style inter-stage soft limiting warms hot resonant Z-plane peaks. Its ceiling comes down from
          // far above the signal as Drive leaves 0, so the level never steps as the limiting comes in. The floor
          // keeps that ceiling finite however small Drive is: an infinite one would play NaN.
          const bool s1Limits = drive01 > 0.0;
          const double s1Ceil = (2.8 - 0.9 * std::min(drive01, 1.0)) / std::clamp(drive01 / kS1FullDrive, 1.0e-6, 1.0);
          for (int i = 0; i < kNumStages; ++i) {
              const auto idx = static_cast<std::size_t>(i);
              for (std::size_t c = 0; c < N; ++c)
                  io[c] = lats[c]->tickDipole(*coefs[c], idx, io[c], stageScale[c], stageMix[idx], hasFm, fmScale);
              if (drivePos == DrivePos::inter && (i == 1 || i == 4)) {
                  const std::size_t satIdx = (i == 1) ? 0u : 1u;
                  for (std::size_t c = 0; c < N; ++c)
                      io[c] = lats[c]->sat_[satIdx].process(io[c], betweenDrive, asym01, foldType);
              } else if (s1Limits && (i == 0 || i == 2 || i == 3 || i == 5)) {
                  for (std::size_t c = 0; c < N; ++c)
                      io[c] = hba::dsp::softS1Limit(io[c], s1Ceil);
              }
          }
          usedTwoSats = (drivePos == DrivePos::inter);
          out = io;
      } else if (topology == Topology::parallel) {
          std::array<double, N> evenSum{};
          std::array<double, N> oddSum{};
          const double invSqrtN = 1.0 / std::sqrt(std::max(activeWeight, 1.0));
          for (int i = 0; i < kNumStages; ++i) {
              const auto idx = static_cast<std::size_t>(i);
              const double m = stageMix[idx];
              if (m <= 1.0e-5) {
                  for (std::size_t c = 0; c < N; ++c)
                      lats[c]->states_[idx].reset();
                  continue;
              }
              for (std::size_t c = 0; c < N; ++c) {
                  double v1 = 0.0, v2 = 0.0;
                  lats[c]->tickSvf(*coefs[c], idx, io[c], v1, v2, hasFm, fmScale);
                  const double band = hba::dsp::softGuard((*coefs[c])[idx].bpGain * v1, 2.8, 4.5) * m;
                  if ((i & 1) == 0)
                      evenSum[c] += band;
                  else
                      oddSum[c] += band;
              }
          }
          for (std::size_t c = 0; c < N; ++c) {
              evenSum[c] *= invSqrtN * makeup[c];
              oddSum[c] *= invSqrtN * makeup[c];
              if (drivePos == DrivePos::inter) {
                  evenSum[c] = lats[c]->sat_[0].process(evenSum[c], betweenDrive, asym01, foldType);
                  oddSum[c] = lats[c]->sat_[1].process(oddSum[c], betweenDrive, asym01, foldType);
              }
              out[c] = evenSum[c] - oddSum[c];
          }
      } else {
          // Hybrid: interleaved even/odd twin cascades summed in parallel.
          double evenW = 0.0, oddW = 0.0;
          for (int i = 0; i < kNumStages; ++i) {
              if ((i & 1) == 0)
                  evenW += stageMix[static_cast<std::size_t>(i)];
              else
                  oddW += stageMix[static_cast<std::size_t>(i)];
          }
          std::array<double, N> scaleA{}, scaleB{}, branchA = io, branchB = io;
          for (std::size_t c = 0; c < N; ++c) {
              scaleA[c] = lats[c]->scaleCache_[0].get(makeup[c], evenW);
              scaleB[c] = lats[c]->scaleCache_[1].get(makeup[c], oddW);
          }
          for (int i = 0; i < kNumStages; ++i) {
              const auto idx = static_cast<std::size_t>(i);
              for (std::size_t c = 0; c < N; ++c) {
                  if ((i & 1) == 0) {
                      branchA[c] =
                          lats[c]->tickDipole(*coefs[c], idx, branchA[c], scaleA[c], stageMix[idx], hasFm, fmScale);
                      if (drivePos == DrivePos::inter && i == 2)
                          branchA[c] = lats[c]->sat_[0].process(branchA[c], betweenDrive, asym01, foldType);
                  } else {
                      branchB[c] =
                          lats[c]->tickDipole(*coefs[c], idx, branchB[c], scaleB[c], stageMix[idx], hasFm, fmScale);
                      if (drivePos == DrivePos::inter && i == 3)
                          branchB[c] = lats[c]->sat_[1].process(branchB[c], betweenDrive, asym01, foldType);
                  }
              }
          }
          for (std::size_t c = 0; c < N; ++c)
              out[c] = 0.5 * (branchA[c] + branchB[c]);
      }

      for (std::size_t c = 0; c < N; ++c) {
          auto& lat = *lats[c];
          if (drivePos == DrivePos::post)
              out[c] = lat.sat_[0].process(out[c], drive01, asym01, foldType);

          // Maintain exact 2-oversampled-sample latency across all topologies and drive positions.
          if (!usedTwoSats) {
              const double delayed = lat.padDelay_;
              lat.padDelay_ = out[c];
              out[c] = delayed;
          } else {
              lat.padDelay_ = out[c];
          }

          io[c] = lat.exitDc_.process(out[c]);
      }
  }

private:
  void tickSvf(const Coefs& coefs, std::size_t i, double in, double& v1, double& v2, bool hasFm,
               double fmScale) noexcept HBA_NONBLOCKING {
      const auto& c = coefs[i];
      auto& st = states_[i];
      const double g = hasFm ? std::clamp(c.svf.g * fmScale, 1.0e-4, 4.0) : c.svf.g;
      const double v3 = in - st.ic2;
      const double a1Lin = hasFm ? (1.0 / (1.0 + g * (g + c.svf.k))) : c.svf.a1;
      const double a2Lin = hasFm ? (g * a1Lin) : c.svf.a2;
      const double v1Lin = a1Lin * st.ic1 + a2Lin * v3;

      // Nonlinear OTA damping: strictly linear at normal amplitudes, smoothly adds
      // damping at large resonant excursions so Q -> 45 sings organically and stays
      // provably passive (zero limit cycles, zero blowups).
      const double e = v1Lin * (1.0 / 3.2);
      const double kAdd = 0.28 * (e * e) / (1.0 + e * e);
      const double a1 = 1.0 / (1.0 + g * (g + c.svf.k + kAdd));
      const double a2 = g * a1;
      const double a3 = g * a2;
      v1 = a1 * st.ic1 + a2 * v3;
      v2 = st.ic2 + a2 * st.ic1 + a3 * v3;
      st.ic1 = 2.0 * v1 - st.ic1;
      st.ic2 = 2.0 * v2 - st.ic2;
  }

  double tickDipole(const Coefs& coefs, std::size_t i, double in, double stageScale, double m, bool hasFm,
                    double fmScale) noexcept HBA_NONBLOCKING {
      if (m <= 1.0e-5) {
          states_[i].reset();
          return in;
      }
      double v1 = 0.0, v2 = 0.0;
      tickSvf(coefs, i, in, v1, v2, hasFm, fmScale);
      const auto& c = coefs[i];
      const double y = (c.m0 * in + c.m1 * v1 + c.m2 * v2) * stageScale;
      const double guarded = hba::dsp::softGuard(y, 2.8, 4.5);
      return (1.0 - m) * in + m * guarded;
  }

  // Per-stage makeup root makeup^(1/weight). makeup and stage weights only change at the base rate (makeup every
  // 8th sample), so this memo runs pow() once per change instead of once per oversampled sample.
  struct StageScaleCache {
      double makeup = 1.0;
      double weight = 1.0;
      double scale = 1.0;
      bool valid = false;

      double get(double newMakeup, double newWeight) noexcept HBA_NONBLOCKING {
          if (!valid || newMakeup != makeup || newWeight != weight) {
              makeup = newMakeup;
              weight = newWeight;
              scale = std::pow(std::max(newMakeup, 1.0e-5), 1.0 / std::max(newWeight, 1.0));
              valid = true;
          }
          return scale;
      }
  };

  std::array<hba::dsp::SvfState, kNumStages> states_{};
  std::array<Saturator, 2> sat_{};
  hba::dsp::DcBlocker exitDc_;
  double padDelay_ = 0.0;
  std::array<StageScaleCache, 2> scaleCache_{};
};

}
