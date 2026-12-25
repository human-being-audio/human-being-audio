// SPDX-License-Identifier: GPL-3.0-or-later
// What the tuning host tells a product of its MTS-ESP master (hba/host/tuning.h): each instrument with a WAV drag-out
// throws its renders away at every change it is told of. How a tuning sounds is hba/host/test/tuning_probe.h's.
#include <hba/host/tuning.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>

namespace {

// A master whose keys lie `centsPerKey` apart, one of them saying what is no frequency.
struct Master {
    double centsPerKey = 100.0;
    double key0Hz = 0.0;
    const char* name = "";

    hba::host::MtsProvider provider() noexcept {
        return {this,
                [](void*, MTSClient*) noexcept { return true; },
                [](void*, MTSClient*) noexcept { return false; },
                [](void* user, MTSClient*, char note, signed char) noexcept {
                    const auto& master = *static_cast<const Master*>(user);
                    return note == 0 ? master.key0Hz : 440.0 * std::exp2((note - 69) * master.centsPerKey / 1200.0);
                },
                [](void*, MTSClient*, char, signed char) noexcept { return false; },
                [](void* user, MTSClient*) noexcept { return static_cast<const Master*>(user)->name; },
                nullptr};
    }
};

} // namespace

TEST_CASE("A master's scale is told once, however far past hearing it runs", "[tuning]") {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::ValueTree state("State");
    hba::host::TuningHost tuning(state);
    Master master;
    int changes = 0;
    tuning.onChange = [&] { ++changes; };
    const auto play = [&](int blocks) {
        changes = 0;
        for (int i = 0; i < blocks; ++i) {
            const auto& table = tuning.syncForBlock(440.0, false, {});
            CHECK(table.keyHz[69] == 440.0);
            tuning.pollExternalChange();
        }
        return changes;
    };

    for (const double cents : {100.0, 146.304, 240.0}) { // 12-TET, Bohlen-Pierce, five to the octave
        for (const double none : {0.0, std::numeric_limits<double>::infinity()}) {
            INFO(cents << " cents a key, key 0 at " << none << " Hz");
            master = {.centsPerKey = cents, .key0Hz = none};
            tuning.setMtsProvider(master.provider());
            CHECK(play(1) >= 1);
            CHECK(play(20) == 0);
        }
    }
    master.centsPerKey = 171.43; // a retune is still told
    CHECK(play(1) >= 1);
    CHECK(play(20) == 0);
    tuning.setMtsProvider(hba::host::MtsProvider::live());
}

TEST_CASE("A master's long scale name is shortened between characters, never inside one", "[tuning]") {
    juce::ScopedJuceInitialiser_GUI gui;
    juce::ValueTree state("State");
    hba::host::TuningHost tuning(state);
    // The 27th byte falls inside the é, which takes two.
    Master master{.name = "Quarter-comma mean tones, \xc3\xa9gal"};
    tuning.setMtsProvider(master.provider());
    CHECK(tuning.mtsScaleName() == "Quarter-comma mean tones, \xe2\x80\xa6");
    master.name = "Bohlen-Pierce";
    CHECK(tuning.mtsScaleName() == "Bohlen-Pierce");
    tuning.setMtsProvider(hba::host::MtsProvider::live());
}
