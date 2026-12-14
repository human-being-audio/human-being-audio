// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pf/engine.h"
#include "pf/preset.h"
#include "pf/response.h"

#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/svf.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace {

// The tail as Engine::tailSeconds first worked it out: every corner the routes reach, each channel's lattice resolved
// on its own, and the gain read at every reach of Drive and Asym. What the engine does now must give the same.
double scannedTailSeconds(const pf::Engine& engine, const pf::Params& params, const pf::ModRoutes& routes,
                          const pf::ImprintData& imprint) {
    using namespace pf;
    constexpr double kTailFloor = 3.1622776601683795e-5;
    constexpr double kTailMargin = 1.25;
    constexpr double kTailGuardSeconds = 0.1;
    constexpr double kRotatorLowestHz = 5.329948;
    constexpr double kDcBlockerHz = 10.0;
    const auto ringSeconds = [](double tau, double amplitude, int stages) {
        if (!(tau > 0.0))
            return 0.0;
        const double depth = std::log(std::max(amplitude, 1.0) / kTailFloor);
        return tau * (depth + static_cast<double>(stages - 1) * std::log(2.0 * depth));
    };
    const auto poleTau = [](double q, double hz, double rate) {
        return 2.0 * q / (rate * std::sin(hba::dsp::kTwoPi * std::clamp(hz, 1.0, 0.45 * rate) / rate));
    };
    struct Span {
        std::array<double, 2> at{};
        int count = 1;
    };

    Matrix::Sums lowest{}, highest{};
    for (std::size_t d = 0; d < lowest.size(); ++d) {
        const auto [lo, hi] = Matrix::bounds(routes, static_cast<ModDest>(d));
        lowest[d] = lo;
        highest[d] = hi;
    }
    const Params low = applySums(params, lowest), high = applySums(params, highest);
    const auto span = [&low, &high](ParamId id) {
        const auto a = static_cast<double>(low[id]), b = static_cast<double>(high[id]);
        return Span{{a, b}, b > a ? 2 : 1};
    };
    const double sr = engine.sampleRate();
    const double osRate = sr * static_cast<double>(engine.oversamplingFactor());
    const double fed = hba::dsp::dbToGain(static_cast<double>(high[ParamId::inputGain]));
    const double out = hba::dsp::dbToGain(static_cast<double>(high[ParamId::outputGain]));

    const auto topology = static_cast<Topology>(params.choice(ParamId::topology));
    const int sections = kStageCounts[static_cast<std::size_t>(params.choice(ParamId::stages))];
    response::LatticeSetting setting;
    setting.topology = topology;
    setting.drivePos = static_cast<DrivePos>(params.choice(ParamId::drivePos));
    setting.foldType = static_cast<FoldType>(params.choice(ParamId::foldType));
    setting.stages = sections;

    const Span mx = span(ParamId::morphX), my = span(ParamId::morphY), mz = span(ParamId::morphZ);
    const Span xform = span(ParamId::transform), drive = span(ParamId::drive), asym = span(ParamId::asym);
    const double spreadSt = 5.0 * std::max(std::abs(static_cast<double>(low[ParamId::spread])),
                                           std::abs(static_cast<double>(high[ParamId::spread])));
    const float freqLow = low[ParamId::freq];
    const float resHigh = high[ParamId::res];
    std::array<double, kNumStages> tau{};
    double gain = 0.0;
    for (int i = 0; i < mx.count; ++i)
        for (int j = 0; j < my.count; ++j)
            for (int k = 0; k < mz.count; ++k)
                for (int t = 0; t < xform.count; ++t)
                    for (const double side : {-1.0, 1.0}) {
                        const auto lattice = resolveLattice(
                            params.choice(ParamId::cube), static_cast<float>(mx.at[static_cast<std::size_t>(i)]),
                            static_cast<float>(my.at[static_cast<std::size_t>(j)]),
                            static_cast<float>(mz.at[static_cast<std::size_t>(k)]), freqLow, resHigh,
                            static_cast<float>(xform.at[static_cast<std::size_t>(t)]),
                            static_cast<float>(side * spreadSt), &imprint, sections, static_cast<int>(topology));
                        for (std::size_t s = 0; s < static_cast<std::size_t>(sections); ++s) {
                            const SectionSpec& section = lattice.stages[s];
                            tau[s] = std::max(tau[s], poleTau(std::clamp(static_cast<double>(section.poleQ), 0.5, 45.0),
                                                              static_cast<double>(section.poleHz), osRate));
                        }
                        for (int d = 0; d < drive.count; ++d)
                            for (int a = 0; a < asym.count; ++a) {
                                setting.drive = std::clamp(drive.at[static_cast<std::size_t>(d)], 0.0, 1.0);
                                setting.asym = std::clamp(asym.at[static_cast<std::size_t>(a)], 0.0, 1.0);
                                const auto gainAt = [&](double hz) {
                                    gain = std::max(gain,
                                                    std::abs(response::latticeResponse(lattice, setting, hz, osRate)));
                                };
                                for (std::size_t s = 0; s < static_cast<std::size_t>(sections); ++s)
                                    gainAt(static_cast<double>(lattice.stages[s].poleHz));
                                for (int g = 0; g < 16; ++g)
                                    gainAt(20.0 * std::pow(1000.0, static_cast<double>(g) / 15.0));
                            }
                    }

    const double tauMax = *std::max_element(tau.begin(), tau.end());
    int alike = 0;
    for (const double sectionTau : tau)
        alike += sectionTau >= 0.5 * tauMax ? 1 : 0;
    const int inARow = topology == Topology::parallel ? 1 : std::max(alike, 1);

    const double wet = fed * gain * out;
    double rings = 0.0;
    if (static_cast<double>(high[ParamId::mix]) > 0.0)
        rings += ringSeconds(tauMax, wet, inARow) + ringSeconds(poleTau(0.5, kDcBlockerHz, osRate), wet, 2);
    if (params.on(ParamId::subLock)) {
        const double split = std::clamp(static_cast<double>(low[ParamId::subSplit]), 40.0, 250.0);
        const double level = std::max(wet, fed * out);
        rings += ringSeconds(poleTau(hba::dsp::kButterworthQ, split, sr), level, 2) +
                 ringSeconds(poleTau(0.5, kRotatorLowestHz, sr), 2.0 * level, 1);
    }
    return static_cast<double>(engine.latencySamples()) / sr + kTailMargin * rings + kTailGuardSeconds;
}

std::vector<std::pair<std::string, pf::Preset>> factoryPresets() {
    std::vector<std::pair<std::string, pf::Preset>> presets;
    for (const auto& entry : std::filesystem::directory_iterator(PF_PRESET_DIR)) {
        if (entry.path().extension() != ".json")
            continue;
        std::ifstream in(entry.path(), std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        if (auto preset = pf::parsePreset(text.str()))
            presets.emplace_back(entry.path().stem().string(), *preset);
    }
    std::ranges::sort(presets, {}, &std::pair<std::string, pf::Preset>::first);
    return presets;
}

const pf::Preset& presetNamed(const std::vector<std::pair<std::string, pf::Preset>>& presets, const char* name) {
    const auto found = std::ranges::find(presets, std::string(name), &std::pair<std::string, pf::Preset>::first);
    REQUIRE(found != presets.end());
    return found->second;
}

bool readByTail(pf::ParamId id) {
    return std::ranges::find(pf::Engine::kTailParams, id) != pf::Engine::kTailParams.end();
}

std::uint32_t nextRand(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s;
}

float randUnit(std::uint32_t& s) { return static_cast<float>(nextRand(s) >> 8) * (1.0f / 16777216.0f); }

// Any value of `spec`: a step of a choice or a toggle, anywhere in a continuous range.
float anyValue(const pf::ParamSpec& spec, std::uint32_t& s) {
    const float at = spec.min + randUnit(s) * (spec.max - spec.min);
    return spec.kind == pf::ParamKind::continuous ? at : std::round(at);
}

} // namespace

TEST_CASE("Pole Field's tail reads no parameter but Engine::kTailParams", "[engine][tail]") {
    const auto presets = factoryPresets();
    pf::Engine engine;
    engine.prepare(48000.0, 256, 4);
    struct Base {
        const char* name;
        pf::Params params;
        pf::ModRoutes routes;
        pf::ImprintData imprint;
    };
    std::vector<Base> bases{{"the defaults", pf::Params::defaults(), pf::defaultRoutes(), {}}};
    for (const char* name : {"rectifier-vowel-shred", "imprint-talkbox", "parallel-choir"}) {
        const auto& preset = presetNamed(presets, name);
        bases.push_back({name, preset.params, preset.routes, preset.imprint});
    }
    for (const Base& base : bases) {
        const double tail = engine.tailSeconds(base.params, base.routes, base.imprint);
        for (const auto& spec : pf::kParams) {
            if (readByTail(spec.id))
                continue;
            for (const float value : {spec.min, spec.max}) {
                pf::Params moved = base.params;
                moved[spec.id] = value;
                INFO(base.name << ", " << spec.key << " at " << value
                               << ": a parameter the tail reads belongs in Engine::kTailParams, which the plug-in "
                                  "keys its kept tail on");
                CHECK(engine.tailSeconds(moved, base.routes, base.imprint) == tail);
            }
        }
    }
}

TEST_CASE("Pole Field's tail is the one every corner and every reach of Drive and Asym give", "[engine][tail]") {
    const auto presets = factoryPresets();
    REQUIRE(presets.size() >= 50);
    pf::Engine engine;
    engine.prepare(48000.0, 256, 4);
    for (const auto& [name, preset] : presets) {
        INFO(name);
        CHECK(engine.tailSeconds(preset.params, preset.routes, preset.imprint) ==
              Catch::Approx(scannedTailSeconds(engine, preset.params, preset.routes, preset.imprint)).epsilon(1e-12));
    }

    // Any setting of what the tail reads, routes reaching Drive, Asym, Spread and the morph from both ends, at
    // every rate the engine oversamples by.
    const pf::ImprintData imprint = presetNamed(presets, "imprint-talkbox").imprint;
    std::uint32_t seed = 0x7a11u;
    for (const int factor : {2, 4, 8}) {
        engine.prepare(factor == 8 ? 96000.0 : 44100.0, 256, factor);
        for (int trial = 0; trial < 40; ++trial) {
            pf::Params params = pf::Params::defaults();
            for (const pf::ParamId id : pf::Engine::kTailParams)
                params[id] = anyValue(pf::spec(id), seed);
            if (trial % 4 == 0)
                params[pf::ParamId::spread] = 0.0f;
            pf::ModRoutes routes = pf::defaultRoutes();
            int slot = 24;
            for (const pf::ParamId id :
                 {pf::ParamId::drive, pf::ParamId::asym, pf::ParamId::spread, pf::ParamId::morphX, pf::ParamId::res}) {
                const float amount = 2.0f * randUnit(seed) - 1.0f;
                if (randUnit(seed) < 0.6f)
                    routes[static_cast<std::size_t>(slot)] = pf::makeRoute(pf::ModSource::macro1, id, amount);
                ++slot;
            }
            INFO("factor " << factor << ", trial " << trial);
            CHECK(engine.tailSeconds(params, routes, imprint) ==
                  Catch::Approx(scannedTailSeconds(engine, params, routes, imprint)).epsilon(1e-12));
        }
    }
}
