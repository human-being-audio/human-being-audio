// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include <kd/model.h>
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <numbers>
#include <numeric>
#include <vector>

namespace {
auto weights() {
    std::ifstream file(KD_MODEL_PATH, std::ios::binary);
    REQUIRE(file);
    return std::vector<unsigned char>(std::istreambuf_iterator<char>(file), {});
}
} // namespace

TEST_CASE("Only this architecture and finite complete weights are accepted") {
    auto data = weights();
    REQUIRE_NOTHROW(kd::Model{data});
    auto broken = data;
    broken[0] = 0;
    REQUIRE_THROWS_AS(kd::Model{broken}, std::invalid_argument);
    std::fill_n(broken.begin() + 8, 4, 255);
    broken[0] = data[0];
    REQUIRE_THROWS_AS(kd::Model{broken}, std::invalid_argument);
    data.pop_back();
    REQUIRE_THROWS_AS(kd::Model{data}, std::invalid_argument);
}

TEST_CASE("Native 48 kHz analysis matches both heads of the frozen reference") {
    // A falling kick, a short harmonic bass and a swelling note exercise both routing decisions.
    constexpr std::array<kd::Scores, 3> expected{{
        {0.86497885f, 0.00785566f, 0.01228588f, 0.01527112f, 0.01788209f, 0.00891406f, 0.01201586f, 0.00377080f,
         0.00787879f, 0.00652887f, 0.00161992f, 0.01117902f, 0.00944504f, 0.00408792f, 0.00520180f, 0.00433909f,
         0.00674520f},
        {0.00430143f, 0.04929592f, 0.01991495f, 0.01161446f, 0.01265225f, 0.49802727f, 0.01110947f, 0.21003969f,
         0.00087465f, 0.02166781f, 0.00898874f, 0.00408130f, 0.00609472f, 0.00829612f, 0.01888116f, 0.10765248f,
         0.00650760f},
        {0.00000097f, 0.01855277f, 0.01188325f, 0.01097067f, 0.02518392f, 0.14242423f, 0.01366403f, 0.05161846f,
         0.00366482f, 0.45464009f, 0.01284496f, 0.07858065f, 0.01822338f, 0.01228802f, 0.07642238f, 0.04195986f,
         0.02707756f},
    }};
    constexpr float timbre[][8] = {
        {0.00833750f, 0.01834976f, 0.11633583f, 0.11408037f, -0.14615826f, 0.18908505f, -0.15290794f, -0.01020383f},
        {0.02532871f, -0.02939199f, -0.07454417f, 0.09020268f, 0.05886573f, 0.19114055f, -0.06679592f, 0.03839702f},
        {0.19131508f, 0.10349161f, 0.03384235f, 0.01230139f, -0.00148968f, 0.12138273f, 0.02332448f, -0.02322862f},
    };
    const kd::Model model{weights()};
    kd::Analyzer worker{model};
    std::vector<float> mono(48000);
    for (size_t i = 0; i < expected.size(); ++i) {
        for (size_t j = 0; j < mono.size(); ++j) {
            const double t = static_cast<double>(j) / 48000, a = 2 * std::numbers::pi;
            mono[j] = static_cast<float>(
                i == 0   ? std::sin(a * (52 * t + 3 * (1 - std::exp(-41 * t)))) * std::exp(-9 * t)
                : i == 1 ? (std::sin(a * 80 * t) + .5 * std::sin(a * 160 * t) + .4 * std::sin(a * 240 * t)) *
                               std::exp(-3 * t)
                         : (std::sin(a * 112 * t) + .4 * std::sin(a * 224 * t) + .5 * std::sin(a * 336 * t)) *
                               (1 - std::exp(-12 * t)) * std::exp(-2 * t));
        }
        const auto item = worker.analyze(mono, 48000);
        for (size_t j = 0; j < item.probability.size(); ++j) {
            CAPTURE(i, j, item.probability[j]);
            REQUIRE(std::abs(item.probability[j] - expected[i][j]) < .0002f);
        }
        for (size_t j = 0; j < 8; ++j)
            REQUIRE(std::abs(item.tone[16 * j] - timbre[i][j]) < .0002f);
        auto normalized = [](const auto& v) {
            return std::abs(std::inner_product(v.begin(), v.end(), v.begin(), 0.0) - 1) < 1.e-5;
        };
        REQUIRE(normalized(item.tone));
        REQUIRE(normalized(item.instrument));
        REQUIRE(normalized(item.peers));
        REQUIRE(normalized(item.overall));
        for (const auto& segment : item.character)
            REQUIRE(normalized(segment));
    }
    std::fill(mono.begin(), mono.end(), 0.f);
    REQUIRE_THROWS_AS(worker.analyze(mono, 48000), std::invalid_argument);
}

TEST_CASE("Variety prioritizes another take without losing a version or bypassing a filter", "[variety]") {
    const kd::Model model(weights());
    kd::Analyzer worker(model);
    std::vector<kd::Analysis> items;
    std::vector<float> original(48000), wave(48000);
    float peak = 0;
    for (int k = 0; k <= 32; ++k) {
        for (size_t i = 0; i < wave.size(); ++i) {
            const double j = static_cast<double>(i), t = j / 48000.;
            const double ph = 2. * std::numbers::pi * ((49. + 2. * k) * t + 3. * (1. - std::exp(-41. * t)));
            wave[i] = static_cast<float>(std::sin(ph) * std::exp(-9. * t) +
                                         .13 * std::sin((.05 + .001 * k) * j * j) * std::exp(-48. * t));
            if (!k) {
                original[i] = wave[i];
                peak = std::max(peak, std::abs(wave[i]));
            }
            if (k == 1)
                wave[i] = std::tanh(1.4f * (original[i] / peak));
        }
        items.push_back(worker.analyze(wave, 48000));
    }
    const auto& v = items.front().profile;
    CHECK(std::abs(v.bass.peak[3] - .27791271f) < .0001f);
    CHECK(std::abs(v.bass.sustain[3] - .55400687f) < .0001f);
    CHECK(std::abs(v.spectrum.peak[3] - .42883366f) < .0001f);
    CHECK(std::abs(v.spectrum.sustain[3] - .21100701f) < .0001f);
    const std::array<unsigned char, 8> bytes{16, 17, 161, 90, 169, 86, 153, 169};
    CHECK(std::equal(bytes.begin(), bytes.end(), v.phase.begin()));
    auto query = [&](kd::Match match) {
        std::vector<std::uint32_t> indices;
        for (auto hit : model.nearby(items, 0, match, {}))
            indices.push_back(hit.index);
        return indices;
    };
    REQUIRE(query(kd::Match::overall) == std::vector<std::uint32_t>{1, 2, 3, 6, 4, 8, 13, 5});
    REQUIRE(query(kd::Match::variety) == std::vector<std::uint32_t>{2, 3, 6, 4, 8, 13, 5, 9});
    std::vector<std::uint8_t> filter(items.size(), 0);
    filter[1] = 1;
    const auto one = model.nearby(items, 0, kd::Match::variety, filter);
    REQUIRE(one.size() == 1);
    CHECK(one.front().index == 1);
    CHECK(model.nearby(items, 0, kd::Match::variety, {}, [] { return true; }).empty());
    const auto phase = kd::phaseAgreement(v, items[1].profile);
    CHECK(std::abs(phase[0] - 7.90925f) < .003f);
    CHECK(std::abs(phase[1] - .36660f) < .0001f);
    int visits = 0;
    CHECK(model.nearby(items, 0, kd::Match::variety, {}, [&] { return ++visits == 6; }).empty());
    CHECK(model.nearby(items, 0, kd::Match::overall, {}).front().index == 1);
}
