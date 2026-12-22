// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "dp/instrument.h"
#include "instrument_filter.h"

#include <hba/dsp/probe.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

TEST_CASE("Diptych maps each instrument choice and its three controls to the native filter", "[engine]") {
    using M = hba::dsp::dual::FilterModel;
    constexpr std::array models{M::sineLp24, M::compLp24, M::edgeLp24, M::diode18, M::morph12, M::phaseWarp};
    for (int id = 1; id <= 6; ++id) {
        const auto spec = dp::InstrumentSpec{id, 1300.0, 0.4, 0.6}.nitride();
        CHECK(spec.model == models[static_cast<std::size_t>(id - 1)]);
        CHECK(spec.cutoffHz == 1300.0);
        CHECK(spec.resonance == 0.4);
        CHECK(spec.shape == 0.6);
        CHECK(spec.gainComp);
    }
    for (int id = 7; id < 7 + vn::kZModelCount; ++id) {
        for (double position : {0.0, 0.5, 1.0}) {
            const auto spec = dp::InstrumentSpec{id, 20.0 * std::pow(1000.0, position), 0.4, 0.6}.kymogram();
            CHECK(spec.model == id - 7);
            CHECK(spec.freq == Catch::Approx(position));
            CHECK(spec.transform == 0.4);
            CHECK(spec.morph == 0.6);
            CHECK(spec.twelve);
        }
    }
}

TEST_CASE("Every Nitride and Kymogram response matches the sound in gain and phase within 0.05 dB and 1/3 degree",
          "[truth]") {
    for (int id = 1; id < dp::kFirstKymogram + vn::kZModelCount; ++id) {
        for (double rate : {48000.0, 192000.0}) {
            const dp::InstrumentSpec spec{id, 1250.0, 0.56, rate == 48000.0 ? 0.2 : 0.88};
            dp::InstrumentFilter audio;
            audio.set(spec, rate);
            dp::InstrumentResponse picture;
            picture.set(spec, rate);
            const auto ir = hba::dsp::probe::impulseResponse(
                [&](double x) { return audio.process(x * 1.0e-4) * 1.0e4; }, rate, 16.0);
            CAPTURE(id, rate);
            REQUIRE(ir.diedAway);
            for (double hz : {40.0, 110.0, 310.0, 700.0, 1250.0, 2200.0, 5000.0, 11200.0, 18800.0}) {
                CAPTURE(hz);
                const auto measured = ir.responseAt(hz);
                const auto drawn = picture(hz);
                CHECK(std::abs(measured - drawn) <= 0.00577 * std::abs(drawn) + 3.0e-5);
            }
        }
    }
}

TEST_CASE("At a fixed setting each driven Kymogram matches its native cascade", "[engine]") {
    constexpr double rate = 96000.0;
    for (int id = dp::kFirstKymogram; id < dp::kInstrumentCount; ++id) {
        const dp::InstrumentSpec spec{id, 940.0, 0.76, 0.83};
        dp::InstrumentFilter filter;
        filter.set(spec, rate);
        const auto design = vn::zplane::design(spec.kymogram(), rate);
        std::array<vn::BiquadState, vn::zplane::kMaxSections> state{};
        double error = 0.0;
        for (int i = 0; i < 8192; ++i) {
            const double input = 2.0 * std::sin(0.011 * i);
            double native = input;
            for (std::size_t j = 0; j < state.size(); ++j) {
                native = state[j].process(design.sections[j], native);
                if (j + 1 < state.size())
                    native = hba::dsp::softS1Limit(native, vn::zplane::kStageCeiling);
            }
            const double out = filter.process(input);
            if (!std::isfinite(out))
                FAIL("Kymogram must remain finite under drive");
            error = std::max(error, std::abs(out - native));
        }
        CAPTURE(id);
        CHECK(error < 1.0e-8);
    }
}

TEST_CASE("A moving Kymogram settles at the new design and resetting it clears both the ramp and ringing", "[engine]") {
    constexpr double rate = 96000.0;
    const dp::InstrumentSpec end{20, 3200.0, 0.84, 0.9};
    dp::InstrumentFilter moving, still;
    still.set(end, rate);
    for (int i = 0; i < 256; ++i) {
        const double t = static_cast<double>(i) / 256.0;
        moving.set({20, 120.0 + 2800.0 * t, t, 1.0 - t}, rate);
        CHECK(std::isfinite(moving.process(std::sin(t * 16.0))));
    }
    moving.reset();
    moving.set({20, 450.0, 0.75, 0.3}, rate);
    for (int i = 0; i < 64; ++i) {
        moving.set(end, rate);
        CHECK(moving.process(0.0) == 0.0);
    }
    for (int i = 0; i < 512; ++i) {
        const double x = std::sin(0.14 * i);
        CHECK(moving.process(x) == still.process(x));
    }
}

TEST_CASE("Allpass Warp cannot pump its own ringing under full-range cutoff modulation", "[engine]") {
    constexpr double rate = 48000.0;
    const double step = hba::dsp::onePoleCoef(0.002, 1.0 / rate);
    dp::InstrumentFilter filter;
    double freq = 0.0, res = 0.0, shape = 0.0, peak = 0.0;
    for (int i = 0; i < 48000; ++i) {
        const double phase = hba::dsp::kTwoPi * i / rate;
        const auto square = [phase](double hz) { return std::sin(phase * hz) > 0.0 ? 1.0 : 0.0; };
        freq += step * (square(127.0) - freq);
        res += step * (square(53.0) - res);
        shape += step * (square(183.0) - shape);
        filter.set({22, 20.0 * std::pow(1000.0, freq), res, shape}, 4.0 * rate);
        const double input = i < 24000 ? std::sin(phase * 87.0) : 0.0;
        for (int j = 0; j < 4; ++j) {
            const double out = filter.process(input);
            if (!std::isfinite(out))
                FAIL("Moving Kymogram poles must keep their state finite");
            peak = std::max(peak, std::abs(out));
        }
    }
    CHECK(peak < vn::zplane::kStageCeiling);
}
