// SPDX-License-Identifier: AGPL-3.0-or-later
#include "cn/sculpt.h"

#include <hba/dsp/control.h>
#include <hba/dsp/limiter.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <numeric>

namespace cn {

namespace {

constexpr double kPi = hba::dsp::kPi;
constexpr double kTwoPi = hba::dsp::kTwoPi;

int nextPow2(int n) {
    int p = 1;
    while (p < n && p < kMaxGiantFftSize)
        p <<= 1;
    return p;
}

double deterministicHash(std::uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return static_cast<double>(x & 0x00ffffffu) / static_cast<double>(0x01000000u);
}

void computeSpectrogramHeatmap(const float* left, const float* right, int length, double sampleRate,
                               std::array<std::uint8_t, kSculptHeatCols * kSculptHeatRows>& out,
                               const std::function<bool()>& cancelled = {}) {
    out.fill(0);
    if (length < 256)
        return;
    constexpr int kWin = 512;
    const double sr = std::max(sampleRate, 8000.0);
    std::vector<std::complex<double>> buf(kWin);
    std::array<double, kWin> hann{};
    for (int i = 0; i < kWin; ++i)
        hann[static_cast<std::size_t>(i)] = 0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(i) / kWin);

    std::array<float, kSculptHeatCols * kSculptHeatRows> raw{};
    float maxDb = -90.0f;
    const double minLog = std::log2(40.0);
    const double maxLog = std::log2(std::min(16000.0, 0.45 * sr));

    for (int col = 0; col < kSculptHeatCols; ++col) {
        if (cancelled && cancelled())
            return;
        const double center = (static_cast<double>(col) + 0.5) / static_cast<double>(kSculptHeatCols) * length;
        const int start = static_cast<int>(std::floor(center)) - kWin / 2;
        for (int i = 0; i < kWin; ++i) {
            const int idx = ((start + i) % length + length) % length;
            const double mono = 0.5 * (static_cast<double>(left[idx]) + static_cast<double>(right[idx]));
            buf[static_cast<std::size_t>(i)] = {mono * hann[static_cast<std::size_t>(i)], 0.0};
        }
        complexFft(buf, false);

        for (int row = 0; row < kSculptHeatRows; ++row) {
            const double t0 = static_cast<double>(row) / static_cast<double>(kSculptHeatRows);
            const double t1 = static_cast<double>(row + 1) / static_cast<double>(kSculptHeatRows);
            const double f0 = std::exp2(minLog + t0 * (maxLog - minLog));
            const double f1 = std::exp2(minLog + t1 * (maxLog - minLog));
            const int b0 = std::clamp(static_cast<int>(std::floor(f0 * kWin / sr)), 1, kWin / 2 - 1);
            const int b1 = std::clamp(static_cast<int>(std::ceil(f1 * kWin / sr)), b0 + 1, kWin / 2);
            double power = 0.0;
            for (int b = b0; b < b1; ++b)
                power += std::norm(buf[static_cast<std::size_t>(b)]);
            const double rms = std::sqrt(power / static_cast<double>(std::max(1, b1 - b0))) / static_cast<double>(kWin);
            const float db = static_cast<float>(20.0 * std::log10(std::max(rms, 1.0e-6)));
            raw[static_cast<std::size_t>(col * kSculptHeatRows + row)] = db;
            maxDb = std::max(maxDb, db);
        }
    }

    const float floorDb = maxDb - 54.0f;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const float norm = std::clamp((raw[i] - floorDb) / 54.0f, 0.0f, 1.0f);
        out[i] = static_cast<std::uint8_t>(std::lround(norm * 255.0f));
    }
}

// Converts a real time-domain impulse response to its minimum-phase equivalent via real cepstrum.
// Eliminates comb-filter cancellations when bilinearly morphing adjacent grains in the 6x6 corpus!
void toMinimumPhase(std::vector<double>& ir, const std::function<bool()>& cancelled = {}) {
    const int n = static_cast<int>(ir.size());
    if (n < 16 || (cancelled && cancelled()))
        return;
    const int fftN = nextPow2(n * 2);
    std::vector<std::complex<double>> spec(static_cast<std::size_t>(fftN), {0.0, 0.0});
    for (int i = 0; i < n; ++i)
        spec[static_cast<std::size_t>(i)] = {ir[static_cast<std::size_t>(i)], 0.0};
    complexFft(spec, false, cancelled);
    if (cancelled && cancelled())
        return;

    // Log-magnitude spectrum with clean noise floor AND soft spectral-peak ceiling (+7.5 dB over RMS)
    // so narrow resonant modes ring musically without causing +20 dB volume spikes when sweeping the 2D Corpus Map!
    double sumPow = 0.0;
    for (const auto& c : spec)
        sumPow += std::norm(c);
    const double rmsMag = std::sqrt(sumPow / static_cast<double>(std::max(1, fftN)));
    const double floorMag = std::max(1.0e-9, rmsMag * 1.0e-3);
    const double peakCap = std::max(floorMag * 2.0, rmsMag * 2.4); // ~+7.6 dB max modal crest
    for (auto& c : spec) {
        const double raw = std::max(std::abs(c), floorMag);
        // Smooth tanh compression on spectral peaks above rmsMag so resonances stay natural and level-stable
        const double capped =
            raw <= rmsMag ? raw : rmsMag + (peakCap - rmsMag) * std::tanh((raw - rmsMag) / (peakCap - rmsMag));
        c = {std::log(capped), 0.0};
    }

    // Real cepstrum -> causal Hilbert liftering
    complexFft(spec, true, cancelled);
    if (cancelled && cancelled())
        return;
    spec[0] *= 1.0;
    for (int i = 1; i < fftN / 2; ++i)
        spec[static_cast<std::size_t>(i)] *= 2.0;
    spec[static_cast<std::size_t>(fftN / 2)] *= 1.0;
    for (int i = fftN / 2 + 1; i < fftN; ++i)
        spec[static_cast<std::size_t>(i)] = {0.0, 0.0};

    // Back to complex log-spectrum -> exponentiate -> minimum-phase time impulse
    complexFft(spec, false, cancelled);
    if (cancelled && cancelled())
        return;
    for (auto& c : spec)
        c = std::exp(c);
    complexFft(spec, true, cancelled);
    if (cancelled && cancelled())
        return;

    double energy = 0.0;
    for (int i = 0; i < n; ++i) {
        // Gentle tail taper on last 10% so truncated minimum-phase IR stays click-free
        double taper = 1.0;
        const int tailStart = (n * 9) / 10;
        if (i >= tailStart) {
            const double u = static_cast<double>(i - tailStart) / static_cast<double>(std::max(1, n - tailStart));
            taper = 0.5 + 0.5 * std::cos(kPi * u);
        }
        const double v = spec[static_cast<std::size_t>(i)].real() * taper;
        ir[static_cast<std::size_t>(i)] = v;
        energy += v * v;
    }
    const double invNorm = 1.0 / std::sqrt(std::max(energy, 1.0e-12));
    for (double& v : ir)
        v *= invNorm;
}

// Measures normalized (brightness [0..1], roughness [0..1]) and builds a partitioned CorpusGrain.
CorpusGrain buildPartitionedGrain(const std::vector<double>& irLIn, const std::vector<double>& irRIn, int fftSize,
                                  double sampleRate, float gridXHint, float gridYHint,
                                  const std::function<bool()>& cancelled = {}) {
    if (cancelled && cancelled())
        return {};
    const int partLen = fftSize / 2;
    const int totalIrLen = std::min(static_cast<int>(irLIn.size()), kCorpusPartitions * partLen);
    const int bins = fftSize / 2 + 1;

    std::vector<double> irL(static_cast<std::size_t>(totalIrLen), 0.0);
    std::vector<double> irR(static_cast<std::size_t>(totalIrLen), 0.0);
    for (int i = 0; i < totalIrLen; ++i) {
        irL[static_cast<std::size_t>(i)] = irLIn[static_cast<std::size_t>(i)];
        irR[static_cast<std::size_t>(i)] = i < static_cast<int>(irRIn.size()) ? irRIn[static_cast<std::size_t>(i)]
                                                                              : irLIn[static_cast<std::size_t>(i)];
    }

    // Apply exact cepstral minimum-phase alignment to mono sum, then re-inject subtle stereo phase decorrelation
    // so bilinear interpolation across the 6x6 corpus map NEVER suffers comb-filter energy dips!
    std::vector<double> mono(static_cast<std::size_t>(totalIrLen), 0.0);
    std::vector<double> side(static_cast<std::size_t>(totalIrLen), 0.0);
    for (int i = 0; i < totalIrLen; ++i) {
        mono[static_cast<std::size_t>(i)] = 0.5 * (irL[static_cast<std::size_t>(i)] + irR[static_cast<std::size_t>(i)]);
        side[static_cast<std::size_t>(i)] = 0.5 * (irL[static_cast<std::size_t>(i)] - irR[static_cast<std::size_t>(i)]);
    }
    toMinimumPhase(mono, cancelled);
    if (cancelled && cancelled())
        return {};

    const int measN = nextPow2(std::min(totalIrLen, 4096));
    std::vector<std::complex<double>> measBuf(static_cast<std::size_t>(measN), {0.0, 0.0});
    for (int i = 0; i < std::min(totalIrLen, measN); ++i)
        measBuf[static_cast<std::size_t>(i)] = {mono[static_cast<std::size_t>(i)], 0.0};
    complexFft(measBuf, false);

    double sumMag = 0.0;
    double weightedLogHz = 0.0;
    double sumLogMag = 0.0;
    double sumLinMag = 0.0;
    int validBins = 0;
    for (int b = 1; b < measN / 2; ++b) {
        const double hz = static_cast<double>(b) * sampleRate / static_cast<double>(measN);
        if (hz < 60.0 || hz > 14000.0)
            continue;
        const double m = std::abs(measBuf[static_cast<std::size_t>(b)]);
        sumMag += m;
        weightedLogHz += m * std::log2(hz);
        sumLogMag += std::log(std::max(m, 1.0e-7));
        sumLinMag += m;
        ++validBins;
    }
    const double centroidLog = sumMag > 1.0e-9 ? weightedLogHz / sumMag : std::log2(1000.0);
    const float brightness = static_cast<float>(
        std::clamp((centroidLog - std::log2(180.0)) / (std::log2(8500.0) - std::log2(180.0)), 0.0, 1.0));
    const double geoMean = validBins > 0 ? std::exp(sumLogMag / validBins) : 0.0;
    const double arithMean = validBins > 0 ? sumLinMag / validBins : 1.0;
    const float flatness = static_cast<float>(std::clamp(geoMean / std::max(arithMean, 1.0e-9), 0.0, 1.0));

    // Normalize each corpus grain by pink-weighted spectral RMS (1/f musical balance) so sweeping from
    // dark X=0 to bright X=1 holds consistent musical loudness without narrow-mode volume jumps!
    double pinkEnergy = 0.0;
    double pinkWeightSum = 0.0;
    for (int b = 1; b < measN / 2; ++b) {
        const double hz = static_cast<double>(b) * sampleRate / static_cast<double>(measN);
        if (hz < 60.0 || hz > 14000.0)
            continue;
        const double w = 1.0 / std::max(hz, 120.0);
        pinkEnergy += w * std::norm(measBuf[static_cast<std::size_t>(b)]);
        pinkWeightSum += w;
    }
    const double pinkRms = pinkWeightSum > 0.0 ? std::sqrt(pinkEnergy / pinkWeightSum) : 1.0;

    // Reconstruct stereo minimum-phase IR with smooth stereo width (capped so L/R always remain coherent!)
    double sideEnergy = 0.0;
    for (double v : side)
        sideEnergy += v * v;
    const double sideScale = sideEnergy > 1.0e-12 ? std::min(0.32, 0.25 / std::sqrt(sideEnergy)) : 0.0;
    double totalEnergy = 0.0;
    for (int i = 0; i < totalIrLen; ++i) {
        const double l = mono[static_cast<std::size_t>(i)] + sideScale * side[static_cast<std::size_t>(i)];
        const double r = mono[static_cast<std::size_t>(i)] - sideScale * side[static_cast<std::size_t>(i)];
        irL[static_cast<std::size_t>(i)] = l;
        irR[static_cast<std::size_t>(i)] = r;
        totalEnergy += 0.5 * (l * l + r * r);
    }
    // Blend Parseval energy norm with pink-weighted musical norm for ultra-even gain staging across X & Y
    const double parsevalRms = std::sqrt(std::max(totalEnergy, 1.0e-12));
    const double finalNorm = 0.85 / std::max(0.45 * parsevalRms + 0.55 * pinkRms, 1.0e-6);
    for (int i = 0; i < totalIrLen; ++i) {
        irL[static_cast<std::size_t>(i)] *= finalNorm;
        irR[static_cast<std::size_t>(i)] *= finalNorm;
    }

    CorpusGrain grain;
    grain.fftSize = fftSize;
    grain.bins = bins;
    grain.activePartitions = std::clamp((totalIrLen + partLen - 1) / partLen, 1, kCorpusPartitions);
    grain.brightness = gridXHint >= 0.0f ? gridXHint : brightness;
    grain.roughness = gridYHint >= 0.0f ? gridYHint : flatness;
    grain.energy = 1.0f;

    const std::size_t totalFreq = static_cast<std::size_t>(kCorpusPartitions * bins);
    grain.realL.assign(totalFreq, 0.0f);
    grain.imagL.assign(totalFreq, 0.0f);
    grain.realR.assign(totalFreq, 0.0f);
    grain.imagR.assign(totalFreq, 0.0f);

    // Partitioned FFT (zero-padded to fftSize for exact linear overlap-save/add UPOLS convolution)
    std::vector<std::complex<double>> pBufL(static_cast<std::size_t>(fftSize));
    std::vector<std::complex<double>> pBufR(static_cast<std::size_t>(fftSize));
    for (int p = 0; p < grain.activePartitions; ++p) {
        if (cancelled && cancelled())
            return {};
        std::fill(pBufL.begin(), pBufL.end(), std::complex<double>{0.0, 0.0});
        std::fill(pBufR.begin(), pBufR.end(), std::complex<double>{0.0, 0.0});
        const int base = p * partLen;
        const int count = std::min(partLen, totalIrLen - base);
        for (int i = 0; i < count; ++i) {
            pBufL[static_cast<std::size_t>(i)] = {irL[static_cast<std::size_t>(base + i)], 0.0};
            pBufR[static_cast<std::size_t>(i)] = {irR[static_cast<std::size_t>(base + i)], 0.0};
        }
        complexFft(pBufL, false, cancelled);
        complexFft(pBufR, false, cancelled);
        if (cancelled && cancelled())
            return {};
        const std::size_t offset = static_cast<std::size_t>(p * bins);
        for (int b = 0; b < bins; ++b) {
            grain.realL[offset + static_cast<std::size_t>(b)] =
                static_cast<float>(pBufL[static_cast<std::size_t>(b)].real());
            grain.imagL[offset + static_cast<std::size_t>(b)] =
                static_cast<float>(pBufL[static_cast<std::size_t>(b)].imag());
            grain.realR[offset + static_cast<std::size_t>(b)] =
                static_cast<float>(pBufR[static_cast<std::size_t>(b)].real());
            grain.imagR[offset + static_cast<std::size_t>(b)] =
                static_cast<float>(pBufR[static_cast<std::size_t>(b)].imag());
        }
    }

    const int previewLen = std::min(totalIrLen, static_cast<int>(sampleRate * 0.08));
    float maxWave = 1.0e-5f;
    for (int i = 0; i < kCorpusWavePreview; ++i) {
        const int s = std::clamp((i * previewLen) / kCorpusWavePreview, 0, totalIrLen - 1);
        const float v = static_cast<float>(0.5 * (irL[static_cast<std::size_t>(s)] + irR[static_cast<std::size_t>(s)]));
        grain.wavePreview[static_cast<std::size_t>(i)] = v;
        maxWave = std::max(maxWave, std::abs(v));
    }
    for (float& v : grain.wavePreview)
        v /= maxWave;

    const double minLog = std::log2(40.0);
    const double maxLog = std::log2(std::min(16000.0, 0.45 * sampleRate));
    float maxM = 1.0e-6f;
    for (int i = 0; i < 64; ++i) {
        const double hz = std::exp2(minLog + (static_cast<double>(i) / 63.0) * (maxLog - minLog));
        const int b = std::clamp(static_cast<int>(std::lround(hz * measN / sampleRate)), 1, measN / 2 - 1);
        const float m = static_cast<float>(std::abs(measBuf[static_cast<std::size_t>(b)]));
        grain.magPreview[static_cast<std::size_t>(i)] = m;
        maxM = std::max(maxM, m);
    }
    for (float& v : grain.magPreview)
        v = std::clamp(static_cast<float>(20.0 * std::log10(std::max(v / maxM, 1.0e-3f)) + 48.0f) / 48.0f, 0.0f, 1.0f);

    return grain;
}

} // namespace

namespace {

// The longest butterfly stage whose twiddles are tabled: what a corpus grain's minimum-phase step needs. A longer
// transform (a Sculpt render) steps its later stages' twiddles as it goes.
constexpr std::size_t kTwiddleMaxLen = 32768;

// A stage's twiddles do not depend on the transform's size, so one table serves every size: the stage of half-length
// h reads the h pairs (cos, -sin) starting at pair h, in order.
const double* stageTwiddles() {
    static const std::vector<double> table = [] {
        std::vector<double> t(2 * kTwiddleMaxLen, 0.0);
        for (std::size_t half = 1; half < kTwiddleMaxLen; half <<= 1) {
            for (std::size_t j = 0; j < half; ++j) {
                const double angle = -kPi * static_cast<double>(j) / static_cast<double>(half);
                t[2 * (half + j)] = std::cos(angle);
                t[2 * (half + j) + 1] = std::sin(angle);
            }
        }
        return t;
    }();
    return table.data();
}

} // namespace

void complexFft(std::vector<std::complex<double>>& data, bool inverse, const std::function<bool()>& cancelled) {
    const std::size_t n = data.size();
    if (n <= 1)
        return;

    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(data[i], data[j]);
    }

    // Iterative Cooley-Tukey butterflies. A tabled stage works on the values as pairs of doubles (how a std::complex
    // array is laid out) and carries nothing from one butterfly to the next, about three times as fast as stepping a
    // twiddle through the library's complex multiply. It matters when the plug-in is activated at a new rate: the
    // built-in worlds are 288 grains of up to 1.3 million butterflies each.
    double* const values = reinterpret_cast<double*>(data.data());
    const double* const table = stageTwiddles();
    const double imagSign = inverse ? -1.0 : 1.0;
    for (std::size_t len = 2; len <= n; len <<= 1) {
        if (cancelled && cancelled())
            return;
        const std::size_t half = len >> 1;
        if (len <= kTwiddleMaxLen) {
            const double* const tw = table + 2 * half;
            for (std::size_t i = 0; i < n; i += len) {
                double* const a = values + 2 * i;
                double* const b = a + 2 * half;
                for (std::size_t j = 0; j < half; ++j) {
                    const double wr = tw[2 * j];
                    const double wi = imagSign * tw[2 * j + 1];
                    const double vr = b[2 * j] * wr - b[2 * j + 1] * wi;
                    const double vi = b[2 * j] * wi + b[2 * j + 1] * wr;
                    b[2 * j] = a[2 * j] - vr;
                    b[2 * j + 1] = a[2 * j + 1] - vi;
                    a[2 * j] += vr;
                    a[2 * j + 1] += vi;
                }
            }
            continue;
        }
        const double angle = (inverse ? kTwoPi : -kTwoPi) / static_cast<double>(len);
        const std::complex<double> wLen(std::cos(angle), std::sin(angle));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (std::size_t j = 0; j < half; ++j) {
                const std::complex<double> u = data[i + j];
                const std::complex<double> v = data[i + j + half] * w;
                data[i + j] = u + v;
                data[i + j + half] = u - v;
                w *= wLen;
            }
        }
    }

    if (inverse) {
        const double invN = 1.0 / static_cast<double>(n);
        for (auto& c : data)
            c *= invN;
    }
}

namespace {
inline double sanitizePcm(float v) noexcept {
    return std::isfinite(v) ? std::clamp(static_cast<double>(v), -100.0, 100.0) : 0.0;
}

// Fast 1024-pt spectral centroid (brightness) and flatness (roughness) probe for User WAV candidate sorting.
std::pair<float, float> measureCandidateFeatures(const std::vector<double>& l, const std::vector<double>& r,
                                                 double sampleRate) {
    constexpr int kProbeN = 1024;
    std::vector<std::complex<double>> buf(static_cast<std::size_t>(kProbeN), {0.0, 0.0});
    const int n = std::min<int>(kProbeN, static_cast<int>(l.size()));
    for (int i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(i) / static_cast<double>(kProbeN));
        const double mono = 0.5 * (l[static_cast<std::size_t>(i)] + r[static_cast<std::size_t>(i)]);
        buf[static_cast<std::size_t>(i)] = {mono * w, 0.0};
    }
    complexFft(buf, false);
    const int bins = kProbeN / 2 + 1;
    const double binToHz = sampleRate / static_cast<double>(kProbeN);
    double numC = 0.0, denC = 1.0e-12;
    double logSum = 0.0, linSum = 1.0e-12;
    int flatBins = 0;
    for (int k = 1; k < bins; ++k) {
        const double m = std::abs(buf[static_cast<std::size_t>(k)]);
        const double hz = static_cast<double>(k) * binToHz;
        const double p = m * m;
        numC += hz * p;
        denC += p;
        if (hz >= 120.0 && hz <= 12000.0) {
            logSum += std::log(std::max(m, 1.0e-8));
            linSum += m;
            ++flatBins;
        }
    }
    const double centroidHz = std::clamp(numC / denC, 80.0, 12000.0);
    const float bright = static_cast<float>(
        std::clamp((std::log2(centroidHz) - std::log2(120.0)) / (std::log2(8000.0) - std::log2(120.0)), 0.0, 1.0));
    const double geom = flatBins > 0 ? std::exp(logSum / static_cast<double>(flatBins)) : 0.0;
    const double arith = flatBins > 0 ? (linSum / static_cast<double>(flatBins)) : 1.0;
    const float rough = static_cast<float>(std::clamp(geom / std::max(arith, 1.0e-9), 0.0, 1.0));
    return {bright, rough};
}
} // namespace

SculptSource analyzeSculptSource(const float* left, const float* right, int numSamples, double sampleRate, double bpm,
                                 int bars, std::string label, const std::function<bool()>& cancelled) {
    SculptSource src;
    if (left == nullptr || numSamples < 512 || (cancelled && cancelled()))
        return src;
    const int capped = std::min(numSamples, kMaxGiantFftSize);
    const int fftN = nextPow2(capped);

    src.phraseSamples = capped;
    src.fftSize = fftN;
    src.sampleRate = std::max(sampleRate, 8000.0);
    src.bpm = std::clamp(bpm, 40.0, 260.0);
    src.bars = std::clamp(bars, 1, 4);
    src.label = std::move(label);
    src.origL.resize(static_cast<std::size_t>(capped));
    src.origR.resize(static_cast<std::size_t>(capped));
    const float* rPtr = right != nullptr ? right : left;
    for (int i = 0; i < capped; ++i) {
        src.origL[static_cast<std::size_t>(i)] = static_cast<float>(sanitizePcm(left[i]));
        src.origR[static_cast<std::size_t>(i)] = static_cast<float>(sanitizePcm(rPtr[i]));
    }

    // Smooth 8 ms edge taper on analysis copy to eliminate rectangular boundary ringing in Giant FFT
    const int fadeSamples = std::min(capped / 16, std::max(16, static_cast<int>(src.sampleRate * 0.008)));
    std::vector<std::complex<double>> bufL(static_cast<std::size_t>(fftN), {0.0, 0.0});
    std::vector<std::complex<double>> bufR(static_cast<std::size_t>(fftN), {0.0, 0.0});
    for (int i = 0; i < capped; ++i) {
        double w = 1.0;
        if (i < fadeSamples)
            w = 0.5 - 0.5 * std::cos(kPi * static_cast<double>(i) / fadeSamples);
        else if (i >= capped - fadeSamples)
            w = 0.5 - 0.5 * std::cos(kPi * static_cast<double>(capped - 1 - i) / fadeSamples);
        bufL[static_cast<std::size_t>(i)] = {static_cast<double>(src.origL[static_cast<std::size_t>(i)]) * w, 0.0};
        bufR[static_cast<std::size_t>(i)] = {static_cast<double>(src.origR[static_cast<std::size_t>(i)]) * w, 0.0};
    }

    complexFft(bufL, false, cancelled);
    if (cancelled && cancelled())
        return {};
    complexFft(bufR, false, cancelled);
    if (cancelled && cancelled())
        return {};

    const std::size_t bins = static_cast<std::size_t>(fftN / 2 + 1);
    src.specL.resize(bins);
    src.specR.resize(bins);
    for (std::size_t k = 0; k < bins; ++k) {
        src.specL[k] = {static_cast<float>(bufL[k].real()), static_cast<float>(bufL[k].imag())};
        src.specR[k] = {static_cast<float>(bufR[k].real()), static_cast<float>(bufR[k].imag())};
    }

    computeSpectrogramHeatmap(src.origL.data(), src.origR.data(), capped, src.sampleRate, src.origHeatmap, cancelled);
    if (cancelled && cancelled())
        return {};
    return src;
}

SculptBuffer renderSculptFromSource(const SculptSource& source, SculptMode mode, double delayWarp, double echoRate,
                                    double sculptSpread, double sculptAmpWeight,
                                    const std::function<bool()>& cancelled) {
    SculptBuffer out;
    if (!source.valid())
        return out;

    const int n = source.fftSize;
    const int phraseLen = source.phraseSamples;
    const int bins = n / 2 + 1;
    const double sr = source.sampleRate;
    const double warp = std::clamp(delayWarp, -1.0, 1.0);
    const double spread = std::clamp(sculptSpread, 0.0, 1.0);
    const double ampWeight = std::clamp(sculptAmpWeight, 0.0, 1.0);
    const double echoDiv = std::clamp(echoRate, 1.0, 16.0);

    std::vector<std::complex<double>> outL(static_cast<std::size_t>(n), {0.0, 0.0});
    std::vector<std::complex<double>> outR(static_cast<std::size_t>(n), {0.0, 0.0});

    // Compute per-bin magnitude & smooth local envelope for peak prominence (DAFx 2026 Paper 02)
    std::vector<double> mag(static_cast<std::size_t>(bins), 0.0);
    double maxMag = 1.0e-9;
    for (int k = 0; k < bins; ++k) {
        const auto cl = std::complex<double>(source.specL[static_cast<std::size_t>(k)].real(),
                                             source.specL[static_cast<std::size_t>(k)].imag());
        const auto cr = std::complex<double>(source.specR[static_cast<std::size_t>(k)].real(),
                                             source.specR[static_cast<std::size_t>(k)].imag());
        const double m = 0.5 * (std::abs(cl) + std::abs(cr));
        mag[static_cast<std::size_t>(k)] = m;
        maxMag = std::max(maxMag, m);
    }

    std::vector<double> env(static_cast<std::size_t>(bins), 0.0);
    constexpr int kEnvRadius = 32; // moving-average envelope that peak prominence is measured against
    double runSum = 0.0;
    for (int k = 0; k < std::min(bins, kEnvRadius); ++k)
        runSum += mag[static_cast<std::size_t>(k)];
    for (int k = 0; k < bins; ++k) {
        if (k + kEnvRadius < bins)
            runSum += mag[static_cast<std::size_t>(k + kEnvRadius)];
        if (k - kEnvRadius - 1 >= 0)
            runSum -= mag[static_cast<std::size_t>(k - kEnvRadius - 1)];
        const int width = std::min(bins - 1, k + kEnvRadius) - std::max(0, k - kEnvRadius) + 1;
        env[static_cast<std::size_t>(k)] = runSum / static_cast<double>(std::max(1, width));
    }

    const double minLog = std::log2(40.0);
    const double maxLog = std::log2(std::min(16000.0, 0.45 * sr));
    const double logSpan = std::max(0.1, maxLog - minLog);
    const double binToHz = sr / static_cast<double>(n);

    double accPhaseL = 0.0;
    double accPhaseR = 0.0;
    double smoothRandL = 0.0;
    double smoothRandR = 0.0;
    const double randAlpha = 0.002 + 0.08 * spread * spread;

    struct MarkerCandidate {
        float freqNorm;
        float shiftNorm;
        float strength;
    };
    std::array<MarkerCandidate, 16> bestMarkers{};
    for (auto& m : bestMarkers)
        m = {0.5f, 0.0f, 0.0f};

    const int markerBandStep = std::max(1, bins / 16);

    for (int k = 0; k < bins; ++k) {
        if ((k & 8191) == 0 && cancelled && cancelled())
            return {};

        const auto cl = std::complex<double>(source.specL[static_cast<std::size_t>(k)].real(),
                                             source.specL[static_cast<std::size_t>(k)].imag());
        const auto cr = std::complex<double>(source.specR[static_cast<std::size_t>(k)].real(),
                                             source.specR[static_cast<std::size_t>(k)].imag());
        const double magL = std::abs(cl);
        const double magR = std::abs(cr);
        const double phiL = std::arg(cl);
        const double phiR = std::arg(cr);

        const double hz = std::max(20.0, static_cast<double>(k) * binToHz);
        const double logNorm = std::clamp((std::log2(hz) - minLog) / logSpan, 0.0, 1.0);
        const double m = mag[static_cast<std::size_t>(k)];
        const double e = std::max(env[static_cast<std::size_t>(k)], maxMag * 1.0e-5);
        const double prominence = std::clamp((m / e - 1.0) * 0.25, 0.0, 1.0);

        double newPhiL = phiL;
        double newPhiR = phiR;
        double shiftSamplesVis = 0.0;

        switch (mode) {
        case SculptMode::groupDelay: {
            // Exact continuous phase integration: d(dPhi)/dk = -2*pi*dt(k)/N -> exact group delay dt(k)!
            // Combines frequency-slope macro-dispersion AND DAFx 2026 amplitude-prominence peak reordering!
            const double maxShift = 0.28 * static_cast<double>(phraseLen);
            const double freqTerm = (2.0 * logNorm - 1.0) * (0.25 + 0.75 * spread);
            const double ampTerm = (2.0 * prominence - 0.5) * 1.15;
            const double dtBase = warp * maxShift * ((1.0 - ampWeight) * freqTerm + ampWeight * ampTerm);
            // Subtle opposite stereo dispersion above 140 Hz for 3D temporal widening
            const double stereoFactor = hz > 140.0 ? 0.14 * spread * std::sin(kPi * logNorm) : 0.0;
            const double dtL = dtBase * (1.0 + stereoFactor);
            const double dtR = dtBase * (1.0 - stereoFactor);

            if (k > 0) {
                accPhaseL -= (kTwoPi / static_cast<double>(n)) * dtL;
                accPhaseR -= (kTwoPi / static_cast<double>(n)) * dtR;
            }
            newPhiL = phiL + accPhaseL;
            newPhiR = phiR + accPhaseR;
            shiftSamplesVis = dtBase;
            break;
        }
        case SculptMode::palindrome: {
            // DAFx 2025 Giant-FFT Zero-Phase Autocorrelation Sculpture!
            // Shift center to phraseLen/2 so zero-phase symmetric peak lands cleanly in the middle of the bar.
            const double depth = std::abs(warp);
            const double centerPhase =
                -kTwoPi * static_cast<double>(k) * (0.5 * static_cast<double>(phraseLen)) / static_cast<double>(n);
            const double centeredL = phiL - centerPhase;
            const double centeredR = phiR - centerPhase;
            // Preserve inter-channel phase difference scaled by spread so stereo width blooms cleanly
            const double midPhi =
                std::atan2(std::sin(centeredL) + std::sin(centeredR), std::cos(centeredL) + std::cos(centeredR));
            const double ipdHalf = 0.5 * std::atan2(std::sin(centeredR - centeredL), std::cos(centeredR - centeredL));
            const double targetMid = warp >= 0.0 ? 0.0 : -midPhi; // +warp: zero-phase palindrome; -warp: time mirror!
            const double outMid = midPhi + depth * (targetMid - midPhi);
            const double stereoScale = 1.0 - depth * (1.0 - spread);
            const double disp = (hz > 140.0 ? 0.35 * spread * depth * std::sin(kTwoPi * logNorm * 3.0) : 0.0);
            newPhiL = centerPhase + outMid - ipdHalf * stereoScale + disp;
            newPhiR = centerPhase + outMid + ipdHalf * stereoScale - disp;
            shiftSamplesVis = (warp >= 0.0 ? 1.0 : -1.0) * depth * 0.22 * phraseLen * (logNorm - 0.5);
            break;
        }
        case SculptMode::spectralEcho: {
            // DAFx 2026 Sinusoidal Group-Delay Modulation: exp(j * beta * sin(2*pi*k*T_echo/N))
            // Creates mathematically exact Jacobi-Anger pre- and post-echoes at +/- T_echo = phraseLen / echoDiv!
            const double echoDelay = static_cast<double>(phraseLen) / echoDiv;
            const double beta = std::abs(warp) * (1.1 + 3.8 * ampWeight);
            const double argL = kTwoPi * static_cast<double>(k) * echoDelay / static_cast<double>(n);
            const double stereoPhaseOff = hz > 140.0 ? spread * 0.85 : 0.0;
            const double dPhiL = beta * std::sin(argL);
            const double dPhiR = beta * std::sin(argL + stereoPhaseOff);
            newPhiL = phiL + dPhiL;
            newPhiR = phiR + dPhiR;
            shiftSamplesVis = std::abs(warp) * echoDelay * 0.5 * std::cos(kTwoPi * logNorm * 2.0);
            break;
        }
        case SculptMode::phaseCloud: {
            // DAFx 2025 Giant-FFT Endless Seamless Phase Scatter (preserves exact spectrum!)
            const double depth = std::abs(warp);
            const auto uk = static_cast<std::uint32_t>(k);
            const double rL = (deterministicHash(uk * 2654435761u + 17u) * 2.0 - 1.0) * kPi;
            const double rR = (deterministicHash(uk * 2246822519u + 73u) * 2.0 - 1.0) * kPi;
            smoothRandL += randAlpha * (rL - smoothRandL);
            smoothRandR += randAlpha * (rR - smoothRandR);
            // Blend as angles, so the phase takes the short way round the circle
            const double targetL = (1.0 - spread) * smoothRandL + spread * rL;
            const double targetR = hz > 140.0 ? ((1.0 - spread) * smoothRandR + spread * rR) : targetL;
            const double dL = std::atan2(std::sin(targetL - phiL), std::cos(targetL - phiL));
            const double dR = std::atan2(std::sin(targetR - phiR), std::cos(targetR - phiR));
            newPhiL = phiL + depth * dL;
            newPhiR = phiR + depth * dR;
            shiftSamplesVis = depth * 0.25 * phraseLen * std::sin(targetL);
            break;
        }
        }

        // Preserve DC and Nyquist real-valued
        if (k == 0 || k == n / 2) {
            outL[static_cast<std::size_t>(k)] = {cl.real(), 0.0};
            outR[static_cast<std::size_t>(k)] = {cr.real(), 0.0};
        } else {
            outL[static_cast<std::size_t>(k)] = std::polar(magL, newPhiL);
            outR[static_cast<std::size_t>(k)] = std::polar(magR, newPhiR);
            outL[static_cast<std::size_t>(n - k)] = std::conj(outL[static_cast<std::size_t>(k)]);
            outR[static_cast<std::size_t>(n - k)] = std::conj(outR[static_cast<std::size_t>(k)]);
        }

        const int band = std::clamp(k / markerBandStep, 0, 15);
        const float strength = static_cast<float>(std::clamp(m / std::max(maxMag, 1.0e-9), 0.0, 1.0));
        if (strength > bestMarkers[static_cast<std::size_t>(band)].strength && hz >= 50.0 && hz <= 14000.0) {
            bestMarkers[static_cast<std::size_t>(band)] = {
                static_cast<float>(logNorm),
                static_cast<float>(
                    std::clamp(shiftSamplesVis / std::max(1.0, static_cast<double>(phraseLen)), -0.45, 0.45)),
                strength};
        }
    }

    if (cancelled && cancelled())
        return {};

    complexFft(outL, true, cancelled);
    if (cancelled && cancelled())
        return {};
    complexFft(outR, true, cancelled);
    if (cancelled && cancelled())
        return {};

    // Exact split-half circular wraparound into the bar-locked phrase:
    //  - [0 .. phraseLen-1]           -> direct phrase
    //  - [phraseLen .. midGap-1]      -> positive overflow wraps forward onto 0..
    //  - [midGap .. n-1]              -> negative pre-echo/pre-shift wraps backward onto ..phraseLen-1
    // This eliminates non-power-of-2 modulo seam clicks AND keeps bar-locked pre-echoes sample-exact at any BPM!
    out.left.assign(static_cast<std::size_t>(phraseLen), 0.0f);
    out.right.assign(static_cast<std::size_t>(phraseLen), 0.0f);
    for (int i = 0; i < phraseLen; ++i) {
        out.left[static_cast<std::size_t>(i)] = static_cast<float>(outL[static_cast<std::size_t>(i)].real());
        out.right[static_cast<std::size_t>(i)] = static_cast<float>(outR[static_cast<std::size_t>(i)].real());
    }
    const int extra = n - phraseLen;
    if (extra > 0) {
        const int halfExtra = extra / 2;
        const int midGap = phraseLen + halfExtra;
        const int seamFade = std::min(halfExtra, std::max(16, static_cast<int>(sr * 0.004)));
        for (int i = phraseLen; i < midGap; ++i) {
            const int d = i - phraseLen;
            const int distFromMid = midGap - 1 - i;
            const double w = distFromMid < seamFade
                                 ? (0.5 - 0.5 * std::cos(kPi * static_cast<double>(distFromMid) / seamFade))
                                 : 1.0;
            const int dst = d % phraseLen;
            out.left[static_cast<std::size_t>(dst)] += static_cast<float>(outL[static_cast<std::size_t>(i)].real() * w);
            out.right[static_cast<std::size_t>(dst)] +=
                static_cast<float>(outR[static_cast<std::size_t>(i)].real() * w);
        }
        for (int i = midGap; i < n; ++i) {
            const int d = n - i;
            const int distFromMid = i - midGap;
            const double w = distFromMid < seamFade
                                 ? (0.5 - 0.5 * std::cos(kPi * static_cast<double>(distFromMid) / seamFade))
                                 : 1.0;
            const int rem = d % phraseLen;
            const int dst = rem == 0 ? 0 : (phraseLen - rem);
            out.left[static_cast<std::size_t>(dst)] += static_cast<float>(outL[static_cast<std::size_t>(i)].real() * w);
            out.right[static_cast<std::size_t>(dst)] +=
                static_cast<float>(outR[static_cast<std::size_t>(i)].real() * w);
        }
    }

    // Exact RMS loudness match against original captured phrase (so Palindrome/Cloud never jump or drop in level!)
    double origPow = 0.0;
    double outPow = 0.0;
    for (int i = 0; i < phraseLen; ++i) {
        const double ol = source.origL[static_cast<std::size_t>(i)];
        const double orr = source.origR[static_cast<std::size_t>(i)];
        const double nl = out.left[static_cast<std::size_t>(i)];
        const double nr = out.right[static_cast<std::size_t>(i)];
        origPow += ol * ol + orr * orr;
        outPow += nl * nl + nr * nr;
    }
    const double rmsGain = outPow > 1.0e-12 ? std::clamp(std::sqrt(origPow / outPow), 0.25, 4.0) : 1.0;

    // Apply RMS loudness match + high-knee C^2 linked soft-clip crest guard so studio signals <= -0.7 dBFS
    // stay 100% linear while zero-phase Palindrome spikes at N/2 stay cleanly under 0 dBFS!
    for (int i = 0; i < phraseLen; ++i) {
        double l = static_cast<double>(out.left[static_cast<std::size_t>(i)]) * rmsGain;
        double r = static_cast<double>(out.right[static_cast<std::size_t>(i)]) * rmsGain;
        hba::dsp::softClipLinked(l, r, 0.92, 0.985);
        out.left[static_cast<std::size_t>(i)] = static_cast<float>(l);
        out.right[static_cast<std::size_t>(i)] = static_cast<float>(r);
    }

    out.length = phraseLen;
    out.fftSize = n;
    out.sampleRate = sr;
    out.bpm = source.bpm;
    out.bars = source.bars;
    out.phraseBeats = std::max(0.25, (static_cast<double>(phraseLen) / sr) * (source.bpm / 60.0));
    out.mode = mode;
    out.label = source.label;
    out.origHeatmap = source.origHeatmap;
    computeSpectrogramHeatmap(out.left.data(), out.right.data(), phraseLen, sr, out.sculptHeatmap, cancelled);
    if (cancelled && cancelled())
        return {};

    out.shiftCount = 0;
    for (int i = 0; i < 16; ++i) {
        const auto& m = bestMarkers[static_cast<std::size_t>(i)];
        if (m.strength > 0.02f) {
            out.shifts[static_cast<std::size_t>(out.shiftCount++)] = {(static_cast<float>(i) + 0.5f) / 16.0f,
                                                                      m.freqNorm, m.shiftNorm,
                                                                      std::clamp(m.strength * 2.5f, 0.15f, 1.0f)};
        }
    }
    return out;
}

SculptBuffer sculptStereoPhrase(const float* left, const float* right, int numSamples, double sampleRate, double bpm,
                                int bars, SculptMode mode, double delayWarp, double echoRate, double sculptSpread,
                                double sculptAmpWeight, std::string label, const std::function<bool()>& cancelled) {
    const auto src = analyzeSculptSource(left, right, numSamples, sampleRate, bpm, bars, std::move(label), cancelled);
    if (cancelled && cancelled())
        return {};
    return renderSculptFromSource(src, mode, delayWarp, echoRate, sculptSpread, sculptAmpWeight, cancelled);
}

CorpusBank buildBuiltinCorpus(CorpusWorld world, int fftSize, double sampleRate) {
    CorpusBank bank;
    bank.fftSize = fftSize;
    bank.sampleRate = std::max(sampleRate, 8000.0);
    bank.isUserCorpus = false;
    bank.label = std::string(kCorpusWorldChoices[static_cast<std::size_t>(
        std::clamp(static_cast<int>(world), 0, static_cast<int>(kCorpusWorldChoices.size()) - 1))]);

    const int partLen = fftSize / 2;
    const int irLen = std::min(kCorpusPartitions * partLen, static_cast<int>(std::lround(bank.sampleRate * 0.24)));

    // Each world defines physical modal ratios, decay curve, and noise/dispersion character
    static constexpr std::array<std::array<double, 8>, 8> kWorldRatios{{
        {1.0, 1.59, 2.14, 2.30, 2.65, 2.92, 3.60, 4.58},   // Metals (Kirchhoff plate / bronze bell)
        {1.0, 2.76, 3.98, 5.40, 6.80, 9.20, 11.4, 14.2},   // Woods (marimba / bamboo bar)
        {1.0, 1.48, 2.18, 3.35, 4.20, 5.10, 6.40, 7.80},   // Vocals (formant clusters)
        {1.0, 2.00, 2.756, 4.00, 5.404, 6.72, 8.93, 11.1}, // Glass (wineglass & crystal chime)
        {1.0, 1.31, 1.87, 2.43, 3.19, 4.11, 5.73, 7.29},   // Foley (ceramic / mechanical pings)
        {1.0, 1.13, 1.37, 1.71, 2.09, 2.63, 3.31, 4.19},   // Springs (dispersive tank coils)
        {1.0, 1.50, 2.00, 2.50, 3.00, 4.00, 5.00, 6.00},   // Caverns (harmonic stone chambers)
        {1.0, 1.25, 1.50, 1.875, 2.25, 3.00, 4.50, 6.00},  // Grains (crystalline micro-synth chords)
    }};

    const auto& ratios = kWorldRatios[static_cast<std::size_t>(std::clamp(static_cast<int>(world), 0, 7))];
    std::vector<double> irL(static_cast<std::size_t>(irLen), 0.0);
    std::vector<double> irR(static_cast<std::size_t>(irLen), 0.0);

    for (int gy = 0; gy < kCorpusGridSize; ++gy) {
        const double yNorm = static_cast<double>(gy) / static_cast<double>(kCorpusGridSize - 1);
        for (int gx = 0; gx < kCorpusGridSize; ++gx) {
            const double xNorm = static_cast<double>(gx) / static_cast<double>(kCorpusGridSize - 1);
            std::fill(irL.begin(), irL.end(), 0.0);
            std::fill(irR.begin(), irR.end(), 0.0);

            // Base fundamental spans dark warm (110 Hz) to sparkling upper register (1100 Hz) across X
            const double baseHz = 110.0 * std::exp2(xNorm * 3.25) * (world == CorpusWorld::caverns ? 0.65 : 1.0);
            const double noiseMix = 0.04 + 0.55 * yNorm * yNorm * (world == CorpusWorld::foley ? 1.4 : 1.0);
            const double inharmWarp = 1.0 + 0.28 * yNorm;
            const std::uint32_t seedBase =
                static_cast<std::uint32_t>(static_cast<int>(world) * 1009 + gy * 97 + gx * 13 + 7);

            // Early direct anchor impulse + subtle physical body resonance so bright cells still feel grounded
            // and never vanish into thin air on low-register basslines!
            irL[0] = 0.48;
            irR[0] = 0.48;
            const double bodyHz = 140.0 + 180.0 * xNorm;
            const int bodyLen = std::min(irLen, std::max(64, static_cast<int>(std::lround(bank.sampleRate * 0.04))));
            for (int i = 0; i < bodyLen; ++i) {
                const double t = static_cast<double>(i) / bank.sampleRate;
                const double body = 0.22 * std::exp(-t / 0.018) * std::sin(kTwoPi * bodyHz * t);
                irL[static_cast<std::size_t>(i)] += body;
                irR[static_cast<std::size_t>(i)] += body;
            }

            for (int m = 0; m < 8; ++m) {
                const double modeRatio = std::pow(ratios[static_cast<std::size_t>(m)], inharmWarp);
                const double freqL = std::clamp(baseHz * modeRatio, 55.0, 0.42 * bank.sampleRate);
                const double detune = 1.0 + (0.002 + 0.012 * yNorm) * ((m & 1) ? 1.0 : -1.0);
                const double freqR = std::clamp(freqL * detune, 55.0, 0.42 * bank.sampleRate);
                const double modeAmp = std::pow(0.76 + 0.14 * xNorm, static_cast<double>(m));
                const double decaySec = (0.025 + 0.16 * (1.0 - 0.35 * yNorm)) / (1.0 + 0.38 * m);
                const double ph0L = deterministicHash(seedBase + static_cast<std::uint32_t>(m * 31)) * kTwoPi;
                const double ph0R = deterministicHash(seedBase + static_cast<std::uint32_t>(m * 37 + 5)) * kTwoPi;

                const double chirpRate = world == CorpusWorld::springs ? (1.0 - 0.18 * (m + 1) / 8.0) : 1.0;

                for (int i = 0; i < irLen; ++i) {
                    const double t = static_cast<double>(i) / bank.sampleRate;
                    const double env = std::exp(-t / decaySec);
                    if (env < 1.0e-5)
                        break;
                    const double fScale = 1.0 - (1.0 - chirpRate) * std::min(1.0, t * 8.0);
                    irL[static_cast<std::size_t>(i)] += modeAmp * env * std::sin(kTwoPi * freqL * fScale * t + ph0L);
                    irR[static_cast<std::size_t>(i)] += modeAmp * env * std::sin(kTwoPi * freqR * fScale * t + ph0R);
                }
            }

            // Diffuse / foley micro-texture bursts scaled by Y (Roughness), sample-rate invariant filter cutoff
            double lpL = 0.0;
            double lpR = 0.0;
            const double noiseCutoffHz = std::min(0.42 * bank.sampleRate, 600.0 * std::exp2(xNorm * 4.5));
            const double brightCoef = 1.0 - std::exp(-kTwoPi * noiseCutoffHz / bank.sampleRate);
            const double noiseDecay = 0.02 + 0.12 * (0.4 + 0.6 * yNorm);
            for (int i = 0; i < irLen; ++i) {
                const double t = static_cast<double>(i) / bank.sampleRate;
                const double env = std::exp(-t / noiseDecay);
                const auto ui = static_cast<std::uint32_t>(i);
                const double nL = deterministicHash(seedBase + ui * 7919u + 3u) * 2.0 - 1.0;
                const double nR = deterministicHash(seedBase + ui * 6271u + 11u) * 2.0 - 1.0;
                lpL += brightCoef * (nL - lpL);
                lpR += brightCoef * (nR - lpR);
                const double shapedL = xNorm > 0.5 ? (nL - 0.4 * lpL) : lpL;
                const double shapedR = xNorm > 0.5 ? (nR - 0.4 * lpR) : lpR;
                irL[static_cast<std::size_t>(i)] += noiseMix * env * shapedL;
                irR[static_cast<std::size_t>(i)] += noiseMix * env * shapedR;
            }

            const int cellIdx = gy * kCorpusGridSize + gx;
            bank.cells[static_cast<std::size_t>(cellIdx)] = buildPartitionedGrain(
                irL, irR, fftSize, bank.sampleRate, static_cast<float>(xNorm), static_cast<float>(yNorm));
        }
    }

    return bank;
}

CorpusBank buildUserCorpusFromPcm(const float* left, const float* right, int numSamples, double srcSampleRate,
                                  int fftSize, double targetSampleRate, std::string label,
                                  const std::function<bool()>& cancelled) {
    if (cancelled && cancelled())
        return {};
    if (left == nullptr || numSamples < 256)
        return buildBuiltinCorpus(CorpusWorld::metals, fftSize, targetSampleRate);

    const double srcSr = std::max(srcSampleRate, 8000.0);
    const double dstSr = std::max(targetSampleRate, 8000.0);
    const int resampledLen =
        std::clamp(static_cast<int>(std::lround(static_cast<double>(numSamples) * dstSr / srcSr)), 256, 480000);
    std::vector<double> pcmL(static_cast<std::size_t>(resampledLen), 0.0);
    std::vector<double> pcmR(static_cast<std::size_t>(resampledLen), 0.0);
    for (int i = 0; i < resampledLen; ++i) {
        const double srcPos = static_cast<double>(i) * srcSr / dstSr;
        const int idx0 = std::clamp(static_cast<int>(std::floor(srcPos)), 0, numSamples - 1);
        const int idx1 = std::min(idx0 + 1, numSamples - 1);
        const double frac = srcPos - static_cast<double>(idx0);
        const float* rPtr = right != nullptr ? right : left;
        pcmL[static_cast<std::size_t>(i)] = sanitizePcm(left[idx0]) * (1.0 - frac) + sanitizePcm(left[idx1]) * frac;
        pcmR[static_cast<std::size_t>(i)] = sanitizePcm(rPtr[idx0]) * (1.0 - frac) + sanitizePcm(rPtr[idx1]) * frac;
    }

    const int partLen = fftSize / 2;
    const int grainLen = std::min(kCorpusPartitions * partLen, std::max(512, static_cast<int>(dstSr * 0.22)));
    struct Candidate {
        std::vector<double> l;
        std::vector<double> r;
        float bright = 0.5f;
        float rough = 0.5f;
    };
    std::vector<Candidate> candidates;
    const int numSlices = std::clamp(resampledLen / std::max(256, grainLen / 2), 1, 72);
    const int stride = std::max(1, (resampledLen - std::min(grainLen, resampledLen)) / std::max(1, numSlices - 1));

    for (int s = 0; s < numSlices; ++s) {
        if (cancelled && cancelled())
            return {};
        const int start = std::min(s * stride, std::max(0, resampledLen - 1));
        Candidate c;
        c.l.assign(static_cast<std::size_t>(grainLen), 0.0);
        c.r.assign(static_cast<std::size_t>(grainLen), 0.0);
        double energy = 0.0;
        for (int i = 0; i < grainLen && start + i < resampledLen; ++i) {
            const double w = std::sin(kPi * static_cast<double>(i) / static_cast<double>(grainLen));
            const double vl = pcmL[static_cast<std::size_t>(start + i)] * w;
            const double vr = pcmR[static_cast<std::size_t>(start + i)] * w;
            c.l[static_cast<std::size_t>(i)] = vl;
            c.r[static_cast<std::size_t>(i)] = vr;
            energy += vl * vl + vr * vr;
        }
        if (energy < 1.0e-7 && numSlices > 1)
            continue;
        // Fast 1024-pt spectral centroid/flatness probe (avoids redundant 12-partition cepstrum work!)
        const auto [br, ro] = measureCandidateFeatures(c.l, c.r, dstSr);
        c.bright = br;
        c.rough = ro;
        candidates.push_back(std::move(c));
    }

    if (candidates.empty())
        return buildBuiltinCorpus(CorpusWorld::foley, fftSize, targetSampleRate);

    // Rank-normalize candidate features so they spread cleanly across the entire 6x6 2D map!
    float minB = 1.0f, maxB = 0.0f, minR = 1.0f, maxR = 0.0f;
    for (const auto& c : candidates) {
        minB = std::min(minB, c.bright);
        maxB = std::max(maxB, c.bright);
        minR = std::min(minR, c.rough);
        maxR = std::max(maxR, c.rough);
    }
    const float spanB = std::max(0.01f, maxB - minB);
    const float spanR = std::max(0.01f, maxR - minR);
    for (auto& c : candidates) {
        c.bright = (c.bright - minB) / spanB;
        c.rough = (c.rough - minR) / spanR;
    }

    CorpusBank bank;
    bank.fftSize = fftSize;
    bank.sampleRate = dstSr;
    bank.isUserCorpus = true;
    bank.label = std::move(label);

    for (int gy = 0; gy < kCorpusGridSize; ++gy) {
        const float ty = static_cast<float>(gy) / static_cast<float>(kCorpusGridSize - 1);
        for (int gx = 0; gx < kCorpusGridSize; ++gx) {
            if (cancelled && cancelled())
                return {};
            const float tx = static_cast<float>(gx) / static_cast<float>(kCorpusGridSize - 1);
            std::size_t bestIdx = 0;
            float bestDist = 1.0e9f;
            for (std::size_t i = 0; i < candidates.size(); ++i) {
                const float dx = candidates[i].bright - tx;
                const float dy = candidates[i].rough - ty;
                const float d = dx * dx + dy * dy;
                if (d < bestDist) {
                    bestDist = d;
                    bestIdx = i;
                }
            }
            const int cellIdx = gy * kCorpusGridSize + gx;
            bank.cells[static_cast<std::size_t>(cellIdx)] =
                buildPartitionedGrain(candidates[bestIdx].l, candidates[bestIdx].r, fftSize, dstSr, tx, ty, cancelled);
            if (cancelled && cancelled())
                return {};
        }
    }
    return bank;
}

CaptureBSpectrum buildCaptureBFromPcm(const float* left, const float* right, int numSamples, int fftSize,
                                      std::string label, const std::function<bool()>& cancelled) {
    CaptureBSpectrum out;
    out.fftSize = std::clamp(fftSize, 512, kMaxFftSize);
    out.bins = out.fftSize / 2 + 1;
    out.label = std::move(label);
    out.mag.fill(0.0f);
    out.ipd.fill(0.0f);
    if (left == nullptr || numSamples < 64 || (cancelled && cancelled()))
        return out;

    const int hop = std::max(128, out.fftSize / 4);
    std::vector<std::complex<double>> bufL(static_cast<std::size_t>(out.fftSize));
    std::vector<std::complex<double>> bufR(static_cast<std::size_t>(out.fftSize));
    std::array<double, kMaxFftBins> accMag{};
    std::array<double, kMaxFftBins> accSin{};
    std::array<double, kMaxFftBins> accCos{};
    int frames = 0;

    for (int start = 0; start < numSamples && frames < 64; start += hop) {
        if (cancelled && cancelled())
            return {};
        for (int i = 0; i < out.fftSize; ++i) {
            const double w = 0.5 - 0.5 * std::cos(kTwoPi * static_cast<double>(i) / out.fftSize);
            const int idx = start + i;
            const double vl = idx < numSamples ? sanitizePcm(left[idx]) * w : 0.0;
            const double vr = idx < numSamples ? sanitizePcm((right != nullptr ? right : left)[idx]) * w : 0.0;
            bufL[static_cast<std::size_t>(i)] = {vl, 0.0};
            bufR[static_cast<std::size_t>(i)] = {vr, 0.0};
        }
        complexFft(bufL, false, cancelled);
        complexFft(bufR, false, cancelled);
        if (cancelled && cancelled())
            return {};
        for (int b = 0; b < out.bins; ++b) {
            const double m =
                0.5 * (std::abs(bufL[static_cast<std::size_t>(b)]) + std::abs(bufR[static_cast<std::size_t>(b)]));
            const double d = std::arg(bufR[static_cast<std::size_t>(b)]) - std::arg(bufL[static_cast<std::size_t>(b)]);
            accMag[static_cast<std::size_t>(b)] += m;
            accSin[static_cast<std::size_t>(b)] += m * std::sin(d);
            accCos[static_cast<std::size_t>(b)] += m * std::cos(d);
        }
        ++frames;
    }

    if (frames > 0) {
        const double invF = 1.0 / static_cast<double>(frames);
        for (int b = 0; b < out.bins; ++b) {
            out.mag[static_cast<std::size_t>(b)] = static_cast<float>(accMag[static_cast<std::size_t>(b)] * invF);
            out.ipd[static_cast<std::size_t>(b)] = static_cast<float>(
                std::atan2(accSin[static_cast<std::size_t>(b)], accCos[static_cast<std::size_t>(b)]));
        }
        out.valid = true;
    }
    return out;
}

} // namespace cn
