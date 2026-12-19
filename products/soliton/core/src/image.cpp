// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "so/image.h"

#include <hba/core/hash.h>
#include <hba/dsp/oversampling.h>
#include <hba/dsp/stft.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace so {
namespace {
constexpr auto columns = SpectralImage::columns;
constexpr auto harmonics = SpectralImage::harmonics;

// Two printable digits per cell. Quantise before the first note so recall is sample-identical.
constexpr std::string_view digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
constexpr std::string_view version = "SI1";
constexpr std::size_t payload = version.size() + columns * harmonics * 2;
constexpr std::size_t checksumLength = 11;
constexpr std::size_t maxNameBytes = 1024;

int encode(float a) { return static_cast<int>(std::sqrt(a) * 4095.f + .5f); }

float decode(int value) {
    const float x = static_cast<float>(value) / 4095.f;
    return x * x;
}

std::string checksum(std::string_view data) {
    auto hash = hba::core::Fnv1a{}.bytes(data.data(), data.size()).value();
    std::string result;
    for (std::size_t i = 0; i < checksumLength; ++i) {
        result += digits[hash & 63u];
        hash >>= 6;
    }
    return result;
}

bool validName(std::string_view name) {
    return !name.empty() && name.size() <= maxNameBytes &&
           std::none_of(name.begin(), name.end(), [](char c) { return static_cast<unsigned char>(c) < 32; });
}

bool hasOvertones(const SpectralImage& image) {
    return std::any_of(image.amplitudes.begin(), image.amplitudes.end(), [](const auto& column) {
        return std::any_of(column.begin() + 1, column.end(), [](float a) { return a > 0.f; });
    });
}

ImageResult finish(std::shared_ptr<SpectralImage> image) {
    if (!validName(image->name))
        return {nullptr, "Use a file name without control characters, up to 1024 bytes long."};
    float peak = 0;
    for (const auto& column : image->amplitudes)
        peak = std::max(peak, *std::max_element(column.begin(), column.end()));
    if (!(peak > 0.f) || !std::isfinite(peak))
        return {nullptr, "The source has no measurable spectrum."};
    for (auto& column : image->amplitudes)
        for (float& a : column)
            a = decode(encode(a / peak));
    if (!hasOvertones(*image))
        return {nullptr, "The source has only a fundamental. Anchor plays that partial independently."};
    return {std::move(image), {}};
}

struct Bin {
    float power = 0;
    float frequency = 0;
};

// One tuning for the whole scan. A series of overtones can outweigh a louder second harmonic
// or identify a missing root. Weighting low orders breaks ties with sub-octaves of the series.
float tuning(const std::vector<Bin>& sum, float binHz) {
    std::vector<Bin> peaks;
    for (std::size_t i = 1; i + 1 < sum.size(); ++i) {
        const auto& bin = sum[i];
        if (bin.power > sum[i - 1].power && bin.power >= sum[i + 1].power)
            peaks.push_back({std::sqrt(bin.power), bin.frequency / bin.power});
    }
    const auto n = std::min<std::size_t>(32, peaks.size());
    std::partial_sort(peaks.begin(), peaks.begin() + static_cast<std::ptrdiff_t>(n), peaks.end(),
                      [](Bin a, Bin b) { return a.power > b.power; });
    peaks.resize(n);
    float root = 0;
    float best = 0;
    for (const auto& seed : peaks) {
        for (int order = 1; order <= 32; ++order) {
            const float hz = seed.frequency / static_cast<float>(order);
            if (hz < 20.f || hz > 1200.f)
                continue;
            float score = 0;
            for (const auto& peak : peaks) {
                const float h = std::round(peak.frequency / hz);
                if (h < 1 || h > harmonics)
                    continue;
                const float tolerance = std::min(.25f * hz, std::max(.6f * binHz, .01f * peak.frequency));
                const float error = (peak.frequency - hz * h) / tolerance;
                if (std::abs(error) < 1.f)
                    score += peak.power * (1.f - error * error) / std::sqrt(std::sqrt(h));
            }
            if (score > best) {
                root = hz;
                best = score;
            }
        }
    }
    return root;
}

// Where the picture is coarser than the map, interpolate between adjacent pixels.
template <class Sample> float interpolate(float x, int last, Sample sample) {
    const int i = static_cast<int>(x);
    const float a = sample(i);
    return a + (x - static_cast<float>(i)) * (sample(std::min(i + 1, last)) - a);
}
} // namespace

ImageResult analysePixels(std::string name, std::span<const float> luminance, int width, int height) {
    if (width < 1 || height < 1 || width > kMaxImagePixels / height ||
        luminance.size() != static_cast<std::size_t>(width * height))
        return {nullptr, "Use a picture of up to 16 megapixels."};
    if (!std::all_of(luminance.begin(), luminance.end(), [](float p) { return p >= 0.f && p <= 1.f; }))
        return {nullptr, "The picture contains invalid luminance values."};
    auto image = std::make_shared<SpectralImage>();
    image->name = std::move(name);
    // Retain fine lines by taking the brightest pixel in each cell. Reduce the wide
    // dimension before expanding a narrow one so even a single-row picture takes one pass.
    std::vector<float> reduced;
    if (width > columns) {
        reduced.resize(static_cast<std::size_t>(height * columns));
        std::array<std::size_t, columns + 1> edges{};
        for (std::size_t c = 1; c < columns; ++c)
            edges[c] = static_cast<std::size_t>(std::ceil((static_cast<double>(c) - .5) * (width - 1) / (columns - 1)));
        edges.back() = static_cast<std::size_t>(width);
        for (int y = 0; y < height; ++y) {
            const auto* row = luminance.data() + y * width;
            for (std::size_t c = 0; c < columns; ++c) {
                float brightest = 0.f;
                for (auto i = edges[c]; i < edges[c + 1]; ++i)
                    brightest = std::max(brightest, row[i]);
                reduced[static_cast<std::size_t>(y) * columns + c] = brightest;
            }
        }
        width = columns;
        luminance = reduced;
    }
    const auto y = [height](float h) {
        return static_cast<float>(height - 1) * (1.f - std::log2(std::clamp(h, 1.f, 512.f)) / 9.f);
    };
    for (std::size_t h = 0; h < harmonics; ++h) {
        const float order = static_cast<float>(h + 1);
        const float top = y(order + .5f), bottom = y(order - .5f);
        std::array<float, columns> band{};
        if (bottom - top < 1.f) {
            const float centre = y(order);
            for (int x = 0; x < width; ++x)
                band[static_cast<std::size_t>(x)] = interpolate(
                    centre, height - 1, [&](int row) { return luminance[static_cast<std::size_t>(row * width + x)]; });
        } else {
            for (int row = static_cast<int>(std::ceil(top)); row <= static_cast<int>(bottom); ++row)
                for (int x = 0; x < width; ++x) {
                    auto& cell = band[static_cast<std::size_t>(x)];
                    cell = std::max(cell, luminance[static_cast<std::size_t>(row * width + x)]);
                }
        }
        for (std::size_t c = 0; c < columns; ++c) {
            const float x = static_cast<float>(c) * static_cast<float>(width - 1) / (columns - 1);
            image->amplitudes[c][h] =
                interpolate(x, width - 1, [&](int i) { return band[static_cast<std::size_t>(i)]; });
        }
    }
    return finish(std::move(image));
}

ImageResult analyseAudio(std::string name, std::span<const float> samples, double sampleRate) {
    if (!(sampleRate >= 8000 && sampleRate <= 192000))
        return {nullptr, "Use a sound between 8 and 192 kHz."};
    if (samples.size() < 64 || static_cast<double>(samples.size()) > kMaxImageSeconds * sampleRate)
        return {nullptr, "Use a sound of at least 64 samples and up to 8 seconds."};
    float peak = 0;
    double sumSamples = 0;
    for (const float v : samples) {
        if (!std::isfinite(v))
            return {nullptr, "The sound contains invalid samples."};
        peak = std::max(peak, std::abs(v));
        sumSamples += v;
    }
    if (peak < 1.e-20f)
        return {nullptr, "The sound is silent."};

    const auto dc = static_cast<float>(sumSamples / static_cast<double>(samples.size()));
    if (std::abs(dc) == peak)
        return {nullptr, "The sound contains only DC."};
    std::vector<float> audio(samples.size());
    std::transform(samples.begin(), samples.end(), audio.begin(),
                   [peak, bias = dc / peak](float x) { return x / peak - bias; });
    // Ultrasonic input must not become audible overtones when the series is transposed down.
    if (sampleRate >= 88200) {
        const std::size_t factor = sampleRate >= 176400 ? 4 : 2;
        hba::dsp::Decimator lowpass;
        lowpass.prepare(static_cast<int>(factor));
        audio.resize((audio.size() + factor - 1) / factor * factor, 0.f);
        for (std::size_t i = 0; i < audio.size(); i += factor)
            audio[i / factor] = lowpass.process(audio.data() + i);
        audio.resize(audio.size() / factor);
        sampleRate /= static_cast<double>(factor);
    }

    auto fft = std::make_unique<hba::dsp::RealFft<16384>>();
    fft->prepare(static_cast<int>(sampleRate * .1));
    const auto size = static_cast<std::size_t>(fft->size());
    const auto bins = size / 2;
    const float binHz = static_cast<float>(sampleRate / static_cast<double>(size));
    std::vector<float> w(size), dw(size), a(size), b(size), re(size), im(size);
    std::vector<float> x(bins + 1), y(bins + 1), dx(bins + 1), dy(bins + 1);
    std::vector<Bin> sum(bins + 1), spectrum(columns * bins);
    for (std::size_t i = 0; i < size; ++i) {
        const double angle = hba::dsp::kTwoPi * static_cast<double>(i) / static_cast<double>(size);
        w[i] = static_cast<float>(.5 - .5 * std::cos(angle));
        dw[i] = static_cast<float>(.5 * std::sin(angle));
    }
    for (std::size_t c = 0; c < columns; ++c) {
        const std::size_t centre = c * (audio.size() - 1) / (columns - 1);
        float energy = 0.f;
        for (std::size_t i = 0; i < size; ++i) {
            const bool valid = centre + i >= bins && centre + i < audio.size() + bins;
            const float v = valid ? audio[centre + i - bins] : 0.f;
            a[i] = w[i] * v;
            b[i] = dw[i] * v;
            if (valid)
                energy += w[i] * w[i];
        }
        // The second transform is the derivative of the Hann window in units of FFT bins.
        // Reassign each bin by -Im(X' conj(X)) / |X|², bounded to its main lobe.
        fft->forwardStereo(a.data(), b.data(), x.data(), y.data(), dx.data(), dy.data(), re.data(), im.data());
        for (std::size_t i = 1; i < bins; ++i) {
            const float p = x[i] * x[i] + y[i] * y[i];
            if (p < 1.e-20f)
                continue;
            const float offset = (dx[i] * y[i] - dy[i] * x[i]) / p;
            const float frequency = (static_cast<float>(i) + std::clamp(offset, -1.f, 1.f)) * binHz;
            if (frequency > 20000.f + binHz)
                continue;
            const float power = p / energy;
            spectrum[c * bins + i] = {power, frequency};
            sum[i].power += power;
            sum[i].frequency += frequency * power;
        }
    }
    const float root = tuning(sum, binHz);
    if (!(root > 0))
        return {nullptr, "No pitched energy was found in this sound."};
    auto image = std::make_shared<SpectralImage>();
    image->name = std::move(name);
    for (std::size_t c = 0; c < columns; ++c) {
        auto& out = image->amplitudes[c];
        for (std::size_t i = 1; i < bins; ++i) {
            const auto& bin = spectrum[c * bins + i];
            const auto h = static_cast<int>(bin.frequency / root + .5f);
            if (h >= 1 && h <= harmonics)
                out[static_cast<std::size_t>(h - 1)] += bin.power;
        }
        for (float& v : out)
            v = std::sqrt(v);
    }
    return finish(std::move(image));
}

std::string serializeImage(const SpectralImage& image) {
    std::string out{version};
    out.reserve(payload + image.name.size() + checksumLength);
    for (const auto& column : image.amplitudes)
        for (const auto a : column) {
            const auto code = static_cast<std::size_t>(encode(a));
            out += digits[code >> 6];
            out += digits[code & 63];
        }
    out += image.name;
    out += checksum(out);
    return out;
}

ImagePtr parseImage(std::string_view data, std::string* error) {
    const auto invalid = [&]() -> ImagePtr {
        if (error)
            *error = "The embedded Isotidal spectrum is damaged or has an unsupported version.";
        return {};
    };
    if (!data.starts_with(version) || data.size() <= payload + checksumLength ||
        data.size() > payload + maxNameBytes + checksumLength)
        return invalid();
    const auto body = data.substr(0, data.size() - checksumLength);
    if (!validName(body.substr(payload)) || !data.ends_with(checksum(body)))
        return invalid();
    auto image = std::make_shared<SpectralImage>();
    image->name = body.substr(payload);
    auto i = version.size();
    for (auto& column : image->amplitudes) {
        for (float& a : column) {
            const auto hi = digits.find(body[i++]);
            const auto lo = digits.find(body[i++]);
            if (hi == digits.npos || lo == digits.npos)
                return invalid();
            a = decode(static_cast<int>(hi * 64 + lo));
        }
    }
    return hasOvertones(*image) ? image : invalid();
}
} // namespace so
