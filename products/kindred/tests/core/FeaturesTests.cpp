// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <kd/features.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace {

// Integer source makes the same waveform on every platform, with an off-grid onset.
std::vector<float> hit() {
    std::vector<float> samples(32000);
    for (int i = 0; i < 27000; ++i) {
        const int gain = i < 2650 ? 4 : (i < 9800 ? 2 : 1);
        samples[5000 + static_cast<std::size_t>(i)] = static_cast<float>((i % 173 - 86) * gain + i * i % 97 - 48) / 512;
    }
    return samples;
}

void checkUnit(std::span<const float> v) {
    const double square = std::inner_product(v.begin(), v.end(), v.begin(), 0.);
    CHECK(std::abs(square - 1.) < 2.e-6);
}

} // namespace

TEST_CASE("Kindred matches the 48 kHz training views and similarity features", "[features]") {
    kd::FeatureExtractor analyzer;
    kd::Features f;
    analyzer.extract(hit(), 48000, f);
    // Reference pipeline v13, wave48 -> views, fingerprint, unit(cepstrum), character.
    CHECK(std::abs(f.views[0] - .51174760f) < 2.e-5f);
    CHECK(std::abs(f.views[1204] - .44544983f) < 2.e-5f);
    CHECK(std::abs(f.views[9147] - .04383224f) < 2.e-5f);
    CHECK(std::abs(f.views[9600] - .31286383f) < 2.e-5f);
    CHECK(std::abs(f.views[9600 + 2808] - .43768203f) < 2.e-5f);
    CHECK(std::abs(f.views[9600 + 6823] + .05717885f) < 2.e-5f);
    CHECK(std::abs(f.fingerprint[55] - .13460484f) < 2.e-5f);
    CHECK(std::abs(f.fingerprint[400] - .03194616f) < 2.e-5f);
    CHECK(std::abs(f.fingerprint[1099] + .00876818f) < 2.e-5f);
    CHECK(std::abs(f.profile.cepstrum[0] - .20612389f) < 2.e-5f);
    CHECK(std::abs(f.profile.cepstrum[39] - .08441987f) < 2.e-5f);
    CHECK(std::abs(f.character[0][0] - .08846393f) < 2.e-5f);
    CHECK(std::abs(f.character[1][34] - .20130795f) < 2.e-5f);
    CHECK(std::abs(f.character[2][37] - .29705489f) < 2.e-5f);
    bool repeated = true;
    for (std::size_t i = 9600; i < f.views.size(); i += 2)
        repeated = repeated && f.views[i] == f.views[i + 1];
    CHECK(repeated);
}

TEST_CASE("Kindred keeps the original resampling phase through leading silence", "[features]") {
    kd::FeatureExtractor analyzer;
    kd::Features f;
    analyzer.extract(hit(), 44100, f);
    CHECK(std::abs(f.views[0] - .54185867f) < 2.e-5f);
    CHECK(std::abs(f.views[1204] - .80605155f) < 2.e-5f);
    CHECK(std::abs(f.views[9600 + 6823] + .05325329f) < 2.e-5f);
    CHECK(std::abs(f.fingerprint[968] + .00912300f) < 2.e-5f);
    CHECK(std::abs(f.profile.cepstrum[20] - .32289475f) < 2.e-5f);
    CHECK(std::abs(f.character[2][35] - .33984584f) < 2.e-5f);
}

TEST_CASE("Kindred aligns the first hit independently of gain, polarity and later events", "[features]") {
    kd::FeatureExtractor analyzer;
    auto samples = hit();
    kd::Features first, shifted;
    analyzer.extract(samples, 48000, first);
    for (float& v : samples)
        v *= -.25f;
    samples.insert(samples.begin(), 10671, 0.f);
    samples.resize(96000);
    samples.back() = .1f;
    analyzer.extract(samples, 48000, shifted);
    CHECK(first.views == shifted.views);
    CHECK(first.fingerprint == shifted.fingerprint);
    CHECK(first.profile.cepstrum == shifted.profile.cepstrum);
    CHECK(first.character == shifted.character);
}

TEST_CASE("Kindred clears stale frames and distinguishes a silent tail", "[features]") {
    kd::FeatureExtractor analyzer;
    auto samples = hit();
    kd::Features f;
    for (int rate : {8000, 44100, 48000, 96000, 192000, 768000}) {
        CAPTURE(rate);
        analyzer.extract(samples, rate, f);
        checkUnit(f.fingerprint);
        checkUnit(f.profile.cepstrum);
        for (const auto& segment : f.character)
            checkUnit(segment);
        const auto limits = std::minmax_element(f.views.begin(), f.views.end());
        CHECK(*limits.first >= -1.f);
        CHECK(*limits.second == 1.f);
    }
    samples.resize(6000);
    analyzer.extract(samples, 48000, f);
    CHECK(f.views[99] == -1.f);
    CHECK(f.views.back() == -1.f);
    CHECK(f.character[2][35] == 0.f);
    CHECK(std::abs(f.character[2][36] - std::sqrt(.5f)) < 1.e-6f);
    CHECK(f.character[2][36] == f.character[2][37]);
}

TEST_CASE("Kindred rejects unusable samples before indexing", "[features]") {
    kd::FeatureExtractor analyzer;
    kd::Features f;
    CHECK_THROWS_AS(analyzer.extract({}, 48000, f), std::invalid_argument);
    CHECK_THROWS_AS(analyzer.extract(hit(), 7999, f), std::invalid_argument);
    CHECK_THROWS_AS(analyzer.extract(hit(), 768001, f), std::invalid_argument);
    std::vector<float> samples(200, 0.f);
    CHECK_THROWS_AS(analyzer.extract(samples, 48000, f), std::invalid_argument);
    samples[0] = 1.e-6f;
    CHECK_THROWS_AS(analyzer.extract(samples, 44100, f), std::invalid_argument);
    samples[0] = 1.f;
    samples[42] = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS_AS(analyzer.extract(samples, 48000, f), std::invalid_argument);
    auto valid = hit();
    valid.push_back(std::numeric_limits<float>::infinity());
    CHECK_THROWS_AS(analyzer.extract(valid, 44100, f), std::invalid_argument);
}

TEST_CASE("Kindred distinguishes a bare impulse from a struck sound with a decay", "[features]") {
    kd::FeatureExtractor analyzer;
    kd::Features f;
    for (std::size_t rate : {44100u, 48000u, 96000u, 192000u}) {
        for (std::size_t offset : {0u, 132u, 149u, 3157u}) {
            CAPTURE(rate, offset);
            std::vector<float> samples(offset + 1, 0.f);
            samples[offset] = 1.f;
            CHECK_THROWS_WITH(analyzer.extract(samples, static_cast<int>(rate), f),
                              "An isolated impulse has no spectral variation.");
            for (std::size_t i = 1; i < rate / 40; ++i) {
                const double t = static_cast<double>(i) / static_cast<double>(rate);
                samples.push_back(static_cast<float>(.1 * std::exp(-240. * t) * std::sin(440. * std::numbers::pi * t)));
            }
            analyzer.extract(samples, static_cast<int>(rate), f);
            checkUnit(f.fingerprint);
        }
    }
}

TEST_CASE("Kindred retains a narrow spectral peak surrounded by empty bands", "[features]") {
    kd::FeatureExtractor analyzer;
    kd::Features f;
    std::vector<float> tone(48000, 1.f);
    analyzer.extract(tone, 48000, f);
    CHECK(std::abs(f.fingerprint[0] - .96774256f) < 2.e-5f);
    for (std::size_t i = 0; i < tone.size(); ++i)
        tone[i] = static_cast<float>(std::sin(2. * std::numbers::pi * static_cast<double>(i) * 440. / 48000.));
    analyzer.extract(tone, 48000, f);
    CHECK(std::abs(f.fingerprint[88] - .98373872f) < 2.e-5f);
    checkUnit(f.fingerprint);
}

TEST_CASE("Drum dynamics match the training bins, moving partials and secondary modes", "[features][motion]") {
    kd::FeatureExtractor analyzer;
    kd::Features f;
    constexpr std::array<std::size_t, 26> positions{0,   3,   7,   19,  24,  61,  79,  117, 161, 162, 212, 300, 377,
                                                    392, 410, 465, 533, 534, 549, 564, 591, 592, 594, 595, 625, 626};
    auto compare = [&](int sampleRate, const std::array<float, positions.size()>& expected) {
        analyzer.extract(hit(), sampleRate, f);
        REQUIRE(f.motion.size() == 627);
        for (std::size_t j = 0; j < positions.size(); ++j) {
            CAPTURE(sampleRate, positions[j], expected[j], f.motion[positions[j]]);
            // The quadratic peak interpolation is in Hz. Its float FFT has sub-millihertz roundoff.
            CHECK(std::abs(expected[j] - f.motion[positions[j]]) < (std::abs(expected[j]) > 100.f ? .001f : .00005f));
        }
        for (float value : f.motion)
            REQUIRE(std::isfinite(value));
    };
    compare(48000, {10,       89,        4.730712f,   363,          1,        .545276f, .113985f,
                    .427893f, .699076f,  .999935f,    .70156f,      .033891f, .023773f, 4,
                    58,       0,         5,           276.06250f,   .825003f, .886328f, .000002f,
                    26,       -.391367f, 276.769958f, -257.300446f, .118918f});
    compare(44100, {10,       112,       4.62184f,    363,          .976012f, .566923f,  .115007f,
                    .430617f, .952167f,  .999966f,    .702068f,     .008577f, .024259f,  4,
                    63,       0,         7,           253.401779f,  .838068f, 1.072061f, -.003383f,
                    23,       -.421617f, 254.245117f, -234.927887f, .114749f});
    auto samples = hit();
    kd::Features original;
    analyzer.extract(samples, 48000, original);
    for (auto& v : samples)
        v *= -.25f;
    samples.insert(samples.begin(), 4093, 0.f);
    analyzer.extract(samples, 48000, f);
    CHECK(f.motion == original.motion);
}
