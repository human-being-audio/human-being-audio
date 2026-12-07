// SPDX-License-Identifier: AGPL-3.0-or-later
#include "dt/hit_render.h"

#include <hba/core/hash.h>
#include <hba/dsp/hit_grid.h>

#include <algorithm>
#include <cmath>
#include <exception>
#include <functional>
#include <thread>

namespace dt {

namespace {

constexpr int kBlock = 256;

int qualityFactor(const Params& p) { return kQualityFactors[static_cast<std::size_t>(p.choice(ParamId::quality))]; }

// The patch with every route to these destinations taken out, so a muted layer stays muted.
Patch withoutRoutesTo(const Patch& patch, std::initializer_list<ParamId> ids) {
    Patch out = patch;
    for (auto& r : out.routes) {
        if (r.source == ModSource::off)
            continue;
        const ParamId dest = modDestInfo(r.dest).param;
        if (std::find(ids.begin(), ids.end(), dest) != ids.end())
            r = ModRoute{};
    }
    return out;
}

// One hit through a fresh engine for `seconds` (at least the first block, which reports the hit's length through
// `lengthSeconds` when asked), latency removed.
void render(const Params& p, const Patch& patch, const ClickSample* click, double sr, double seconds,
            std::vector<float>& l, std::vector<float>& r, double* lengthSeconds = nullptr) {
    auto engine = std::make_unique<Engine>(); // large: off the (worker's) stack
    engine->prepare(sr, kBlock, qualityFactor(p));
    engine->setPatch(patch);
    if (click != nullptr && click->valid())
        engine->publishClickSample(*click);
    engine->triggerSlot(p.choice(ParamId::activeSlot), kFullVelocity);
    const int latency = engine->latencySamples();
    const Transport transport{};
    std::vector<float> first(kBlock), firstR(kBlock);
    engine->process(p, transport, first.data(), firstR.data(), kBlock);
    if (lengthSeconds != nullptr)
        *lengthSeconds = static_cast<double>(engine->telemetry().hit.lengthMs) * 0.001;
    const int frames = std::max(kBlock, static_cast<int>(std::lround(seconds * sr)) + latency);
    l.assign(static_cast<std::size_t>(frames), 0.0f);
    r.assign(static_cast<std::size_t>(frames), 0.0f);
    std::copy(first.begin(), first.end(), l.begin());
    std::copy(firstR.begin(), firstR.end(), r.begin());
    for (int pos = kBlock; pos < frames; pos += kBlock) {
        const int n = std::min(kBlock, frames - pos);
        engine->process(p, transport, l.data() + pos, r.data() + pos, n);
    }
    l.erase(l.begin(), l.begin() + latency);
    r.erase(r.begin(), r.begin() + latency);
}

} // namespace

void runTogether(std::vector<std::function<void()>> jobs) {
    if (jobs.empty())
        return;
    std::vector<std::exception_ptr> errors(jobs.size());
    const auto run = [&jobs, &errors](std::size_t i) noexcept {
        try {
            jobs[i]();
        } catch (...) {
            errors[i] = std::current_exception();
        }
    };
    std::vector<std::thread> threads;
    std::vector<std::size_t> here; // the jobs this thread runs
    here.reserve(jobs.size());     // before any thread starts: a push_back below never throws
    here.push_back(0);
    {
        // Joins whatever started, however this scope is left.
        struct JoinAll {
            std::vector<std::thread>& threads;
            ~JoinAll() {
                for (auto& t : threads)
                    if (t.joinable())
                        t.join();
            }
        } joinAll{threads};
        try {
            threads.reserve(jobs.size());
        } catch (...) { // no room even to start: run them all here
        }
        for (std::size_t i = 1; i < jobs.size(); ++i) {
            try {
                threads.emplace_back(run, i);
            } catch (...) { // std::system_error (no thread to be had) or std::bad_alloc
                here.push_back(i);
            }
        }
        for (const std::size_t i : here)
            run(i);
    }
    for (const auto& e : errors)
        if (e)
            std::rethrow_exception(e);
}

std::uint64_t hitKey(const Params& params, const Patch& patch, double sampleRate, std::uint64_t clickVersion) {
    hba::core::Fnv1a h;
    const auto mix = [&h](const void* data, std::size_t size) { h.bytes(data, size); };
    const Params p = Engine::previewParameters(params);
    mix(p.values.data(), sizeof(float) * p.values.size());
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
    for (const auto& r : patch.routes) {
        const int source = static_cast<int>(r.source), dest = static_cast<int>(r.dest);
        mix(&source, sizeof source);
        mix(&dest, sizeof dest);
        mix(&r.amount, sizeof r.amount);
        mixPoints(r.map.points, std::clamp(r.map.count, 0, hba::dsp::kMaxMapPoints));
    }
    for (const auto& c : patch.curves)
        mixPoints(c.points, std::clamp(c.count, 0, hba::dsp::kMaxCurvePoints));
    for (const auto* env : {&patch.pitchCurve, &patch.ampCurve}) {
        const int count = std::clamp(env->count, 0, hba::dsp::kMaxEnvNodes);
        mix(&count, sizeof count);
        for (int i = 0; i < count; ++i) {
            const auto& n = env->nodes[static_cast<std::size_t>(i)];
            const int seg = static_cast<int>(n.seg);
            mix(&n.t, sizeof n.t);
            mix(&n.y, sizeof n.y);
            mix(&n.tension, sizeof n.tension);
            mix(&seg, sizeof seg);
        }
    }
    for (const auto& slot : patch.pattern.slots) {
        const std::array<float, 5> v{slot.tuneOffsetSt, slot.lengthScale, slot.clickScale, slot.driveScale,
                                     slot.levelScale};
        mix(v.data(), sizeof(float) * v.size());
    }
    mix(&sampleRate, sizeof sampleRate);
    mix(&clickVersion, sizeof clickVersion);
    return h.value();
}

HitRenders renderHitLayers(const Params& params, const Patch& patch, const ClickSample* click, double sampleRate) {
    HitRenders out;
    out.sampleRate = sampleRate > 8000.0 ? sampleRate : 48000.0;
    const double sr = out.sampleRate;
    const Params p = Engine::previewParameters(params); // one typical hit: Humanize, the sequencer, the sub off

    // The sum first, long enough for the hit and the tails after it: where it falls 60 dB under its peak ends the
    // grid.
    double length = 0.0;
    {
        std::vector<float> probeL, probeR;
        render(p, patch, click, sr, 0.0, probeL, probeR, &length);
    }
    auto& sumL = out.left[HitPicture::sum];
    auto& sumR = out.right[HitPicture::sum];
    const double span = std::min(2.0, length + 0.06);
    render(p, patch, click, sr, span, sumL, sumR);
    float peak = 0.0f;
    for (std::size_t i = 0; i < sumL.size(); ++i)
        peak = std::max({peak, std::abs(sumL[i]), std::abs(sumR[i])});
    std::size_t last = 0;
    for (std::size_t i = 0; i < sumL.size(); ++i)
        if (std::max(std::abs(sumL[i]), std::abs(sumR[i])) > peak * 1.0e-3f)
            last = i;
    out.seconds = std::clamp(static_cast<double>(last + 1) / sr, 0.1, 2.0);

    // The layers alone, side by side, as long as the sum.
    Params core = p;
    core[ParamId::clickLevel] = 0.0f;
    const Patch corePatch = withoutRoutesTo(patch, {ParamId::clickLevel});
    Params impact = p;
    impact[ParamId::subLevel] = 0.0f;
    impact[ParamId::bodyLevel] = 0.0f;
    impact[ParamId::drive] = 0.0f;
    impact[ParamId::shaperType] = static_cast<float>(ShaperType::tube); // silent in, silent out
    const Patch impactPatch = withoutRoutesTo(patch, {ParamId::subLevel, ParamId::bodyLevel, ParamId::drive});
    runTogether({
        [&] {
            render(impact, impactPatch, click, sr, span, out.left[HitPicture::impact], out.right[HitPicture::impact]);
        },
        [&] { render(core, corePatch, click, sr, span, out.left[HitPicture::core], out.right[HitPicture::core]); },
    });
    return out;
}

void renderHitSum(const Params& params, const Patch& patch, const ClickSample* click, double sampleRate, double seconds,
                  std::vector<float>& left, std::vector<float>& right) {
    render(Engine::previewParameters(params), patch, click, sampleRate > 8000.0 ? sampleRate : 48000.0, seconds, left,
           right);
}

std::shared_ptr<HitPicture> renderHit(const Params& params, const Patch& patch, const ClickSample* click,
                                      double sampleRate, std::uint64_t key) {
    const auto renders = renderHitLayers(params, patch, click, sampleRate);
    auto picture = std::make_shared<HitPicture>();
    picture->seconds = static_cast<float>(renders.seconds);
    picture->sampleRate = static_cast<float>(renders.sampleRate);
    picture->key = key;

    auto power = std::make_unique<std::array<hba::dsp::hit::Cells, HitPicture::layerCount>>();
    std::array<float, HitPicture::kColumns> strongest{};
    {
        std::vector<std::function<void()>> measures;
        for (int layer = 0; layer < HitPicture::layerCount; ++layer)
            measures.emplace_back([&, layer] {
                const auto i = static_cast<std::size_t>(layer);
                hba::dsp::hit::measure(renders.left[i], renders.right[i], renders.sampleRate, renders.seconds,
                                       (*power)[i], layer == HitPicture::core ? &strongest : nullptr);
            });
        runTogether(std::move(measures));
    }
    // Levels re the sum's loudest cell (a ratio, so that cell reads exactly 0 dB).
    const auto& sumPower = (*power)[HitPicture::sum];
    const double loudest = static_cast<double>(*std::max_element(sumPower.begin(), sumPower.end()));
    for (std::size_t layer = 0; layer < power->size(); ++layer)
        hba::dsp::hit::toDb((*power)[layer], loudest, picture->db[layer]);

    // The core's pitch where it sounds (within 60 dB of its loudest column).
    std::array<double, HitPicture::kColumns> column{};
    double columnPeak = 0.0;
    const auto& corePower = (*power)[HitPicture::core];
    for (int c = 0; c < HitPicture::kColumns; ++c) {
        for (int r = 0; r < HitPicture::kRows; ++r)
            column[static_cast<std::size_t>(c)] += corePower[static_cast<std::size_t>(c * HitPicture::kRows + r)];
        columnPeak = std::max(columnPeak, column[static_cast<std::size_t>(c)]);
    }
    for (std::size_t c = 0; c < column.size(); ++c)
        picture->coreHz[c] = column[c] > columnPeak * 1.0e-6 ? strongest[c] : 0.0f;

    // How closely the layers add up to the sum (the ceiling's holding is what keeps them apart).
    double error = 0.0, total = 0.0;
    for (std::size_t ch = 0; ch < 2; ++ch) {
        const auto& s = ch == 0 ? renders.left : renders.right;
        for (std::size_t i = 0; i < s[HitPicture::sum].size(); ++i) {
            const double x = s[HitPicture::sum][i];
            const double d =
                x - static_cast<double>(s[HitPicture::core][i]) - static_cast<double>(s[HitPicture::impact][i]);
            error += d * d;
            total += x * x;
        }
    }
    picture->residualDb =
        total > 0.0 ? static_cast<float>(10.0 * std::log10(std::max(1.0e-20, error / total))) : -200.0f;
    return picture;
}

} // namespace dt
