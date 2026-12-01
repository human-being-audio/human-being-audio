// SPDX-License-Identifier: AGPL-3.0-or-later
#include "sb/anatomy_render.h"

#include "sb/engine.h"

#include <hba/dsp/hit_grid.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <thread>
#include <utility>

namespace sb {

namespace {
constexpr int kColumns = Anatomy::kColumns;
constexpr int kRows = Anatomy::kRows;

// Joins every thread that was started, however the scope is left: a thread that fails to start (std::system_error)
// must not leave its started siblings joinable while the exception unwinds, which would terminate the host.
template <std::size_t N> struct JoinAll {
    std::array<std::thread, N>& threads;
    ~JoinAll() {
        for (auto& t : threads)
            if (t.joinable())
                t.join();
    }
};
} // namespace

// The measurement is the studio's (hba/dsp/hit_grid.h), shared with every product's hit picture.
void measureAnatomyGrid(const std::vector<float>& left, const std::vector<float>& right, double sampleRate,
                        double seconds, std::array<float, kColumns * kRows>& power,
                        std::array<float, kColumns>* strongestHz) {
    hba::dsp::hit::measure(left, right, sampleRate, seconds, power, strongestHz);
}

std::uint64_t anatomyKey(const Params& params, const ModRoutes& routes, const ModCurves& curves, double sampleRate) {
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](const void* data, std::size_t size) {
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < size; ++i)
            h = (h ^ bytes[i]) * 1099511628211ull;
    };
    // Bypass and Humanize are off in every render (one typical hit), so changing them changes nothing drawn.
    auto values = params.values;
    values[static_cast<std::size_t>(ParamId::bypass)] = 0.0f;
    values[static_cast<std::size_t>(ParamId::humanize)] = 0.0f;
    mix(values.data(), sizeof(float) * values.size());
    const auto mixPoints = [&mix](const auto& points, int count) {
        mix(&count, sizeof count);
        for (int i = 0; i < count; ++i) {
            const auto& pt = points[static_cast<std::size_t>(i)];
            const int segment = static_cast<int>(pt.segment);
            mix(&pt.x, sizeof pt.x);
            mix(&pt.y, sizeof pt.y);
            mix(&pt.tension, sizeof pt.tension);
            mix(&segment, sizeof segment);
        }
    };
    for (const auto& r : routes) {
        const int source = static_cast<int>(r.source), dest = static_cast<int>(r.dest);
        mix(&source, sizeof source);
        mix(&dest, sizeof dest);
        mix(&r.amount, sizeof r.amount);
        mixPoints(r.map.points, std::clamp(r.map.count, 0, hba::dsp::kMaxMapPoints));
    }
    for (const auto& c : curves)
        mixPoints(c.points, std::clamp(c.count, 0, hba::dsp::kMaxCurvePoints));
    mix(&sampleRate, sizeof sampleRate);
    return h;
}

AnatomyRenders renderAnatomyLayers(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                   double sampleRate) {
    AnatomyRenders out;
    out.sampleRate = sampleRate > 8000.0 ? sampleRate : 48000.0;
    const double sr = out.sampleRate;
    Params p = params;
    p.set(ParamId::humanize, 0.0f); // one typical hit, the same every time
    p.set(ParamId::bypass, 0.0f);

    constexpr int kBlock = 256;
    const auto render = [&](LayerSolo solo, double lengthSeconds, std::vector<float>& l, std::vector<float>& r) {
        auto engine = std::make_unique<Engine>(); // large: off the (worker's) stack
        engine->prepare(sr, kBlock, 2);
        const int latency = engine->latencySamples();
        Params q = p;
        if (solo != LayerSolo::none) {
            q.set(ParamId::layerSolo, static_cast<float>(solo));
        } else {
            q.set(ParamId::layerSolo, 0.0f);
            q.set(ParamId::bodyMute, 0.0f);
            q.set(ParamId::shellMute, 0.0f);
            q.set(ParamId::wireMute, 0.0f);
        }
        engine->setRoutes(routes);
        engine->setCurves(curves);
        engine->process(q, nullptr, nullptr, 0);
        engine->trigger(Articulation::main, kShownVelocity, 1.0f, 60);
        const int frames = static_cast<int>(std::lround(lengthSeconds * sr)) + latency;
        l.assign(static_cast<std::size_t>(frames), 0.0f);
        r.assign(static_cast<std::size_t>(frames), 0.0f);
        for (int pos = 0; pos < frames; pos += kBlock) {
            const int n = std::min(kBlock, frames - pos);
            engine->process(q, l.data() + pos, r.data() + pos, n);
        }
        l.erase(l.begin(), l.begin() + latency);
        r.erase(r.begin(), r.begin() + latency);
    };

    // The sum first, as long as it can ring (to 2 s): where it falls 60 dB under its peak ends the axis.
    auto& sumL = out.left[Anatomy::sum];
    auto& sumR = out.right[Anatomy::sum];
    render(LayerSolo::none, std::clamp(Engine::tailSeconds(p, routes), 0.1, 2.0), sumL, sumR);
    float peak = 0.0f;
    for (std::size_t i = 0; i < sumL.size(); ++i)
        peak = std::max(peak, std::max(std::abs(sumL[i]), std::abs(sumR[i])));
    std::size_t last = 0;
    for (std::size_t i = 0; i < sumL.size(); ++i)
        if (std::max(std::abs(sumL[i]), std::abs(sumR[i])) > peak * 1.0e-3f)
            last = i;
    out.seconds = std::clamp(static_cast<double>(last + 1) / sr, 0.1, 2.0);
    // The layers solo, side by side, a little past the axis' end (the last frames reach beyond their centres).
    const double length = out.seconds + 0.05;
    std::array<std::thread, 3> solos;
    const JoinAll<3> joinSolos{solos};
    constexpr std::array<std::pair<LayerSolo, int>, 3> kSolos{
        {{LayerSolo::body, Anatomy::body}, {LayerSolo::shell, Anatomy::shell}, {LayerSolo::wire, Anatomy::wire}}};
    for (std::size_t i = 0; i < solos.size(); ++i)
        solos[i] = std::thread([&, i] {
            const auto layer = static_cast<std::size_t>(kSolos[i].second);
            render(kSolos[i].first, length, out.left[layer], out.right[layer]);
        });
    for (auto& t : solos)
        if (t.joinable())
            t.join();
    return out;
}

std::shared_ptr<Anatomy> renderAnatomy(const Params& params, const ModRoutes& routes, const ModCurves& curves,
                                       double sampleRate) {
    const auto renders = renderAnatomyLayers(params, routes, curves, sampleRate);
    auto a = std::make_shared<Anatomy>();
    a->seconds = static_cast<float>(renders.seconds);
    a->sampleRate = static_cast<float>(renders.sampleRate);
    a->key = anatomyKey(params, routes, curves, sampleRate);
    a->shellOffsetMs = params[ParamId::shellOffsetMs];
    a->wireOffsetMs = params[ParamId::wireOffsetMs];

    auto powerOwned = std::make_unique<std::array<std::array<float, kColumns * kRows>, Anatomy::layerCount>>();
    auto& power = *powerOwned;
    std::array<float, kColumns> bodyHz{};
    std::array<std::thread, Anatomy::layerCount> measures;
    const JoinAll<Anatomy::layerCount> joinMeasures{measures};
    for (int layer = 0; layer < Anatomy::layerCount; ++layer)
        measures[static_cast<std::size_t>(layer)] = std::thread([&, layer] {
            const auto i = static_cast<std::size_t>(layer);
            measureAnatomyGrid(renders.left[i], renders.right[i], renders.sampleRate, renders.seconds, power[i],
                               layer == Anatomy::body ? &bodyHz : nullptr);
        });
    for (auto& t : measures)
        if (t.joinable())
            t.join();

    // Levels re the sum's loudest cell (a ratio, so that cell reads exactly 0 dB).
    const double loudest =
        static_cast<double>(*std::max_element(power[Anatomy::sum].begin(), power[Anatomy::sum].end()));
    for (std::size_t layer = 0; layer < power.size(); ++layer)
        hba::dsp::hit::toDb(power[layer], loudest, a->db[layer]);

    // The body's pitch where it sounds (within 60 dB of its loudest column).
    std::array<double, kColumns> bodyColumn{};
    double bodyPeak = 0.0;
    for (int c = 0; c < kColumns; ++c) {
        for (int r = 0; r < kRows; ++r)
            bodyColumn[static_cast<std::size_t>(c)] += power[Anatomy::body][static_cast<std::size_t>(c * kRows + r)];
        bodyPeak = std::max(bodyPeak, bodyColumn[static_cast<std::size_t>(c)]);
    }
    for (std::size_t c = 0; c < bodyColumn.size(); ++c)
        a->bodyHz[c] = bodyColumn[c] > bodyPeak * 1.0e-6 ? bodyHz[c] : 0.0f;

    // The first milliseconds as they play: the layers' mid, re the sum's peak there.
    const double sr = renders.sampleRate;
    const auto mid = [&](int layer, double t) {
        const double x = t * sr;
        const auto i = static_cast<std::size_t>(x);
        const double f = x - static_cast<double>(i);
        const auto& l = renders.left[static_cast<std::size_t>(layer)];
        const auto& r = renders.right[static_cast<std::size_t>(layer)];
        if (i + 1 >= l.size())
            return 0.0;
        const double a0 = 0.5 * (static_cast<double>(l[i]) + r[i]);
        const double a1 = 0.5 * (static_cast<double>(l[i + 1]) + r[i + 1]);
        return a0 + (a1 - a0) * f;
    };
    double onsetPeak = 1.0e-9;
    const double dt = static_cast<double>(Anatomy::kOnsetMs) * 0.001 / Anatomy::kOnset;
    for (int i = 0; i < Anatomy::kOnset; ++i)
        onsetPeak = std::max(onsetPeak, std::abs(mid(Anatomy::sum, i * dt)));
    for (int layer = 0; layer < Anatomy::layerCount; ++layer)
        for (int i = 0; i < Anatomy::kOnset; ++i)
            a->onset[static_cast<std::size_t>(layer)][static_cast<std::size_t>(i)] =
                static_cast<float>(mid(layer, i * dt) / onsetPeak);
    return a;
}

} // namespace sb
