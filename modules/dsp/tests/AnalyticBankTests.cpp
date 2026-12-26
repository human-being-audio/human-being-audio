// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/dsp/analytic_bank.h>
#include <hba/dsp/control.h>
#include <hba/dsp/dual_filter.h>
#include <hba/dsp/ensemble_space.h>
#include <hba/dsp/log_spectrum.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

TEST_CASE("Independent quadrature rotates every partial by the same angle", "[dsp]") {
    using Bank = hba::dsp::AnalyticBank<2, 1024, 3, 3, 4, 5>;
    Bank bank;
    bank.prepare([](int frame, int h) { return (frame == 0 ? 0.5 : 1.0) / h; });
    for (double phase : {0.0, 0.174, 0.3125, 0.9999}) {
        const auto wave = bank.read(phase, 0.5, 10.0);
        for (double twist : {0.0, 0.39, 1.23, 2.8}) {
            double ref = 0;
            for (int h = 3; h <= 5; ++h)
                ref += 0.75 * std::sin(hba::dsp::kTwoPi * phase * h + twist) / h;
            CHECK(wave.sine * std::cos(twist) + wave.cosine * std::sin(twist) == Catch::Approx(ref).margin(0.00004));
        }
    }
}

TEST_CASE("Analytic bands fade out before the upper harmonic limit and have no mip discontinuities", "[dsp]") {
    hba::dsp::AnalyticBank<2, 1024, 3, 3, 4, 5> bank;
    bank.prepare([](int, int) { return 1.0; });
    CHECK(bank.read(0, 1, 2.99).cosine == 0);
    CHECK(bank.read(0, 0, 6.0).cosine == Catch::Approx(3.0));
    for (double edge : {3, 4, 5, 6}) {
        CHECK(bank.read(0, 1, edge).cosine == Catch::Approx(edge - 3.0).margin(1e-6));
        CHECK(bank.read(0, 1, edge + 1e-5).cosine == Catch::Approx(bank.read(0, 1, edge - 1e-5).cosine).margin(3e-5));
    }
}

TEST_CASE("A shared dual stage at bypass and a muted ensemble chain preserve stereo", "[dsp]") {
    using namespace hba::dsp;
    dual::FilterSpec flat{dual::FilterModel::bypass};
    dual::DualFilterChannel channel;
    SymphonicEnsemble ensemble;
    StereoPhaser6 phaser;
    HadamardCrystalEcho echo;
    ensemble.prepare(48000);
    echo.prepare(48000);
    double left =
        channel.process(flat, flat, dual::FilterRouting::series, 0, dual::DriveMode::clean, 0, 48000, 0.15, 0.25);
    double right = -0.2;
    ensemble.process(48000, 0, 0.5, 1.0, left, right);
    phaser.process(48000, 0, 1.0, 0.4, left, right);
    echo.process(48000, 0, 0.25, 0.4, 0.4, 0.4, left, right);
    CHECK(left == Catch::Approx(0.4));
    CHECK(right == Catch::Approx(-0.2));
}

TEST_CASE("A logarithmic spectrum reports a sustained tone, then fully settles", "[dsp]") {
    hba::dsp::LogSpectrum<48> analyzer;
    analyzer.prepare(48000);
    for (int n = 0; n < 4096; ++n)
        analyzer.push(static_cast<float>(std::sin(hba::dsp::kTwoPi * 0.1 * n)));
    const auto& bins = analyzer.smoothed;
    const auto index = std::max_element(bins.begin(), bins.end()) - bins.begin();
    CHECK(index == Catch::Approx(47 * std::log(4800.0 / 24.0) / std::log(18000.0 / 24)).margin(0.55));
    for (int n = 0; n < 16384; ++n)
        analyzer.push(0.0f);
    CHECK(*std::max_element(bins.begin(), bins.end()) == 0.0f);
}

TEST_CASE("A prepared spectrum interpolates coherently across multiple table resolutions", "[dsp]") {
    hba::dsp::AnalyticBank<4, 256, 1, 1, 2> lower;
    hba::dsp::AnalyticBank<4, 512, 3, 3, 4> upper;
    auto series = [](int frame, int) { return 0.25 * frame; };
    lower.prepare(series);
    upper.prepare(series);
    const hba::dsp::AnalyticFrame<4> frame(0.5);
    CHECK(lower.read(0, frame, 5).cosine == Catch::Approx(0.75));
    CHECK(upper.read(0, frame, 5).cosine == Catch::Approx(0.75));
    CHECK(lower.read(-1e-19, frame, 5).cosine == Catch::Approx(0.75));
}

TEST_CASE("The indicated harmonic roll-off matches the cycle measured at every mip blend", "[dsp]") {
    using Bank = hba::dsp::AnalyticBank<2, 256, 3, 3, 5, 7>;
    Bank bank;
    bank.prepare([](int, int) { return 1.0; });
    for (double limit : {2.9, 3., 3.5, 5.0, 6.5, 7., 7.5, 8., 16.}) {
        for (int h = 1; h < 9; ++h) {
            double measured = 0;
            for (int i = 0; i < 256; ++i) {
                const double phase = i / 256.;
                measured += bank.read(phase, 0.7, limit).sine * std::sin(hba::dsp::kTwoPi * phase * h);
            }
            CAPTURE(h, limit);
            CHECK(measured / 128. == Catch::Approx(Bank::weight(h, limit)).margin(2.e-6));
        }
    }
}

TEST_CASE("Crystal Echo reaches the selected whole note, including slow tempi and high sample rates", "[dsp]") {
    auto checkTap = [](int sampleRate, int seconds) {
        CAPTURE(sampleRate, seconds);
        hba::dsp::HadamardCrystalEcho echo;
        echo.prepare(sampleRate);
        int firstLeft = -1, firstRight = -1;
        const int frames = sampleRate * seconds;
        for (int n = 0; n <= frames; ++n) {
            double l = n == 0 ? 0.5 : 0., r = l;
            echo.process(sampleRate, 1., seconds, 0., 0., 0., l, r);
            if (n > 0 && l > 0.1 && firstLeft < 0)
                firstLeft = n;
            if (n > 0 && r > 0.1 && firstRight < 0)
                firstRight = n;
        }
        CHECK(firstLeft == frames);
        CHECK(firstRight == frames * 3 / 4);
    };
    checkTap(48000, 12);
    checkTap(192000, 4);
}

TEST_CASE("The ensemble's last tap arrives at the same time at every sample rate", "[dsp]") {
    // An impulse played as the left side's third tap reaches its longest, 24.3 ms: when its wet sound last peaks.
    const auto lastArrivalMs = [](double rate) {
        hba::dsp::SymphonicEnsemble ensemble;
        ensemble.prepare(rate);
        constexpr double kLfoHz = 0.5;
        const int impulse = static_cast<int>(rate * 210. / 360. / kLfoHz);
        const int frames = static_cast<int>(rate * 0.04);
        std::vector<double> wet;
        for (int n = 0; n < impulse + frames; ++n) {
            double l = n == impulse ? 1. : 0., r = 0.;
            ensemble.process(rate, 1., 1., kLfoHz, l, r);
            if (n > impulse)
                wet.push_back(std::abs(l));
        }
        const double loud = 0.5 * *std::max_element(wet.begin(), wet.end());
        const auto last = std::find_if(wet.rbegin(), wet.rend(), [loud](double x) { return x > loud; });
        return static_cast<double>(wet.rend() - last) * 1000. / rate;
    };
    const double at48 = lastArrivalMs(48000);
    CHECK(at48 == Catch::Approx(24.3).margin(0.15));
    for (const double rate : {192000., 384000., 768000.}) {
        CAPTURE(rate);
        CHECK(lastArrivalMs(rate) == Catch::Approx(at48).margin(0.08));
    }
}

TEST_CASE("Crystal Echo's diffusion lines keep their lengths at every sample rate", "[dsp]") {
    // With no feedback nothing in the loop depends on the rate but the lengths, all whole samples at these rates.
    const auto cloud = [](int times) {
        hba::dsp::HadamardCrystalEcho echo;
        const double rate = 48000. * times;
        echo.prepare(rate);
        std::vector<double> heard;
        for (int n = 0; n < 9600 * times; ++n) {
            double l = n == 0 ? 0.5 : 0., r = l;
            echo.process(rate, 1., 0.02, 0., 1., 0., l, r);
            if (n % times == 0) {
                heard.push_back(l);
                heard.push_back(r);
            }
        }
        return heard;
    };
    const auto at48 = cloud(1);
    for (const int times : {4, 8, 16}) {
        CAPTURE(times);
        CHECK(cloud(times) == at48);
    }
}

TEST_CASE("One muted sample invalidates both Crystal Echo taps and the diffusion field", "[dsp]") {
    hba::dsp::HadamardCrystalEcho echo;
    echo.prepare(48000);
    for (int n = 0; n < 12000; ++n) {
        double l = 0.2, r = -0.12;
        echo.process(48000, 1., 0.04001, 0.6, 0.8, 0.2, l, r);
    }
    double peak = 0.;
    for (int n = 0; n < 4000; ++n) {
        double l = 0., r = 0.;
        echo.process(48000, n == 0 ? 0. : 1., 0.04001, 0.6, 0.8, 0.2, l, r);
        peak = std::max({peak, std::abs(l), std::abs(r)});
    }
    CHECK(peak == 0.);
}

TEST_CASE("Crystal Echo's highest decaying feedback dies away, and little more would grow", "[dsp]") {
    using Echo = hba::dsp::HadamardCrystalEcho;
    // Quiet enough for the loop's limiters to add nothing: the level in the last second over the level five before it.
    const auto growth = [](double rate, double seconds, double feedback, double diffusion, double damp) {
        Echo echo;
        echo.prepare(rate);
        const int second = static_cast<int>(rate);
        double early = 0., late = 0.;
        for (int n = 0; n < 10 * second; ++n) {
            const double in = n == 0 ? 0.001 : 0.;
            double l = in, r = in;
            echo.process(rate, 1., seconds, feedback, diffusion, damp, l, r);
            const double energy = (l - in) * (l - in) + (r - in) * (r - in);
            if (n >= 9 * second)
                late += energy;
            else if (n >= 4 * second && n < 5 * second)
                early += energy;
        }
        return std::sqrt(late / early);
    };
    struct Loop {
        double diffusion, damp, seconds;
    };
    for (const auto& loop : {Loop{1., 0., .04}, {1., .2, .04}, {1., .42, .1}, {1., .7, .1}, {.95, 0., .04}}) {
        CAPTURE(loop.diffusion, loop.damp, loop.seconds);
        const double most = Echo::decayingFeedback(.9, loop.diffusion, loop.damp);
        CHECK(most < .9);
        for (const double rate : {44100., 48000.})
            CHECK(growth(rate, loop.seconds, most, loop.diffusion, loop.damp) < .8);
        CHECK(growth(48000., loop.seconds, 1.06 * most, loop.diffusion, loop.damp) > 1.);
    }
}

TEST_CASE("Crystal Echo leaves feedback alone wherever the repeats already die away", "[dsp]") {
    using Echo = hba::dsp::HadamardCrystalEcho;
    for (int step = 0; step <= 20; ++step) {
        const double damp = step / 20.;
        CAPTURE(damp);
        for (const double diffusion : {0., .3, .6, .8, .85})
            CHECK(Echo::decayingFeedback(.9, diffusion, damp) == .9);
        CHECK(Echo::decayingFeedback(.77, 1., damp) == .77);
    }
    CHECK(Echo::decayingFeedback(.9, 1., 1.) == .9);
}

TEST_CASE("Crystal Echo's tail lasts until a held note's repeats are 60 dB down", "[dsp]") {
    using Echo = hba::dsp::HadamardCrystalEcho;
    // Notes near the loop's slowest modes, held until the echo has filled.
    struct Note {
        double diffusion, damp, feedback, seconds, midi, rate = 48000.;
    };
    for (const auto& n : {Note{1., .35, .9, .25, 73.},
                          {1., .7, .9, .1, 73.},
                          {1., 0., .9, .5, 99.},
                          {.9, 0., .9, .5, 99.},
                          {.95, .35, .9, .05, 73.},
                          {1., .35, .75, .1, 73.},
                          {.9, .7, .9, .25, 73.},
                          {0., .35, .9, .25, 60.},
                          {1., 0., 0., .25, 85.},
                          {1., .7, .9, .25, 73., 44100.}}) {
        CAPTURE(n.diffusion, n.damp, n.feedback, n.seconds, n.midi, n.rate);
        const double rate = n.rate;
        Echo echo;
        echo.prepare(rate);
        const double feedback = Echo::decayingFeedback(n.feedback, n.diffusion, n.damp);
        const double hz = 440. * std::exp2((n.midi - 69.) / 12.);
        const auto play = [&](int frame, double level) {
            double l = level * std::sin(6.283185307179586 * hz * frame / rate), r = l;
            echo.process(rate, 1., n.seconds, feedback, n.diffusion, n.damp, l, r);
            return std::max(std::abs(l), std::abs(r));
        };
        double held = 0.;
        const int on = static_cast<int>(rate * std::max(1., 3. * n.seconds));
        for (int i = 0; i < on; ++i)
            held = std::max(held, play(i, .15));
        const double tail = Echo::tailSeconds(n.seconds, n.feedback, n.diffusion, n.damp);
        const int frames = static_cast<int>(rate * (tail + 2. * n.seconds));
        int last = 0;
        for (int i = 0; i < frames; ++i)
            if (play(i, 0.) > 1.e-3 * held)
                last = i;
        CHECK(last / rate <= tail);
    }
    // Without Diffusion it is the tap's own repeats and no longer, as a host renders all of it: .9^66 is -60 dB.
    CHECK(Echo::tailSeconds(.25, .9, 0., .35) == Catch::Approx(67. * .25));
}

TEST_CASE("Every log spectrum hop matches the windowed DFT including the unfinished first window", "[dsp]") {
    constexpr int bins = 13, length = 64;
    hba::dsp::LogSpectrum<bins, length> analyzer;
    for (double rate : {22050., 48000., 96000.}) {
        analyzer.prepare(rate);
        std::array<float, bins> expected{};
        std::array<float, length> history{};
        for (int n = 0; n < 6 * length; ++n) {
            const float sample = static_cast<float>(0.38 * std::sin(0.08 * n) + 0.23 * std::cos(0.61 * n));
            history[static_cast<std::size_t>(n % length)] = sample;
            analyzer.push(sample);
            if ((n + 1) % (length / 2) != 0) {
                CHECK(analyzer.smoothed == expected);
                continue;
            }
            for (std::size_t b = 0; b < bins; ++b) {
                const double hz = 24. * std::pow(750., static_cast<double>(b) / (bins - 1));
                const double angle = hba::dsp::kTwoPi * std::min(hz, 0.48 * rate) / rate;
                double re = 0., im = 0.;
                for (std::size_t j = 0; j < length; ++j) {
                    const double v =
                        history[(static_cast<std::size_t>(n + 1) + j) % length] * static_cast<double>(analyzer.hann[j]);
                    re += v * std::cos(angle * static_cast<double>(j));
                    im -= v * std::sin(angle * static_cast<double>(j));
                }
                const double db = 20. * std::log10(std::max(1.e-5, std::hypot(re, im) * (2. / length)));
                const float norm = static_cast<float>(std::clamp((db + 66.) / 60., 0., 1.));
                auto& cur = expected[b];
                cur += (norm > cur ? 0.55f : 0.16f) * (norm - cur);
                CAPTURE(rate, n, b);
                CHECK(analyzer.smoothed[b] == Catch::Approx(cur).margin(1.e-6));
            }
            expected = analyzer.smoothed;
        }
    }
}

TEST_CASE("A prepared harmonic limit gives both oscillator phases the same band fade", "[dsp]") {
    using Bank = hba::dsp::AnalyticBank<2, 256, 3, 3, 5, 7>;
    Bank bank;
    bank.prepare([](int frame, int h) { return (1. + frame) / h; });
    const hba::dsp::AnalyticFrame<2> frame(.36);
    for (const double limit : {2., 3., 3.35, 4.9, 5., 6.99, 7., 7.92, 8., 50.}) {
        const auto band = bank.select(limit);
        CHECK(band.active() == (limit > 3.));
        for (const double phase : {-1.25, 0., .375, .625, 1.125}) {
            const auto wave = bank.read(phase, frame, band);
            double sine = 0., cosine = 0.;
            for (int h = 3; h <= 7; ++h) {
                const double amp = 1.36 / h * Bank::weight(h, limit);
                sine += amp * std::sin(hba::dsp::kTwoPi * h * phase);
                cosine += amp * std::cos(hba::dsp::kTwoPi * h * phase);
            }
            CAPTURE(limit, phase);
            CHECK(wave.sine == Catch::Approx(sine).margin(1e-6));
            CHECK(wave.cosine == Catch::Approx(cosine).margin(1e-6));
        }
    }
}
