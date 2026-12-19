// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dry_audition.h"
#include "offline.h"
#include "tf/preset.h"

#include <hba/core/test/sweep.h>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace tf;
using hba::core::test::DryAudition;

// Factory sounds whose voices reach full scale with Space and the limiter out. Each is a preset to fix, not a
// tolerance: the test fails when one of them plays below full scale dry, so it comes off the list.
constexpr std::array<std::string_view, 3> kOverFullScaleDry{"Rail Bell", "Silk Shaker", "Folding Map"};

std::vector<Preset> factoryBank() {
    const std::string root = std::string(TF_PRESET_DIR) + "/";
    std::ifstream order(root + "programs.txt");
    std::vector<Preset> bank;
    for (std::string file; order >> file;) {
        std::ifstream stream(root + file);
        std::ostringstream json;
        json << stream.rdbuf();
        if (auto preset = parsePreset(json.str()))
            bank.push_back(std::move(*preset));
    }
    return bank;
}

std::string detailOf(const Preset& preset, const offline::Setup& setup) {
    char text[160];
    std::snprintf(text, sizeof text, "%s; %s at %.0f bpm; output %.1f dB", preset.category.c_str(),
                  setup.phrase.c_str(), setup.bpm, static_cast<double>(preset.params[ParamId::outputGain]));
    return text;
}

void write(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path) << text;
}

constexpr std::size_t kAuditionSlices = 8;
constexpr std::size_t kDryMatchSlices = 4;

// Stride across the sorted bank so heavy polyphonic categories spread evenly across slices.
void checkDryAuditionSlice(std::size_t slice) {
    const auto bank = factoryBank();
    REQUIRE(bank.size() >= 100);
    const std::size_t stride = kAuditionSlices * static_cast<std::size_t>(hba::core::test::sweepStep(25));
    std::vector<DryAudition> rows;
    for (std::size_t i = slice; i < bank.size(); i += stride) {
        const Preset& preset = bank[i];
        auto setup = offline::audition(preset);
        const auto designed = offline::render(preset, setup);
        setup.dry = true;
        const auto dry = offline::render(preset, setup);
        auto row = hba::core::test::auditionDry(preset.name, {designed.left, designed.right}, {dry.left, dry.right},
                                                designed.limiterGrDb, setup.sampleRate);
        row.detail = detailOf(preset, setup);
        CAPTURE(row.sound, row.dry.peakDb, row.dry.rmsDb);
        CHECK(row.finite());
        CHECK(row.sounds());
        const bool listed =
            std::find(kOverFullScaleDry.begin(), kOverFullScaleDry.end(), preset.name) != kOverFullScaleDry.end();
        if (listed) {
            INFO("plays below full scale dry now: take it off kOverFullScaleDry");
            CHECK_FALSE(row.belowFullScale());
        } else {
            INFO("reaches full scale with Space and the limiter out: bring the preset's level down until it peaks "
                 "below 0 dBFS dry");
            CHECK(row.belowFullScale());
        }
        rows.push_back(std::move(row));
    }

    if (hba::core::test::sweepsSampled())
        return;
    const std::filesystem::path dir = TF_DRY_AUDITION_DIR;
    const std::string suffix = std::to_string(slice + 1);
    write(dir / ("dry-audition-" + suffix + ".tsv"), hba::core::test::dryAuditionTable(rows));
    std::ostringstream spreads;
    spreads.setf(std::ios::fixed);
    spreads.precision(2);
    spreads << "measure\tleast\tmedian\tninetieth\tmost\n";
    const auto spread = [&](const char* name, auto value) {
        std::vector<float> values;
        for (const auto& row : rows)
            values.push_back(value(row));
        const auto s = hba::core::test::spreadOf(values);
        spreads << name << '\t' << s.least << '\t' << s.median << '\t' << s.ninetieth << '\t' << s.most << '\n';
    };
    spread("dry peak dBFS", [](const DryAudition& r) { return r.dry.peakDb; });
    spread("RMS change dB", [](const DryAudition& r) { return r.rmsChangeDb(); });
    spread("loudest 100 ms change dB", [](const DryAudition& r) { return r.dry.loudestDb - r.designed.loudestDb; });
    spread("designed limiter GR dB", [](const DryAudition& r) { return r.limiterGrDb; });
    spread("Bark distance dB", [](const DryAudition& r) { return r.barkDistanceDb; });
    write(dir / ("dry-audition-spread-" + suffix + ".tsv"), spreads.str());
}

// What a player can reach in the plug-in today: the three Space mixes at zero with every route into them removed,
// and Limit off. That it plays the stopped chain sample for sample shows each Space stage passes its input
// untouched at zero.
Preset withSpaceAndLimiterOff(Preset preset) {
    for (const ParamId id : {ParamId::chorusMix, ParamId::phaserMix, ParamId::echoMix}) {
        preset.params[id] = 0.0f;
        for (auto& route : preset.routes)
            if (route.dest == Matrix::destFor(id))
                route.amount = 0.0f;
    }
    preset.params[ParamId::limit] = 0.0f;
    return preset;
}

void checkDryMatchesSpaceOffSlice(std::size_t slice) {
    const auto bank = factoryBank();
    REQUIRE(bank.size() >= 100);
    const std::size_t stride = kDryMatchSlices * static_cast<std::size_t>(hba::core::test::sweepStep(25));
    for (std::size_t i = slice; i < bank.size(); i += stride) {
        CAPTURE(bank[i].name);
        auto setup = offline::audition(bank[i]);
        setup.seconds = std::min(setup.seconds, 3.0);
        const auto off = offline::render(withSpaceAndLimiterOff(bank[i]), setup);
        setup.dry = true;
        const auto stopped = offline::render(bank[i], setup);
        CHECK(std::any_of(stopped.left.begin(), stopped.left.end(), [](float x) { return x != 0.0f; }));
        CHECK(off.left == stopped.left);
        CHECK(off.right == stopped.right);
    }
}

// Split into strided slices so ctest -j 4 renders the 100-preset bank evenly across all cores and stays well below
// the 60 s per-test budget on 2-core CI runners.
TEST_CASE("Dry audition: factory sounds (1/8) stopped at the voice sum are finite, sound and stay below full scale",
          "[engine][presets][dry]") {
    checkDryAuditionSlice(0);
}
TEST_CASE("Dry audition: factory sounds (2/8) stopped at the voice sum are finite, sound and stay below full scale",
          "[engine][presets][dry]") {
    checkDryAuditionSlice(1);
}
TEST_CASE("Dry audition: factory sounds (3/8) stopped at the voice sum are finite, sound and stay below full scale",
          "[engine][presets][dry]") {
    checkDryAuditionSlice(2);
}
TEST_CASE("Dry audition: factory sounds (4/8) stopped at the voice sum are finite, sound and stay below full scale",
          "[engine][presets][dry]") {
    checkDryAuditionSlice(3);
}
TEST_CASE("Dry audition: factory sounds (5/8) stopped at the voice sum are finite, sound and stay below full scale",
          "[engine][presets][dry]") {
    checkDryAuditionSlice(4);
}
TEST_CASE("Dry audition: factory sounds (6/8) stopped at the voice sum are finite, sound and stay below full scale",
          "[engine][presets][dry]") {
    checkDryAuditionSlice(5);
}
TEST_CASE("Dry audition: factory sounds (7/8) stopped at the voice sum are finite, sound and stay below full scale",
          "[engine][presets][dry]") {
    checkDryAuditionSlice(6);
}
TEST_CASE("Dry audition: factory sounds (8/8) stopped at the voice sum are finite, sound and stay below full scale",
          "[engine][presets][dry]") {
    checkDryAuditionSlice(7);
}

TEST_CASE("Dry audition: stopping at the voice sum matches Space at zero and Limit off (1/4)",
          "[engine][presets][dry]") {
    checkDryMatchesSpaceOffSlice(0);
}
TEST_CASE("Dry audition: stopping at the voice sum matches Space at zero and Limit off (2/4)",
          "[engine][presets][dry]") {
    checkDryMatchesSpaceOffSlice(1);
}
TEST_CASE("Dry audition: stopping at the voice sum matches Space at zero and Limit off (3/4)",
          "[engine][presets][dry]") {
    checkDryMatchesSpaceOffSlice(2);
}
TEST_CASE("Dry audition: stopping at the voice sum matches Space at zero and Limit off (4/4)",
          "[engine][presets][dry]") {
    checkDryMatchesSpaceOffSlice(3);
}

} // namespace
