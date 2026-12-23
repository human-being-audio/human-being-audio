// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Procedural synthesis of Nitride's 32 curated, Gibbs-free, octave-mip-mapped 16-frame wavetables.
#include "hl/wavetables.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace hl {

namespace {

constexpr double kPiD = 3.14159265358979323846;
constexpr double kTwoPiD = 6.28318530717958647692;
constexpr int kMaxHarm = 128;

struct Spectrum {
    std::array<double, kMaxHarm + 1> amp{};
    std::array<double, kMaxHarm + 1> phase{};
};

double gauss(double x, double mu, double sigma) {
    const double d = (x - mu) / std::max(0.15, sigma);
    return std::exp(-0.5 * d * d);
}

// Keep the fundamental phase fixed across frames so a fast scan still holds pitch.
Spectrum contrastSpectrum(int family, double t) {
    Spectrum sp{};
    sp.amp[1] = 1.0;
    for (std::size_t k = 2; k <= 64; ++k) {
        const double h = static_cast<double>(k);
        double& a = sp.amp[k];
        double& phase = sp.phase[k];
        switch (family) {
        case 0: // Analog Pure — opposing saws with a sliding cancellation notch
            a = (1.0 - 0.88 * std::cos(kTwoPiD * h * (0.48 - 0.38 * t))) / h;
            break;
        case 1: // Crystal Glass — octave clusters with rising sidebands
            a = (1.0 - t) * gauss(h, 2.0, 0.4) + 0.72 * gauss(h, 4.0 + t, 0.55) +
                t * (0.65 * gauss(h, 9.0, 0.65) + 0.42 * gauss(h, 17.0, 0.8));
            phase = 1.3 * h;
            break;
        case 2: // Tine Electric — hammer travels from the middle towards the bridge
            a = std::sin(kPiD * h * (0.49 - 0.42 * t)) *
                (gauss(h, 3, 1.4) + 0.62 * gauss(h, 7, 0.5) + t * gauss(h, 14, 0.65));
            break;
        case 3: // Hollow Organ — crossfade fifths into upper drawbars
            if (k == 3 || k == 6 || k == 12)
                a = (1.0 - t) * 2.6 / h;
            if (k == 2 || k == 4 || k == 8 || k == 16)
                a = t * std::sqrt(1.6 / h);
            break;
        case 4: // Formant Choir — opening throat, falling second formant
            a = 0.84 * gauss(h, 2.1 + 4.4 * t, 0.85) + 0.45 * gauss(h, 14 - 6 * t, 1.45);
            phase = 1.6 * std::sin(h);
            break;
        case 5: // Brass Horn — an expanding fan of partials under a moving lip resonance
            a = (1.25 + 1.8 * gauss(h, 3 + 8 * t, 2.4)) * std::exp(-h / (2 + 28 * t)) / h;
            break;
        case 6: // Resonant Sweep — linked peaks an octave apart
            a = gauss(h, 2 + 11 * t, 0.9) + 0.52 * gauss(h, 4 + 22 * t, 1.6);
            phase = 0.19 * h * h;
            break;
        case 7: // Digital Glaze — rotate through bit-paired harmonics
            a = (k & 2 ? 1.0 - t : t) * (k & 4 ? -1.0 : 1.0) / std::pow(h, 0.72);
            phase = k & 8 ? kPiD * 0.5 : 0.0;
            break;
        case 8: // Pluck String — two moving nodes, one picked and one damped
            a = 2.1 * std::sin(kPiD * h * (0.08 + 0.34 * t)) * std::sin(kPiD * h * (0.6 - 0.22 * t)) / h;
            break;
        case 9: // Metallic Bell — transfer weight between two sets of prime overtones
            if (k == 2 || k == 5 || k == 13)
                a = (1.0 - t) * std::sqrt(1.7 / h);
            if (k == 7 || k == 11 || k == 23)
                a = t * std::sqrt(4.0 / h);
            phase = h * 0.67;
            break;
        case 10: // Sync Edge — swept harmonic centre with inverted skirts
            a = gauss(h, 2 + 15 * t, 0.95) - 0.44 * gauss(h, 2 + 15 * t, 3.1);
            break;
        case 11: // Woody Reed — vent even harmonics as the bore shortens
            a = (k % 2 ? 1.0 : t * 0.74) * (1.4 / h + 0.46 * gauss(h, 3 + 6 * t, 1.25));
            phase = k % 4 < 2 ? 0.0 : kPiD;
            break;
        case 12: // Sub Fold — odd teeth rise in sequence over the anchored root
            if (k % 2)
                a = 1.5 * std::clamp(6 * t + 1.7 - h * 0.5, 0.0, 1.0) / std::sqrt(h);
            break;
        case 13: // Pulse Lush — narrow pulse passes through a wider, offset pulse
            a = (std::sin(kPiD * h * (0.14 + 0.36 * t)) + 0.76 * std::sin(kPiD * h * (0.65 - 0.21 * t))) / h;
            phase = 0.5 * std::cos(h);
            break;
        case 14: // Transwave Air — diffuse high cloud over a vanishing octave
            a = (k == 2 ? 0.74 * (1 - t) : 0.0) + (0.08 + 0.25 * t) * gauss(h, 10 + 23 * t, 3 + 6 * t);
            phase = 2.4 * h * h;
            break;
        case 15: // Liquid Metal — two sidebands shear away from a fixed carrier
            a = 0.34 * gauss(h, 10, 0.45) + 0.77 * gauss(h, 9 - 7 * t, 0.72) + 0.63 * gauss(h, 11 + 7 * t, 0.72);
            phase = (h - 10) * (0.3 + t);
            break;
        }
    }
    return sp;
}

// Evaluate harmonic amplitudes and phases for (tableIdx, frameIdx 0..15).
Spectrum buildSpectrum(int tableIdx, int frameIdx) {
    Spectrum sp{};
    const double t = static_cast<double>(frameIdx) / static_cast<double>(kWtFrames - 1);

    if (tableIdx >= kTablesPerBank)
        return contrastSpectrum(tableIdx - kTablesPerBank, t);

    switch (tableIdx) {
    case 0: { // Analog Pure: Sine -> Triangle -> Saw -> Square -> Narrow Pulse
        if (t <= 0.333) {
            const double u = t * 3.0;
            sp.amp[1] = 1.0;
            for (int k = 3; k <= 63; k += 2) {
                const double sign = (((k - 1) / 2) & 1) ? -1.0 : 1.0;
                sp.amp[static_cast<std::size_t>(k)] = u * sign / static_cast<double>(k * k);
            }
        } else if (t <= 0.666) {
            const double u = (t - 0.333) * 3.0;
            for (int k = 1; k <= 96; ++k) {
                double tri = 0.0;
                if (k & 1) {
                    const double sign = (((k - 1) / 2) & 1) ? -1.0 : 1.0;
                    tri = sign / static_cast<double>(k * k);
                }
                const double saw = 0.72 / static_cast<double>(k);
                sp.amp[static_cast<std::size_t>(k)] = (1.0 - u) * tri + u * saw;
            }
        } else {
            const double u = (t - 0.666) * 3.0;
            const double pw = 0.50 - 0.34 * u;
            for (int k = 1; k <= 96; ++k) {
                const double saw = 0.72 / static_cast<double>(k);
                const double pulse =
                    (2.0 / (kPiD * static_cast<double>(k))) * std::sin(kPiD * static_cast<double>(k) * pw);
                const double blend = std::min(1.0, u * 1.8);
                sp.amp[static_cast<std::size_t>(k)] = (1.0 - blend) * saw + blend * pulse;
            }
        }
        break;
    }

    case 1: { // Crystal Glass: pure fundamental blooming into crystalline bell partials
        sp.amp[1] = 1.0 - 0.18 * t;
        constexpr std::array<int, 10> kPartials{2, 3, 5, 7, 9, 11, 13, 16, 19, 23};
        for (std::size_t i = 0; i < kPartials.size(); ++i) {
            const int k = kPartials[i];
            const double onset = static_cast<double>(i) / static_cast<double>(kPartials.size() + 1);
            const double env = std::clamp((t - onset * 0.65) / 0.45, 0.0, 1.0);
            sp.amp[static_cast<std::size_t>(k)] = env * (0.48 / std::pow(static_cast<double>(k), 0.72));
            sp.phase[static_cast<std::size_t>(k)] = 0.35 * static_cast<double>(i);
        }
        break;
    }

    case 2: { // Tine Electric: warm electric piano fundamental -> bell tine bark
        sp.amp[1] = 1.0;
        sp.amp[2] = 0.18 + 0.36 * t;
        sp.amp[3] = 0.08 + 0.30 * t;
        sp.amp[4] = 0.04 + 0.16 * t;
        sp.amp[5] = 0.02 + 0.12 * t * t;
        sp.amp[7] = 0.06 + 0.24 * t;
        sp.amp[11] = 0.14 * t * t;
        sp.amp[14] = 0.12 * t * t;
        sp.amp[19] = 0.09 * t * t;
        for (int k = 6; k <= 32; ++k)
            sp.amp[static_cast<std::size_t>(k)] += 0.06 * t * t * gauss(static_cast<double>(k), 6.0 + 10.0 * t, 2.5);
        break;
    }

    case 3: { // Hollow Organ: drawbar registrations morphing flute -> jazz -> full percussive
        constexpr std::array<int, 9> kBars{1, 2, 3, 4, 6, 8, 10, 12, 16};
        for (std::size_t i = 0; i < kBars.size(); ++i) {
            const int k = kBars[i];
            const double wave = 0.5 + 0.5 * std::sin(kPiD * (t * 2.2 - 0.18 * static_cast<double>(i)));
            const double base = (i == 0) ? 1.0 : (i == 2 ? 0.55 * (0.4 + 0.6 * t) : 0.42 * wave * (0.2 + 0.8 * t));
            sp.amp[static_cast<std::size_t>(k)] = base / std::pow(static_cast<double>(k), 0.32);
        }
        break;
    }

    case 4: { // Formant Choir: vocal vowel trajectory oo -> oh -> ah -> eh -> ee
        constexpr std::array<double, 5> kF1{2.0, 3.2, 4.8, 3.6, 2.1};
        constexpr std::array<double, 5> kF2{5.5, 4.6, 7.2, 12.2, 15.2};
        constexpr std::array<double, 5> kF3{15.5, 16.2, 17.5, 18.2, 20.5};
        const double pos = t * 4.0;
        const int i0 = std::clamp(static_cast<int>(pos), 0, 3);
        const double frac = pos - static_cast<double>(i0);
        const double f1 = kF1[static_cast<std::size_t>(i0)] +
                          frac * (kF1[static_cast<std::size_t>(i0 + 1)] - kF1[static_cast<std::size_t>(i0)]);
        const double f2 = kF2[static_cast<std::size_t>(i0)] +
                          frac * (kF2[static_cast<std::size_t>(i0 + 1)] - kF2[static_cast<std::size_t>(i0)]);
        const double f3 = kF3[static_cast<std::size_t>(i0)] +
                          frac * (kF3[static_cast<std::size_t>(i0 + 1)] - kF3[static_cast<std::size_t>(i0)]);
        for (int k = 1; k <= 48; ++k) {
            const double dk = static_cast<double>(k);
            const double form = 1.0 * gauss(dk, f1, 1.35) + 0.72 * gauss(dk, f2, 2.0) + 0.32 * gauss(dk, f3, 2.8);
            sp.amp[static_cast<std::size_t>(k)] = (0.22 / std::pow(dk, 0.75) + 0.95 * form) / std::pow(dk, 0.35);
        }
        break;
    }

    case 5: { // Brass Horn: mellow horn bloom into bright ensemble brass
        const double bright = 2.0 + 34.0 * t * t;
        for (int k = 1; k <= 80; ++k) {
            const double dk = static_cast<double>(k);
            const double roll = 1.0 / std::pow(1.0 + std::pow(dk / bright, 2.2), 0.75);
            const double evenOdd = (k & 1) ? 1.0 : (0.58 + 0.42 * t);
            sp.amp[static_cast<std::size_t>(k)] = (evenOdd * roll) / std::pow(dk, 0.55);
            sp.phase[static_cast<std::size_t>(k)] = 0.12 * dk;
        }
        break;
    }

    case 6: { // Resonant Sweep: classic sweeping wavetable harmonic bandpass peak
        const double peak = 2.0 + 26.0 * t;
        for (int k = 1; k <= 64; ++k) {
            const double dk = static_cast<double>(k);
            const double saw = 0.32 / std::pow(dk, 0.85);
            const double res = 1.15 * gauss(dk, peak, 1.4 + 0.08 * peak);
            sp.amp[static_cast<std::size_t>(k)] = saw + res / std::pow(dk, 0.25);
        }
        break;
    }

    case 7: { // Digital Glaze: shimmering stepped harmonic clusters with bright air edge
        const double center = 3.0 + 18.0 * t;
        sp.amp[1] = 0.85;
        for (int k = 2; k <= 64; ++k) {
            const double dk = static_cast<double>(k);
            const double cluster = ((k % 3 == 0) ? 1.0 : 0.25) * gauss(dk, center, 4.5);
            const double upper = ((k % 4 == 1) ? 0.55 : 0.15) * gauss(dk, center * 1.85, 5.5) * t;
            sp.amp[static_cast<std::size_t>(k)] = (0.14 / dk) + (cluster + upper) / std::pow(dk, 0.30);
            sp.phase[static_cast<std::size_t>(k)] = 0.45 * static_cast<double>(k % 7);
        }
        break;
    }

    case 8: { // Pluck String: pick-position comb zeros sweeping bridge -> neck
        const double pick = 0.08 + 0.40 * t;
        const double damp = 1.15 - 0.55 * t;
        for (int k = 1; k <= 80; ++k) {
            const double dk = static_cast<double>(k);
            const double comb = std::abs(std::sin(kPiD * dk * pick));
            sp.amp[static_cast<std::size_t>(k)] = (0.25 + 0.75 * comb) / std::pow(dk, damp);
        }
        break;
    }

    case 9: { // Metallic Bell: crystalline FM sideband clusters
        sp.amp[1] = 0.90;
        const double idx = 0.4 + 3.4 * t;
        constexpr std::array<int, 12> kBell{2, 3, 4, 6, 7, 9, 11, 14, 17, 21, 26, 31};
        for (std::size_t i = 0; i < kBell.size(); ++i) {
            const int k = kBell[i];
            const double j = std::abs(std::sin(idx * (0.45 + 0.28 * static_cast<double>(i))));
            sp.amp[static_cast<std::size_t>(k)] =
                (0.62 * j * (0.25 + 0.75 * t)) / std::pow(static_cast<double>(k), 0.52);
            sp.phase[static_cast<std::size_t>(k)] = 0.7 * static_cast<double>(i);
        }
        break;
    }

    case 10: { // Sync Edge: band-limited virtual hard-sync ratio sweep 1.0x -> 6.5x
        const double ratio = 1.0 + 5.5 * t;
        for (int k = 1; k <= 80; ++k) {
            const double dk = static_cast<double>(k);
            const double x = dk - ratio;
            const double sinc = (std::abs(x) < 1.0e-5) ? 1.0 : std::sin(kPiD * x) / (kPiD * x);
            const double x2 = dk - 2.0 * ratio;
            const double sinc2 = (std::abs(x2) < 1.0e-5) ? 1.0 : std::sin(kPiD * x2) / (kPiD * x2);
            sp.amp[static_cast<std::size_t>(k)] =
                (0.28 / dk) + (0.85 * std::abs(sinc) + 0.45 * std::abs(sinc2)) / std::pow(dk, 0.35);
        }
        break;
    }

    case 11: { // Woody Reed: clarinet/oboe odd-harmonic dominance with warm bore formant
        const double bore = 3.0 + 9.0 * t;
        for (int k = 1; k <= 64; ++k) {
            const double dk = static_cast<double>(k);
            const double oddW = (k & 1) ? 1.0 : (0.08 + 0.45 * t * t);
            const double form = 0.45 + 0.85 * gauss(dk, bore, 2.2);
            sp.amp[static_cast<std::size_t>(k)] = (oddW * form) / std::pow(dk, 0.82);
        }
        break;
    }

    case 12: { // Sub Fold: pure sub sine folding into rich odd/even bass harmonics
        sp.amp[1] = 1.0;
        const double fold = 0.2 + 4.2 * t;
        for (int k = 2; k <= 40; ++k) {
            const double dk = static_cast<double>(k);
            const double odd = (k & 1) ? 1.0 : 0.42;
            const double env = std::exp(-0.5 * std::pow((dk - fold * 2.2) / (1.5 + 1.4 * fold), 2.0));
            sp.amp[static_cast<std::size_t>(k)] = t * odd * (0.35 / dk + 0.72 * env / std::pow(dk, 0.55));
        }
        break;
    }

    case 13: { // Pulse Lush: variable pulse width from 50% hollow square to 6% bright reed pulse
        const double pw = 0.50 - 0.44 * t;
        for (int k = 1; k <= 96; ++k) {
            const double dk = static_cast<double>(k);
            sp.amp[static_cast<std::size_t>(k)] = (2.0 / (kPiD * dk)) * std::sin(kPiD * dk * pw);
        }
        break;
    }

    case 14: { // Transwave Air: three drifting harmonic constellations for evolving pads
        const double p1 = 2.0 + 6.0 * t;
        const double p2 = 14.0 - 8.0 * t;
        const double p3 = 8.0 + 16.0 * std::sin(kPiD * t);
        sp.amp[1] = 0.78;
        for (int k = 2; k <= 64; ++k) {
            const double dk = static_cast<double>(k);
            const double a = 0.85 * gauss(dk, p1, 1.8) + 0.65 * gauss(dk, p2, 2.4) + 0.50 * gauss(dk, p3, 3.2);
            sp.amp[static_cast<std::size_t>(k)] = (0.12 / dk) + a / std::pow(dk, 0.42);
            sp.phase[static_cast<std::size_t>(k)] = 0.25 * dk * t;
        }
        break;
    }

    case 15:
    default: { // Liquid Metal: opposing dual harmonic combs with phase-shifted metallic sheen
        const double c1 = 3.0 + 14.0 * t;
        const double c2 = 22.0 - 12.0 * t;
        sp.amp[1] = 0.82;
        for (int k = 2; k <= 80; ++k) {
            const double dk = static_cast<double>(k);
            const double notch = std::abs(std::cos(kPiD * dk * (0.12 + 0.23 * t)));
            const double peaks = 0.90 * gauss(dk, c1, 2.2) + 0.75 * gauss(dk, c2, 3.0);
            sp.amp[static_cast<std::size_t>(k)] =
                ((0.22 / std::pow(dk, 0.75)) + peaks / std::pow(dk, 0.35)) * (0.35 + 0.65 * notch);
            sp.phase[static_cast<std::size_t>(k)] = 0.62 * static_cast<double>(k % 5) + 1.5 * t;
        }
        break;
    }
    }

    return sp;
}

std::unique_ptr<WavetableBank> buildWavetableBank() {
    auto bank = std::make_unique<WavetableBank>();
    // Precompute base unit-circle steps for exact trigonometric recurrence per sample (avoids ~16M sin() calls).
    std::array<double, kWtSamples> cosBase{};
    std::array<double, kWtSamples> sinBase{};
    for (int n = 0; n < kWtSamples; ++n) {
        const double theta = kTwoPiD * static_cast<double>(n) / static_cast<double>(kWtSamples);
        cosBase[static_cast<std::size_t>(n)] = std::cos(theta);
        sinBase[static_cast<std::size_t>(n)] = std::sin(theta);
    }

    for (int ti = 0; ti < kWavetableCount; ++ti) {
        for (int fi = 0; fi < kWtFrames; ++fi) {
            const Spectrum sp = buildSpectrum(ti, fi);

            // Precompute complex harmonic coefficients a_k * cos(phi_k) and a_k * sin(phi_k).
            std::array<double, kMaxHarm + 1> aCos{};
            std::array<double, kMaxHarm + 1> aSin{};
            int activeMaxH = 1;
            for (int k = 1; k <= kMaxHarm; ++k) {
                const double a = sp.amp[static_cast<std::size_t>(k)];
                if (std::abs(a) < 1.0e-7)
                    continue;
                aCos[static_cast<std::size_t>(k)] = a * std::cos(sp.phase[static_cast<std::size_t>(k)]);
                aSin[static_cast<std::size_t>(k)] = a * std::sin(sp.phase[static_cast<std::size_t>(k)]);
                activeMaxH = k;
            }

            // Render mip 0 first to determine RMS scale for uniform loudness across tables and frames.
            double refRms = 1.0;
            for (int mi = 0; mi < kWtMips; ++mi) {
                const int maxH = std::max(1, kMaxHarm >> mi);
                const int loopMax = std::min(maxH, activeMaxH);

                // Lanczos sigma window weights for this mip level.
                std::array<double, kMaxHarm + 1> wCos{};
                std::array<double, kMaxHarm + 1> wSin{};
                for (int k = 1; k <= loopMax; ++k) {
                    double sigma = 1.0;
                    if (maxH > 2) {
                        const double x = kPiD * static_cast<double>(k) / static_cast<double>(maxH + 1);
                        sigma = std::sin(x) / x;
                    }
                    wCos[static_cast<std::size_t>(k)] = aCos[static_cast<std::size_t>(k)] * sigma;
                    wSin[static_cast<std::size_t>(k)] = aSin[static_cast<std::size_t>(k)] * sigma;
                }

                std::array<double, kWtSamples> buf{};
                double sumSq = 0.0;
                for (int n = 0; n < kWtSamples; ++n) {
                    const double c1 = cosBase[static_cast<std::size_t>(n)];
                    const double s1 = sinBase[static_cast<std::size_t>(n)];
                    double ck = c1;
                    double sk = s1;
                    double acc = 0.0;
                    for (int k = 1; k <= loopMax; ++k) {
                        // sin(k*theta + phi) = sin(k*theta)*cos(phi) + cos(k*theta)*sin(phi)
                        acc += sk * wCos[static_cast<std::size_t>(k)] + ck * wSin[static_cast<std::size_t>(k)];
                        const double nextC = ck * c1 - sk * s1;
                        sk = sk * c1 + ck * s1;
                        ck = nextC;
                    }
                    buf[static_cast<std::size_t>(n)] = acc;
                    sumSq += acc * acc;
                }
                const double rms = std::sqrt(sumSq / static_cast<double>(kWtSamples));
                if (mi == 0)
                    refRms = std::max(1.0e-4, rms);
                // Preserve natural harmonic thinning on upper octaves while preventing amplitude spikes.
                const double targetRms = 0.50;
                const double scale = targetRms / std::max(refRms, rms * 0.85);
                auto& dst = bank->tables[static_cast<std::size_t>(ti)]
                                .frames[static_cast<std::size_t>(fi)]
                                .mips[static_cast<std::size_t>(mi)]
                                .data;
                double peak = 0.0;
                for (int n = 0; n < kWtSamples; ++n) {
                    const double v = buf[static_cast<std::size_t>(n)] * scale;
                    peak = std::max(peak, std::abs(v));
                    dst[static_cast<std::size_t>(n)] = static_cast<float>(v);
                }
                if (peak > 1.25) {
                    const float norm = static_cast<float>(1.25 / peak);
                    for (int n = 0; n < kWtSamples; ++n)
                        dst[static_cast<std::size_t>(n)] *= norm;
                }
            }
        }
    }
    return bank;
}

// Osc B's mean over whole cycles, and what its feedback reads as the last of them ends.
struct SettledCycles {
    double mean = 0.0;
    double memory = 0.0;
};

SettledCycles settleOscB(OscBShape shape, double fbAmt, double inc) {
    // A low note's cycle is long enough to measure alone; a high one's holds a few samples, each time elsewhere.
    const int cycles = std::max(1, static_cast<int>(std::ceil(100.0 * inc)));
    OscBMemory memory;
    // A quarter cycle settles the feedback before the first wrap.
    double phase = 0.75;
    double sum = 0.0;
    double total = 0.0;
    for (int wraps = 0;;) {
        phase = wrapPhase01(phase + inc);
        const double x = oscBSample(memory, shape, phase, inc, fbAmt);
        if (phase >= inc) {
            sum += inc * x;
            continue;
        }
        if (wraps > 0)
            total += sum + (inc - phase) * x;
        if (wraps++ == cycles)
            return {total / cycles, 0.5 * (memory.prev1 + memory.prev2)};
        sum = phase * x;
    }
}

std::unique_ptr<OscBSettled> measureOscBSettled() {
    auto settled = std::make_unique<OscBSettled>();
    for (std::size_t s = 0; s < settled->mean.size(); ++s) {
        const auto shape = static_cast<OscBShape>(s);
        if (!oscBReadsItself(shape, 1.0))
            continue;
        for (int f = 0; f < OscBSettled::kFeedbacks; ++f) {
            for (int i = 0; i < OscBSettled::kIncs; ++i) {
                const auto cell = settleOscB(shape, OscBSettled::feedbackAt(f), OscBSettled::incAt(i));
                settled->mean[s][static_cast<std::size_t>(f)][static_cast<std::size_t>(i)] =
                    static_cast<float>(cell.mean);
                settled->memory[s][static_cast<std::size_t>(f)][static_cast<std::size_t>(i)] =
                    static_cast<float>(cell.memory);
            }
        }
    }
    return settled;
}

} // namespace

const OscBSettled& oscBSettled() {
    static const std::unique_ptr<OscBSettled> settled = measureOscBSettled();
    return *settled;
}

const WavetableBank& wavetableBank() {
    static const std::unique_ptr<WavetableBank> bank = buildWavetableBank();
    return *bank;
}

} // namespace hl
