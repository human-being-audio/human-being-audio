// SPDX-License-Identifier: GPL-3.0-or-later
// Shared real-time Wave Digital Filter (WDF) and physical ferromagnetic hysteresis primitives:
//   - Compile-time WDF one-ports (Resistor, Capacitor, Inductor, ResistiveVoltageSource) and
//     scattering adaptors (PolarityInverter, SeriesAdaptor, ParallelAdaptor, RTypeAdaptor<N>).
//   - JilesAthertonCore: solves the Jiles-Atherton (1986) / Chowdhury (DAFx-19) ferromagnetic
//     hysteresis differential equation with exact Langevin Taylor continuation, delta_M passivity
//     guard, and adaptive midpoint RK2 integration.
//   - TapeHeadWdf: couples a WDF head-inductance/impedance front-end to JilesAthertonCore with
//     DC bias asymmetry and calibrated Ferric, Chrome, Metal, and Worn oxide formulations.
//
// Zero-allocation on all audio-path methods and [[clang::nonblocking]] clean.
#pragma once

#include <hba/dsp/control.h>
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace hba::dsp::wdf {

// -----------------------------------------------------------------------------
// Compile-time Wave Digital Filter one-ports and scattering adaptors
// -----------------------------------------------------------------------------

class Resistor {
  public:
    explicit constexpr Resistor(double resistance = 1.0) noexcept : r_(resistance > 1.0e-12 ? resistance : 1.0e-12) {}

    void setResistance(double resistance) noexcept HBA_NONBLOCKING {
        r_ = std::isfinite(resistance) && resistance > 1.0e-12 ? resistance : 1.0e-12;
    }
    constexpr double portResistance() const noexcept HBA_NONBLOCKING { return r_; }
    constexpr double portConductance() const noexcept HBA_NONBLOCKING { return 1.0 / r_; }

    void incident(double a) noexcept HBA_NONBLOCKING { a_ = a; }
    constexpr double reflected() const noexcept HBA_NONBLOCKING { return 0.0; }
    constexpr double voltage() const noexcept HBA_NONBLOCKING { return 0.5 * a_; }
    constexpr double current() const noexcept HBA_NONBLOCKING { return 0.5 * a_ / r_; }
    void reset() noexcept HBA_NONBLOCKING { a_ = 0.0; }

  private:
    double r_ = 1.0;
    double a_ = 0.0;
};

class Capacitor {
  public:
    void prepare(double capacitance, double sampleRate) noexcept HBA_NONBLOCKING {
        const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        const double c = std::isfinite(capacitance) && capacitance > 1.0e-15 ? capacitance : 1.0e-9;
        r_ = 1.0 / (2.0 * sr * c);
        reset();
    }

    constexpr double portResistance() const noexcept HBA_NONBLOCKING { return r_; }
    constexpr double portConductance() const noexcept HBA_NONBLOCKING { return 1.0 / r_; }

    void incident(double a) noexcept HBA_NONBLOCKING {
        a_ = a;
        z_ = a;
    }
    constexpr double reflected() const noexcept HBA_NONBLOCKING { return z_; }
    constexpr double voltage() const noexcept HBA_NONBLOCKING { return 0.5 * (a_ + z_); }
    constexpr double current() const noexcept HBA_NONBLOCKING { return 0.5 * (a_ - z_) / r_; }
    void reset() noexcept HBA_NONBLOCKING {
        a_ = 0.0;
        z_ = 0.0;
    }

  private:
    double r_ = 1.0;
    double a_ = 0.0;
    double z_ = 0.0;
};

class Inductor {
  public:
    void prepare(double inductance, double sampleRate) noexcept HBA_NONBLOCKING {
        const double sr = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        const double l = std::isfinite(inductance) && inductance > 1.0e-15 ? inductance : 1.0e-3;
        r_ = 2.0 * sr * l;
        reset();
    }

    constexpr double portResistance() const noexcept HBA_NONBLOCKING { return r_; }
    constexpr double portConductance() const noexcept HBA_NONBLOCKING { return 1.0 / r_; }

    void incident(double a) noexcept HBA_NONBLOCKING {
        a_ = a;
        z_ = a;
    }
    constexpr double reflected() const noexcept HBA_NONBLOCKING { return -z_; }
    constexpr double voltage() const noexcept HBA_NONBLOCKING { return 0.5 * (a_ - z_); }
    constexpr double current() const noexcept HBA_NONBLOCKING { return 0.5 * (a_ + z_) / r_; }
    void reset() noexcept HBA_NONBLOCKING {
        a_ = 0.0;
        z_ = 0.0;
    }

  private:
    double r_ = 1.0;
    double a_ = 0.0;
    double z_ = 0.0;
};

class ResistiveVoltageSource {
  public:
    explicit constexpr ResistiveVoltageSource(double resistance = 1.0) noexcept
        : r_(resistance > 1.0e-12 ? resistance : 1.0e-12) {}

    void setResistance(double resistance) noexcept HBA_NONBLOCKING {
        r_ = std::isfinite(resistance) && resistance > 1.0e-12 ? resistance : 1.0e-12;
    }
    void setVoltage(double v) noexcept HBA_NONBLOCKING { vs_ = std::isfinite(v) ? v : 0.0; }
    constexpr double portResistance() const noexcept HBA_NONBLOCKING { return r_; }
    constexpr double portConductance() const noexcept HBA_NONBLOCKING { return 1.0 / r_; }

    void incident(double a) noexcept HBA_NONBLOCKING { a_ = a; }
    constexpr double reflected() const noexcept HBA_NONBLOCKING { return vs_; }
    constexpr double voltage() const noexcept HBA_NONBLOCKING { return 0.5 * (a_ + vs_); }
    constexpr double current() const noexcept HBA_NONBLOCKING { return 0.5 * (a_ - vs_) / r_; }
    void reset() noexcept HBA_NONBLOCKING {
        vs_ = 0.0;
        a_ = 0.0;
    }

  private:
    double r_ = 1.0;
    double vs_ = 0.0;
    double a_ = 0.0;
};

template <class Child> class PolarityInverter {
  public:
    explicit PolarityInverter(Child& child) noexcept : child_(&child) {}

    double portResistance() const noexcept HBA_NONBLOCKING { return child_->portResistance(); }
    double portConductance() const noexcept HBA_NONBLOCKING { return child_->portConductance(); }
    double reflected() noexcept HBA_NONBLOCKING { return -child_->reflected(); }
    void incident(double a) noexcept HBA_NONBLOCKING { child_->incident(-a); }

  private:
    Child* child_;
};

template <class Port1, class Port2> class SeriesAdaptor {
  public:
    SeriesAdaptor(Port1& p1, Port2& p2) noexcept : p1_(&p1), p2_(&p2) { updateImpedance(); }

    void updateImpedance() noexcept HBA_NONBLOCKING {
        const double r1 = p1_->portResistance();
        const double r2 = p2_->portResistance();
        rp_ = r1 + r2;
        gamma1_ = r1 / rp_;
    }

    double portResistance() const noexcept HBA_NONBLOCKING { return rp_; }
    double portConductance() const noexcept HBA_NONBLOCKING { return 1.0 / rp_; }

    double reflected() noexcept HBA_NONBLOCKING {
        b1_ = p1_->reflected();
        b2_ = p2_->reflected();
        bp_ = -(b1_ + b2_);
        return bp_;
    }

    void incident(double a) noexcept HBA_NONBLOCKING {
        const double sum = a + b1_ + b2_;
        p1_->incident(b1_ - gamma1_ * sum);
        p2_->incident(b2_ - (1.0 - gamma1_) * sum);
    }

  private:
    Port1* p1_;
    Port2* p2_;
    double rp_ = 2.0;
    double gamma1_ = 0.5;
    double b1_ = 0.0;
    double b2_ = 0.0;
    double bp_ = 0.0;
};

template <class Port1, class Port2> class ParallelAdaptor {
  public:
    ParallelAdaptor(Port1& p1, Port2& p2) noexcept : p1_(&p1), p2_(&p2) { updateImpedance(); }

    void updateImpedance() noexcept HBA_NONBLOCKING {
        const double g1 = p1_->portConductance();
        const double g2 = p2_->portConductance();
        const double gp = g1 + g2;
        rp_ = 1.0 / gp;
        gamma1_ = g1 / gp;
    }

    double portResistance() const noexcept HBA_NONBLOCKING { return rp_; }
    double portConductance() const noexcept HBA_NONBLOCKING { return 1.0 / rp_; }

    double reflected() noexcept HBA_NONBLOCKING {
        b1_ = p1_->reflected();
        b2_ = p2_->reflected();
        bp_ = gamma1_ * b1_ + (1.0 - gamma1_) * b2_;
        return bp_;
    }

    void incident(double a) noexcept HBA_NONBLOCKING {
        const double v2 = a + bp_;
        p1_->incident(v2 - b1_);
        p2_->incident(v2 - b2_);
    }

  private:
    Port1* p1_;
    Port2* p2_;
    double rp_ = 0.5;
    double gamma1_ = 0.5;
    double b1_ = 0.0;
    double b2_ = 0.0;
    double bp_ = 0.0;
};

// General N-port R-Type scattering adaptor (Werner et al.): b = S * a for arbitrary non-series-parallel
// topologies (e.g., bridged-T, head-gap RLC networks, or skin-impedance turret bridges).
template <std::size_t N> struct RTypeAdaptor {
    std::array<std::array<double, N>, N> S{};
    std::array<double, N> portR{};

    std::array<double, N> scatter(const std::array<double, N>& a) const noexcept HBA_NONBLOCKING {
        std::array<double, N> b{};
        for (std::size_t i = 0; i < N; ++i) {
            double acc = 0.0;
            for (std::size_t j = 0; j < N; ++j)
                acc += S[i][j] * a[j];
            b[i] = acc;
        }
        return b;
    }
};

// -----------------------------------------------------------------------------
// Jiles-Atherton ferromagnetic hysteresis core & WDF magnetic tape head
// -----------------------------------------------------------------------------

enum class TapeFormulation { ferric = 0, chrome = 1, metal = 2, worn = 3 };

struct JilesAthertonParams {
    double a = 0.25;       // Domain wall density / thermal scale
    double alpha = 0.0012; // Mean-field inter-domain coupling
    double c = 0.18;       // Reversible domain-wall bending ratio in [0, 1)
    double k = 0.28;       // Pinning energy (controls coercivity H_c)
    double Ms = 1.0;       // Saturation magnetization
};

inline constexpr JilesAthertonParams formulationParams(TapeFormulation f) noexcept HBA_NONBLOCKING {
    switch (f) {
    case TapeFormulation::ferric:
        return {0.25, 0.0012, 0.18, 0.28, 1.00};
    case TapeFormulation::chrome:
        return {0.20, 0.0009, 0.26, 0.34, 1.05};
    case TapeFormulation::metal:
        return {0.32, 0.0006, 0.34, 0.44, 1.25};
    case TapeFormulation::worn:
        return {0.19, 0.0016, 0.10, 0.22, 0.92};
    }
    return {0.25, 0.0012, 0.18, 0.28, 1.00};
}

// Langevin function L(x) = coth(x) - 1/x, C-infinity smooth through x = 0.
inline double langevin(double x) noexcept HBA_NONBLOCKING {
    const double ax = std::abs(x);
    if (ax < 1.0e-3) {
        const double x2 = x * x;
        return x * (1.0 / 3.0 - x2 * (1.0 / 45.0 - x2 * (2.0 / 945.0)));
    }
    if (ax > 20.0)
        return (x > 0.0 ? 1.0 : -1.0) - 1.0 / x;
    return 1.0 / std::tanh(x) - 1.0 / x;
}

// Exact derivative dL/dx = 1/x^2 - csch^2(x), strictly in (0, 1/3].
inline double langevinDeriv(double x) noexcept HBA_NONBLOCKING {
    const double ax = std::abs(x);
    if (ax < 1.0e-3) {
        const double x2 = x * x;
        return 1.0 / 3.0 - x2 * (1.0 / 15.0 - x2 * (2.0 / 189.0));
    }
    if (ax > 20.0)
        return 1.0 / (x * x);
    const double s = std::sinh(x);
    return 1.0 / (x * x) - 1.0 / (s * s);
}

// Real-time Jiles-Atherton ferromagnetic hysteresis solver (midpoint RK2 with adaptive substepping).
// Guaranteed passive: delta_M guards against unphysical reverse-slope domain switching, and |M| <= Ms.
class JilesAthertonCore {
  public:
    void setParams(const JilesAthertonParams& p) noexcept HBA_NONBLOCKING {
        p_.a = std::max(p.a, 0.04);
        p_.alpha = std::clamp(p.alpha, 0.0, 0.05);
        p_.c = std::clamp(p.c, 0.02, 0.95);
        p_.k = std::max(p.k, 0.05);
        p_.Ms = std::clamp(p.Ms, 0.2, 4.0);
    }

    void reset(double initialH = 0.0, double initialM = 0.0) noexcept HBA_NONBLOCKING {
        H_ = std::isfinite(initialH) ? initialH : 0.0;
        M_ = std::isfinite(initialM) ? std::clamp(initialM, -p_.Ms, p_.Ms) : 0.0;
    }

    // Differential susceptibility dM/dH at (H, M) for field change direction `dir` (+1 or -1).
    double dMdH(double H, double M, double dir) const noexcept HBA_NONBLOCKING {
        const double He = H + p_.alpha * M;
        const double x = He / p_.a;
        const double Man = p_.Ms * langevin(x);
        const double dMan_dHe = (p_.Ms / p_.a) * langevinDeriv(x);
        const double diff = Man - M;
        const double deltaM = (dir * diff > 0.0) ? 1.0 : 0.0;
        const double num = (1.0 - p_.c) * deltaM * diff + p_.c * p_.k * dir * dMan_dHe;
        const double den = p_.k * dir - p_.alpha * num;
        if (std::abs(den) < 1.0e-9)
            return 0.0;
        // Susceptibility dM/dH must remain non-negative for strict passivity.
        const double slope = num / den;
        return std::clamp(slope, 0.0, p_.Ms / (p_.a * 0.15));
    }

    // Advance magnetic state to applied field `targetH` and return normalized magnetization M / Ms.
    double step(double targetH) noexcept HBA_NONBLOCKING {
        const double hClamped = std::isfinite(targetH) ? std::clamp(targetH, -12.0, 12.0) : 0.0;
        const double dH = hClamped - H_;
        if (std::abs(dH) < 1.0e-12)
            return M_ / p_.Ms;

        const double dir = dH >= 0.0 ? 1.0 : -1.0;
        // Adaptive bounded substepping (1..4 steps) keeps RK2 accurate even on fast full-scale transients.
        const int substeps = std::abs(dH) > 0.45 ? 4 : (std::abs(dH) > 0.15 ? 2 : 1);
        const double stepH = dH / static_cast<double>(substeps);
        double h = H_;
        double m = M_;
        for (int s = 0; s < substeps; ++s) {
            const double k1 = dMdH(h, m, dir);
            const double hMid = h + 0.5 * stepH;
            const double mMid = std::clamp(m + 0.5 * stepH * k1, -p_.Ms, p_.Ms);
            const double k2 = dMdH(hMid, mMid, dir);
            h += stepH;
            m = std::clamp(m + stepH * k2, -p_.Ms, p_.Ms);
        }
        H_ = hClamped;
        M_ = m;
        return M_ / p_.Ms;
    }

    double fieldH() const noexcept HBA_NONBLOCKING { return H_; }
    double magnetizationM() const noexcept HBA_NONBLOCKING { return M_; }
    double normalizedM() const noexcept HBA_NONBLOCKING { return M_ / p_.Ms; }
    const JilesAthertonParams& params() const noexcept HBA_NONBLOCKING { return p_; }

  private:
    JilesAthertonParams p_{};
    double H_ = 0.0;
    double M_ = 0.0;
};

// Complete WDF-coupled magnetic tape head stage:
//   Input signal -> ResistiveVoltageSource -> Series(R_head, L_head) -> Parallel(C_gap, R_load)
//   drives the magnetic field H(t) into JilesAthertonCore with DC bias offset and DC-blocked output.
class TapeHeadWdf {
  public:
    void prepare(double sampleRate) noexcept HBA_NONBLOCKING {
        sr_ = std::isfinite(sampleRate) ? std::max(sampleRate, 8000.0) : 48000.0;
        // Nominal 15 IPS record-head RLC voicing (~18 kHz gap capacitance rolloff, mild head inductance)
        src_.setResistance(1000.0);
        loadR_.setResistance(4700.0);
        headL_.prepare(0.0045, sr_);
        gapC_.prepare(1.4e-9, sr_);
        dcCoef_ = onePoleCoef(0.018, 1.0 / sr_);
        reset();
    }

    void setFormulation(TapeFormulation f) noexcept HBA_NONBLOCKING {
        core_.setParams(formulationParams(f));
        switch (f) {
        case TapeFormulation::ferric:
            formTrim_ = 1.00;
            break;
        case TapeFormulation::chrome:
            formTrim_ = 0.96;
            break;
        case TapeFormulation::metal:
            formTrim_ = 1.18;
            break;
        case TapeFormulation::worn:
            formTrim_ = 0.72;
            break;
        }
    }
    void setParams(const JilesAthertonParams& p) noexcept HBA_NONBLOCKING { core_.setParams(p); }

    void reset() noexcept HBA_NONBLOCKING {
        src_.reset();
        headL_.reset();
        gapC_.reset();
        core_.reset(0.0, 0.0);
        dcState_ = 0.0;
        lastH_ = 0.0;
        lastM_ = 0.0;
    }

    // Process one sample through the WDF head circuit + Jiles-Atherton ferromagnetic core.
    // `drive` >= 0.05 sets magnetic flux excitation; `bias` in [-0.6, +0.6] shifts DC operating point
    // for authentic even-harmonic asymmetry; output is unity-calibrated at low drive and DC-blocked.
    double process(double x, double drive, double bias = 0.0) noexcept HBA_NONBLOCKING {
        const double in = std::isfinite(x) ? x : 0.0;
        const double drv = std::isfinite(drive) ? std::clamp(drive, 0.05, 6.0) : 1.0;
        const double dcBias = std::isfinite(bias) ? std::clamp(bias, -0.6, 0.6) : 0.0;

        // Solve passive WDF record-head circuit: src -> Series(headR, headL) -> Parallel(gapC, loadR)
        src_.setVoltage(in);
        SeriesAdaptor<ResistiveVoltageSource, Inductor> headSeries(src_, headL_);
        ParallelAdaptor<Capacitor, Resistor> gapLoad(gapC_, loadR_);
        const double bHead = headSeries.reflected();
        const double bLoad = gapLoad.reflected();
        const double rHead = headSeries.portResistance();
        const double rLoad = gapLoad.portResistance();
        const double gamma = rHead / (rHead + rLoad);
        const double vNode = gamma * bLoad + (1.0 - gamma) * bHead;
        headSeries.incident(2.0 * vNode - bHead);
        gapLoad.incident(2.0 * vNode - bLoad);

        const double headV = -loadR_.voltage();
        const double H = headV * drv * 1.8 + dcBias;
        const double mNorm = core_.step(H);
        lastH_ = H;
        lastM_ = mNorm;

        // Remove DC bias offset via gentle 1-pole tracker so bias never shifts audio DC.
        dcState_ += dcCoef_ * (mNorm - dcState_);
        const double ac = mNorm - dcState_;
        // Calibrated auto-gain compensation so dry/wet loudness stays tightly matched across drive & formulations.
        const double comp = formTrim_ * 1.12 / (0.16 + 0.94 * drv);
        return ac * comp;
    }

    double lastH() const noexcept HBA_NONBLOCKING { return lastH_; }
    double lastM() const noexcept HBA_NONBLOCKING { return lastM_; }
    const JilesAthertonCore& core() const noexcept HBA_NONBLOCKING { return core_; }

  private:
    double sr_ = 48000.0;
    ResistiveVoltageSource src_{1000.0};
    Resistor loadR_{4700.0};
    Inductor headL_;
    Capacitor gapC_;
    JilesAthertonCore core_;
    double dcCoef_ = 0.001;
    double dcState_ = 0.0;
    double formTrim_ = 1.0;
    double lastH_ = 0.0;
    double lastM_ = 0.0;
};

} // namespace hba::dsp::wdf
