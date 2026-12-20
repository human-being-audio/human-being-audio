// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "hx/engine.h"
#include "hx/preset.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

namespace {
void checkSequence(const hx::Preset& patch) {
    hx::Engine engine;
    engine.prepare(48000, 96);
    engine.setRoutes(patch.routes);
    engine.setModCurves(patch.curves);
    engine.noteOn(41, .88f, 1);
    hx::Transport transport{};
    transport.bpm = 150;
    transport.playing = true;
    // At 150 bpm each sixteenth is 50 blocks. Count only pitches heard through an open gate.
    std::array<float, 96> left{}, right{};
    std::array<int, 32> steps{};
    std::set<long> pitches;
    bool open = false, finite = true;
    double peak = 0, strongest = 0, weakest = 1;
    for (int block = 0; block < 32 * 50; ++block) {
        transport.ppq = block / 200.0;
        engine.process(patch.params, transport, {}, left.data(), right.data(), 96);
        for (std::size_t i = 0; i < left.size(); ++i) {
            finite &= std::isfinite(left[i]) && std::isfinite(right[i]);
            peak = std::max(peak, static_cast<double>(std::max(std::abs(left[i]), std::abs(right[i]))));
        }
        const auto& params = engine.telemetry().modulated;
        const auto level = params[hx::ParamId::oscBLevel];
        if (level < .1f)
            open = false;
        if (level > .4f && !open) {
            const auto pitch = std::lround(params[hx::ParamId::oscBPitch]);
            pitches.insert(pitch);
            steps[static_cast<std::size_t>(block / 50)] = 41 + static_cast<int>(pitch);
            open = true;
        }
        if (block % 50 == 49) {
            strongest = std::max(strongest, peak);
            weakest = std::min(weakest, peak);
            peak = 0;
        }
    }
    CHECK(finite);
    CHECK(std::count(steps.begin(), steps.begin() + 16, 0) <= 10);
    CHECK(std::equal(steps.begin(), steps.begin() + 16, steps.begin() + 16));
    CHECK(pitches.size() >= 3);
    CHECK(strongest > .1);
    CHECK(strongest < 1);
    CHECK(weakest < strongest * .7);
}

void checkArpeggio(const hx::Preset& patch) {
    REQUIRE(patch.params.choice(hx::ParamId::arpMode) != static_cast<int>(hx::ArpMode::off));
    REQUIRE(patch.params[hx::ParamId::arpLatch] == 0.f);
    hx::Engine engine;
    engine.prepare(48000, 96);
    engine.setRoutes(patch.routes);
    engine.setModCurves(patch.curves);
    for (int pitch : {53, 60, 56})
        engine.noteOn(pitch, .88f, 1);

    hx::Transport transport{150., 0., true};
    std::array<float, 96> left{}, right{};
    std::set<int> heard;
    float peak = 0;
    for (int block = 0; block < 800; ++block) {
        transport.ppq = block / 200.0;
        engine.process(patch.params, transport, {}, left.data(), right.data(), 96);
        const int note = engine.telemetry().arp.note;
        if (note >= 0)
            heard.insert(note % 12);
        peak = std::max(peak, engine.telemetry().peakL);
    }
    CHECK(heard == std::set<int>{0, 5, 8});
    CHECK(peak > .05f);
}
} // namespace

TEST_CASE("HBA-3X12 keeps a full bank with playable one-key sequences and held-chord arpeggios", "[engine][presets]") {
    const std::string root = std::string(HX_PRESET_DIR) + "/";
    std::ifstream order(root + "programs.txt");
    REQUIRE(order.good());
    std::set<std::string> names;
    int sequences = 0, arpeggios = 0;
    std::set<int> rhythms;
    for (std::string file; order >> file;) {
        CAPTURE(file);
        std::ifstream stream(root + file);
        REQUIRE(stream.good());
        std::ostringstream json;
        json << stream.rdbuf();
        std::string error;
        const auto patch = hx::parsePreset(json.str(), &error);
        INFO(error);
        REQUIRE(patch);
        CHECK(names.insert(patch->name).second);
        if (patch->category == "SEQ") {
            ++sequences;
            checkSequence(*patch);
        } else if (patch->category == "Arpeggios") {
            ++arpeggios;
            const int length = patch->params.choice(hx::ParamId::arpLength) + 1;
            bool rest = false, accented = false;
            for (int i = 0; i < length; ++i) {
                const int v = patch->params.choice(hx::arpStep(i));
                rest |= v == 0;
                accented |= v > hx::kArpUnity;
            }
            if (rest && accented)
                rhythms.insert(length);
            checkArpeggio(*patch);
        }
    }
    CHECK(names.size() >= 72);
    CHECK(sequences >= 11);
    CHECK(arpeggios >= 11);
    CHECK(rhythms.size() >= 4);
}
