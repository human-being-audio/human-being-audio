// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "st/ear.h"

#include <hba/dsp/biquad.h>
#include <hba/dsp/control.h>
#include <hba/dsp/stft.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace st {
namespace {
constexpr double kTwoPi = 6.283185307179586;
constexpr int kWindow = 2048; // at 44.1 and 48 kHz; twice and four times as long at 96 and 192
constexpr int kHop = 512;
constexpr int kMaxStretch = 4;
constexpr int kMaxWindow = kWindow * kMaxStretch;
constexpr int kMaxFft = 2 * kMaxWindow; // zero-padded once, so a narrow low band still finds a tone's peak

// The pitch's own path: about 12 kHz, 1024 samples (85 ms), zero-padded to 2048 so its autocorrelation does not wrap.
constexpr double kPitchRate = 12000.0;
constexpr double kPitchCutoff = 2200.0;
constexpr int kPitchWindow = 1024;
constexpr int kPitchFft = 2 * kPitchWindow;
constexpr double kPitchLowHz = 30.0;
constexpr double kPitchHighHz = 1200.0;
constexpr double kPitched = 0.6;     // the normalised autocorrelation a pitch needs; 1 is perfectly periodic
constexpr double kOctaveCost = 0.02; // per octave down, so a tone reads its own period and not twice it

constexpr double kSilence = 1.0e-6; // the power (-60 dB) under which brightness, noise and pitch have nothing to read
constexpr double kFollowerFloorDb = -36.0;                  // Level, Low, Mid and High: 0 here, 1 at a full-scale sine
constexpr double kToneLowHz = 100.0, kToneHighHz = 10000.0; // the range Bright and Noise read
constexpr double kNoiseSpanDb = 20.0;
constexpr double kNinety = 2.302585092994046; // time constants in the time to go 90% of the way

constexpr double kOnsetGapSec = 0.060; // no hit follows another sooner
// The average rise an onset needs, over 0..1 of the heard range: at the least just above what steady hiss wanders by,
// so a roll still fires on every stroke.
constexpr double kFluxLeast = 0.07, kFluxMost = 0.30;

double toDb(double power) noexcept HBA_NONBLOCKING { return 10.0 * std::log10(std::max(power, 1.0e-20)); }
float unitOf(double power, double floorDb) noexcept HBA_NONBLOCKING {
    return static_cast<float>(std::clamp(1.0 - toDb(power) / floorDb, 0.0, 1.0));
}
} // namespace

struct Ear::Impl {
    double rate = 48000.0;
    int window = kWindow, hop = kHop, fftSize = 2 * kWindow;
    double hopSec = 512.0 / 48000.0;

    hba::dsp::RealFft<kMaxFft> fft;
    std::array<float, kMaxWindow> hann{};
    double powerScale = 0.0; // turns |X|^2 summed over one side into a sine's squared amplitude
    double peakScale = 0.0;  // the same for a tone's one highest bin
    std::array<float, kMaxWindow> ringL{}, ringR{};
    int write = 0, sinceHop = 0;
    std::array<float, kMaxFft> timeL{}, timeR{}, scratchRe{}, scratchIm{};
    std::array<float, kMaxFft / 2 + 1> reL{}, imL{}, reR{}, imR{};
    std::array<double, kMaxFft / 2 + 1> power{};
    std::array<double, kSpectrumBands + 1> edges{}; // in bins

    int decimation = 4;
    double pitchRate = 12000.0;
    int sinceKept = 0;
    std::array<hba::dsp::BiquadCoefs, 2> lowpass{};
    std::array<hba::dsp::BiquadState, 2> lowpassState{};
    hba::dsp::RealFft<kPitchFft> pitchFft;
    std::array<float, kPitchWindow> pitchHann{}, pitchRing{};
    std::array<double, kPitchWindow> pitchWindowAcf{};
    int pitchWrite = 0;
    std::array<float, kPitchFft> pitchRe{}, pitchIm{};

    std::array<double, kSpectrumBands> lastDb{};
    double sinceOnset = 1.0;
    Heard heard{};

    void prepare(double sampleRate) {
        rate = sampleRate > 8000.0 && std::isfinite(sampleRate) ? sampleRate : 48000.0;
        const int stretch = rate <= 50000.0 ? 1 : rate <= 100000.0 ? 2 : kMaxStretch;
        window = kWindow * stretch;
        hop = kHop * stretch;
        fftSize = 2 * window;
        hopSec = static_cast<double>(hop) / rate;
        fft.prepare(fftSize);
        double sum = 0.0, squares = 0.0;
        for (int i = 0; i < window; ++i) {
            const double w = 0.5 - 0.5 * std::cos(kTwoPi * i / window);
            hann[static_cast<std::size_t>(i)] = static_cast<float>(w);
            sum += w;
            squares += w * w;
        }
        powerScale = 4.0 / (static_cast<double>(fftSize) * squares);
        peakScale = 4.0 / (sum * sum);
        const double octaves = std::log2(static_cast<double>(kSpectrumHighHz) / static_cast<double>(kSpectrumLowHz));
        for (std::size_t b = 0; b < edges.size(); ++b)
            edges[b] = static_cast<double>(kSpectrumLowHz) *
                       std::exp2(octaves * static_cast<double>(b) / static_cast<double>(kSpectrumBands)) *
                       static_cast<double>(fftSize) / rate;

        decimation = std::max(1, static_cast<int>(std::lround(rate / kPitchRate)));
        pitchRate = rate / decimation;
        lowpass = {hba::dsp::BiquadCoefs::lowpass(kPitchCutoff, 0.5411961, rate),
                   hba::dsp::BiquadCoefs::lowpass(kPitchCutoff, 1.3065630, rate)};
        pitchFft.prepare(kPitchFft);
        for (int i = 0; i < kPitchWindow; ++i)
            pitchHann[static_cast<std::size_t>(i)] =
                static_cast<float>(0.5 - 0.5 * std::cos(kTwoPi * (i + 0.5) / kPitchWindow));
        for (int lag = 0; lag < kPitchWindow; ++lag) {
            double overlap = 0.0;
            for (int i = 0; i + lag < kPitchWindow; ++i)
                overlap += static_cast<double>(pitchHann[static_cast<std::size_t>(i)]) *
                           static_cast<double>(pitchHann[static_cast<std::size_t>(i + lag)]);
            pitchWindowAcf[static_cast<std::size_t>(lag)] = overlap;
        }
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        for (auto& x : ringL)
            x = 0.0f;
        for (auto& x : ringR)
            x = 0.0f;
        for (auto& x : pitchRing)
            x = 0.0f;
        for (auto& x : lastDb)
            x = static_cast<double>(kHeardFloorDb);
        for (auto& state : lowpassState)
            state.reset();
        write = sinceHop = sinceKept = pitchWrite = 0;
        sinceOnset = 1.0;
        heard = {};
    }

    void listen(const Settings& settings, const float* left, const float* right, int count) noexcept HBA_NONBLOCKING {
        const auto finite = [](float x) noexcept HBA_NONBLOCKING { return std::isfinite(x) ? x : 0.0f; };
        for (int i = 0; i < count; ++i) {
            const float l = finite(left[i]) * settings.gain, r = finite(right[i]) * settings.gain;
            ringL[static_cast<std::size_t>(write)] = l;
            ringR[static_cast<std::size_t>(write)] = r;
            write = write + 1 == window ? 0 : write + 1;

            double x = 0.5 * (static_cast<double>(l) + static_cast<double>(r));
            for (std::size_t s = 0; s < lowpass.size(); ++s)
                x = lowpassState[s].process(lowpass[s], x);
            if (++sinceKept >= decimation) {
                sinceKept = 0;
                pitchRing[static_cast<std::size_t>(pitchWrite)] = static_cast<float>(x);
                pitchWrite = pitchWrite + 1 == kPitchWindow ? 0 : pitchWrite + 1;
            }
            if (++sinceHop >= hop) {
                sinceHop = 0;
                analyse(settings);
            }
        }
    }

    void analyse(const Settings& settings) noexcept HBA_NONBLOCKING {
        transform();
        const int bins = fftSize / 2;
        double total = 0.0, low = 0.0, high = 0.0;
        const double binHz = rate / fftSize;
        const double lowEdge = static_cast<double>(settings.lowSplitHz) / binHz;
        const double highEdge = static_cast<double>(settings.highSplitHz) / binHz;
        for (int k = 1; k <= bins; ++k) {
            const double p = power[static_cast<std::size_t>(k)] * powerScale;
            total += p;
            if (k < lowEdge)
                low += p;
            else if (k >= highEdge)
                high += p;
        }
        follow(heard.level, total, settings);
        follow(heard.low, low, settings);
        follow(heard.mid, std::max(0.0, total - low - high), settings);
        follow(heard.high, high, settings);
        readBands();
        readOnset(settings);
        if (total > kSilence) {
            readTone(binHz);
            heard.pitch = readPitch();
        } else {
            heard.pitch = kNoPitch; // Bright and Noise stay where the sound left them
        }
        ++heard.frame;
    }

    // The power of both sides, averaged, so a sound that cancels in mono is still heard.
    void transform() noexcept HBA_NONBLOCKING {
        for (int i = 0; i < window; ++i) {
            const int at = write + i < window ? write + i : write + i - window;
            const float w = hann[static_cast<std::size_t>(i)];
            timeL[static_cast<std::size_t>(i)] = ringL[static_cast<std::size_t>(at)] * w;
            timeR[static_cast<std::size_t>(i)] = ringR[static_cast<std::size_t>(at)] * w;
        }
        for (int i = window; i < fftSize; ++i) {
            timeL[static_cast<std::size_t>(i)] = 0.0f;
            timeR[static_cast<std::size_t>(i)] = 0.0f;
        }
        fft.forwardStereo(timeL.data(), timeR.data(), reL.data(), imL.data(), reR.data(), imR.data(), scratchRe.data(),
                          scratchIm.data());
        for (std::size_t k = 0; k <= static_cast<std::size_t>(fftSize / 2); ++k) {
            const double lr = static_cast<double>(reL[k]), li = static_cast<double>(imL[k]);
            const double rr = static_cast<double>(reR[k]), ri = static_cast<double>(imR[k]);
            power[k] = 0.5 * (lr * lr + li * li + rr * rr + ri * ri);
        }
    }

    void follow(float& value, double p, const Settings& settings) const noexcept HBA_NONBLOCKING {
        const float target = unitOf(p, kFollowerFloorDb);
        const double seconds = static_cast<double>(target > value ? settings.riseSec : settings.fallSec);
        value += static_cast<float>(hba::dsp::onePoleCoef(seconds / kNinety, hopSec)) * (target - value);
    }

    // Each band is the greater of its summed power (right for noise and wide bands) and its highest bin read as a tone
    // (right for a band narrower than a tone's own width in the spectrum), so a full-scale tone reads 1 anywhere.
    void readBands() noexcept HBA_NONBLOCKING {
        std::array<double, kBands> groups{};
        for (std::size_t b = 0; b < static_cast<std::size_t>(kSpectrumBands); ++b) {
            const double from = edges[b], to = edges[b + 1];
            const int first = static_cast<int>(std::lround(from));
            const int last = std::max(first, static_cast<int>(std::lround(to)) - 1);
            double sum = 0.0, peak = 0.0;
            for (int k = first; k <= last; ++k) {
                const double p = power[static_cast<std::size_t>(std::min(k, fftSize / 2))];
                sum += p;
                peak = std::max(peak, p);
            }
            const double p = std::max(sum * powerScale, peak * peakScale);
            bandPower[b] = p;
            heard.spectrum[b] = unitOf(p, static_cast<double>(kHeardFloorDb));
            auto& group = groups[b / static_cast<std::size_t>(kSpectrumBands / kBands)];
            group = std::max(group, p);
        }
        for (std::size_t g = 0; g < groups.size(); ++g)
            heard.bands[g] = unitOf(groups[g], static_cast<double>(kHeardFloorDb));
    }

    // Spectral flux: how far the bands rose since the last frame, on average, over 0..1 of the heard range.
    void readOnset(const Settings& settings) noexcept HBA_NONBLOCKING {
        const double floorDb = static_cast<double>(kHeardFloorDb);
        double rise = 0.0;
        for (std::size_t b = 0; b < lastDb.size(); ++b) {
            const double db = std::max(toDb(bandPower[b]), floorDb);
            rise += std::max(0.0, db - lastDb[b]);
            lastDb[b] = db;
        }
        const double flux = rise / (static_cast<double>(kSpectrumBands) * -floorDb);
        sinceOnset += hopSec;
        const double needed = kFluxLeast + (kFluxMost - kFluxLeast) * static_cast<double>(settings.threshold);
        if (flux > needed && sinceOnset >= kOnsetGapSec) {
            sinceOnset = 0.0;
            heard.onset = 1.0f;
        } else {
            heard.onset *= static_cast<float>(
                std::exp(-hopSec * kNinety / std::max(0.001, static_cast<double>(settings.onsetFallSec))));
        }
    }

    void readTone(double binHz) noexcept HBA_NONBLOCKING {
        const int from = std::max(1, static_cast<int>(kToneLowHz / binHz));
        const int to = std::min(fftSize / 2, static_cast<int>(kToneHighHz / binHz));
        double weight = 0.0, moment = 0.0, logs = 0.0, sum = 0.0;
        for (int k = from; k <= to; ++k) {
            const double p = power[static_cast<std::size_t>(k)] + 1.0e-18;
            const double m = std::sqrt(p);
            weight += m;
            moment += m * std::log2(k * binHz);
            logs += std::log(p);
            sum += p;
        }
        const double count = to - from + 1;
        const double centre = moment / weight;
        const double lowest = std::log2(kToneLowHz), highest = std::log2(kToneHighHz);
        heard.bright = static_cast<float>(std::clamp((centre - lowest) / (highest - lowest), 0.0, 1.0));
        // The flatness of one frame of white noise is -2.5 dB (e to the minus Euler's constant), which reads 1.
        const double flatnessDb = toDb(std::exp(logs / count) / (sum / count));
        heard.noise = static_cast<float>(std::clamp(1.0 + (flatnessDb + 2.5) / kNoiseSpanDb, 0.0, 1.0));
    }

    // Boersma's autocorrelation: the windowed sound's, over the window's own, so a period's strength does not fall with
    // its length.
    float readPitch() noexcept HBA_NONBLOCKING {
        double mean = 0.0;
        for (const float x : pitchRing)
            mean += static_cast<double>(x);
        mean /= kPitchWindow;
        for (int i = 0; i < kPitchWindow; ++i) {
            const int at = (pitchWrite + i) % kPitchWindow;
            pitchRe[static_cast<std::size_t>(i)] =
                (pitchRing[static_cast<std::size_t>(at)] - static_cast<float>(mean)) *
                pitchHann[static_cast<std::size_t>(i)];
        }
        for (int i = kPitchWindow; i < kPitchFft; ++i)
            pitchRe[static_cast<std::size_t>(i)] = 0.0f;
        for (auto& x : pitchIm)
            x = 0.0f;
        pitchFft.transformComplex(pitchRe.data(), pitchIm.data(), false);
        for (std::size_t k = 0; k < pitchRe.size(); ++k) {
            pitchRe[k] = pitchRe[k] * pitchRe[k] + pitchIm[k] * pitchIm[k];
            pitchIm[k] = 0.0f;
        }
        pitchFft.transformComplex(pitchRe.data(), pitchIm.data(), true);
        const double whole = static_cast<double>(pitchRe[0]) / pitchWindowAcf[0];
        if (!(whole > 1.0e-9))
            return kNoPitch;
        const auto strength = [&](int lag) noexcept HBA_NONBLOCKING {
            const auto at = static_cast<std::size_t>(lag);
            return static_cast<double>(pitchRe[at]) / pitchWindowAcf[at] / whole;
        };
        const int shortest = std::max(2, static_cast<int>(pitchRate / kPitchHighHz));
        const int longest = std::min(kPitchWindow / 2, static_cast<int>(pitchRate / kPitchLowHz) + 1);
        double best = 0.0, bestLag = 0.0, bestStrength = 0.0;
        double before = strength(shortest - 1), here = strength(shortest);
        for (int lag = shortest; lag <= longest; ++lag) {
            const double after = strength(lag + 1);
            if (here > before && here >= after) {
                const double bend = before - 2.0 * here + after;
                const double shift = bend < 0.0 ? 0.5 * (before - after) / bend : 0.0;
                const double peak = here - 0.25 * (before - after) * shift;
                const double score = peak - kOctaveCost * std::log2(static_cast<double>(lag) / shortest);
                if (score > best) {
                    best = score;
                    bestLag = lag + shift;
                    bestStrength = peak;
                }
            }
            before = here;
            here = after;
        }
        if (bestStrength < kPitched)
            return kNoPitch;
        return static_cast<float>(69.0 + 12.0 * std::log2(pitchRate / bestLag / 440.0));
    }

    std::array<double, kSpectrumBands> bandPower{};
};

Ear::Ear() : impl_(std::make_unique<Impl>()) { impl_->prepare(48000.0); }
Ear::~Ear() = default;
void Ear::prepare(double sampleRate) { impl_->prepare(sampleRate); }
void Ear::reset() noexcept HBA_NONBLOCKING { impl_->reset(); }
void Ear::listen(const Settings& settings, const float* left, const float* right,
                 int numSamples) noexcept HBA_NONBLOCKING {
    impl_->listen(settings, left, right, numSamples);
}
const Heard& Ear::heard() const noexcept HBA_NONBLOCKING { return impl_->heard; }

} // namespace st
