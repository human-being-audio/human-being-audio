// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// One set of engines per voice, separate from the note state a steal can clear on the audio thread.
#pragma once

#include "vn/modulation.h"
#include "vn/sample.h"
#include "vn/sample_engine.h"
#include "vn/telemetry.h"

#include <hba/dsp/grain_engine.h>
#include <hba/dsp/partial_engine.h>
#include <hba/dsp/spectral_engine.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <tuple>

namespace vn {

struct SampleCell {
    hba::dsp::GrainEngine granular;
    hba::dsp::PartialEngine additive;
    hba::dsp::SpectralEngine spectral;
    hba::dsp::GrainEngine::Params grain;
    hba::dsp::PartialEngine::Params partial;
    hba::dsp::SpectralEngine::Params spectrum;
    hba::dsp::SampleView view;
    Params played;
    double pitch = 1.0;
    double outputRate = 48000.0;
    double position = 0.0;
    bool reverse = false;
    bool starting = true;
    static constexpr int kMaxRun = 32;
    std::array<float, kMaxRun> left{}, right{};
    int at = 0, count = 0;

    void prepare(double rate) {
        granular.prepare(rate);
        additive.prepare(rate);
        spectral.prepare(rate);
    }

    void setRows(const Params& p, const ModSums& sums) noexcept HBA_NONBLOCKING {
        for (const auto field : hba::core::kSampleOrder) {
            const auto id = sampleParam(field);
            played[id] = clampValue(spec(id), static_cast<float>(Matrix::moved(p, sums, id)));
        }
    }

    // The frames the engines may read, and the loop unless the window plays once.
    void setWindow(double a, double b, bool once, bool pingPong) noexcept HBA_NONBLOCKING {
        view.first = static_cast<std::size_t>(a);
        view.frames = static_cast<std::size_t>(b);
        if (!once) {
            view.loopA = a;
            view.loopB = b;
            view.wrap = pingPong ? hba::dsp::LoopWrap::pingPong : hba::dsp::LoopWrap::loop;
        }
    }

    void configure(SampleEngine which, const SampleData& source, double a, double b, bool once, bool pingPong,
                   bool budget) noexcept HBA_NONBLOCKING {
        at = count = 0;
        view = sampleView(source);
        setWindow(a, b, once, pingPong);
        switch (which) {
        case SampleEngine::granular:
            grain = grainParams(played);
            grain.budget = budget;
            break;
        case SampleEngine::additive:
            partial = partialParams(played);
            break;
        case SampleEngine::spectral:
            spectrum = spectralParams(played);
            break;
        case SampleEngine::classic:
            break;
        }
    }

    // A run lasts only while the converter clock, speed and pitch are steady, up to the next
    // control boundary or turn. During a glide each tick reads its own pitch and moves the head itself.
    std::array<float, 2> tick(SampleEngine which, const SampleData& source, const hba::dsp::SampleHead& head,
                              double rate, double pitchRatio, std::uint32_t seed,
                              double remaining) noexcept HBA_NONBLOCKING {
        position = head.position;
        if (at < count)
            return next();
        count = static_cast<int>(std::clamp(remaining, 1.0, static_cast<double>(kMaxRun)));
        at = 0;
        if (head.step != 0.0 && count > 1) {
            const double turn = view.wrap == hba::dsp::LoopWrap::pingPong ? hba::dsp::kPingPongTurn : 0.0;
            const double room = head.step > 0.0 ? static_cast<double>(view.frames) - turn - head.position
                                                : head.position - static_cast<double>(view.first) + turn;
            // Leave the last tick before the turn to the voice, including any rounding error in room.
            count = static_cast<int>(std::clamp(room / std::abs(head.step), 1.0, static_cast<double>(count)));
        }
        // At extreme tunings the picture must use the engine's actual pitch limit too.
        const double limit = which == SampleEngine::additive ? 256.0 : 64.0;
        pitch = std::clamp(pitchRatio, 1.0 / limit, limit);
        outputRate = rate;
        const auto render = [&](auto& engine, const auto& file, const auto& rows) noexcept HBA_NONBLOCKING {
            if (starting)
                engine.start(file, head, rate, seed);
            engine.render(file, head, rate, pitch, rows, left.data(), right.data(), count);
        };
        switch (which) {
        case SampleEngine::granular:
            render(granular, view, grain);
            break;
        case SampleEngine::additive:
            render(additive, hba::dsp::PartialView{source.partials.get(), view}, partial);
            break;
        case SampleEngine::spectral:
            render(spectral, view, spectrum);
            break;
        case SampleEngine::classic:
            break;
        }
        starting = false;
        reverse = hba::dsp::readDirection(head) < 0;
        return next();
    }

    std::array<float, 2> next() noexcept HBA_NONBLOCKING {
        const auto index = static_cast<std::size_t>(at++);
        return {left[index], right[index]};
    }

    void report(SampleEngine which, double length, TelemetrySnapshot& t,
                Params& modulated) const noexcept HBA_NONBLOCKING {
        if (starting)
            return;
        t.leadEngine = which;
        t.leadPitch = pitch;
        t.leadRate = outputRate;
        t.leadReverse = reverse;
        t.leadLoop = view.wrap != hba::dsp::LoopWrap::none;
        t.leadPingPong = view.wrap == hba::dsp::LoopWrap::pingPong;
        for (const auto field : hba::core::kSampleOrder) {
            const auto id = sampleParam(field);
            modulated[id] = played[id];
        }
        if (which == SampleEngine::granular) {
            hba::dsp::GrainEngine::Report r;
            granular.report(r, hba::dsp::GrainEngine::MarkAt::played);
            static_assert(std::tuple_size_v<decltype(r.grains)> == std::tuple_size_v<decltype(t.grains)>);
            static_assert(std::tuple_size_v<decltype(r.density)> == std::tuple_size_v<decltype(t.tapShare)>);
            t.grainCount = r.count;
            for (int k = 0; k < r.count; ++k) {
                const auto i = static_cast<std::size_t>(k);
                const auto& g = r.grains[i];
                t.grains[i] = {static_cast<float>(g.position / length),
                               static_cast<float>(g.span / view.rate),
                               g.level,
                               g.age,
                               static_cast<int>(g.taper),
                               g.tap};
            }
            for (std::size_t i = 0; i < t.tapShare.size(); ++i)
                t.tapShare[i] = static_cast<float>(hba::dsp::grainTapShare(r.density[i], grain.density, r.waiting[i]));
        } else if (which == SampleEngine::spectral) {
            hba::dsp::SpectralEngine::Report r;
            spectral.report(r);
            t.spectralLevel = r.level;
        }
    }
};

} // namespace vn
