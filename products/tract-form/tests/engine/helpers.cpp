#include "helpers.h"

#include "tf/voice_pitch.h"

#include <algorithm>
#include <cmath>
#include <hba/core/hash.h>

namespace tf::test {

Rendered render(const Setup& setup, const std::vector<NoteEvent>& events, long long count) {
    Engine engine;
    engine.prepare(setup.sampleRate, setup.block, setup.oversampling);
    return render(engine, setup, events, count);
}

Rendered render(Engine& engine, const Setup& setup, const std::vector<NoteEvent>& events, long long count,
                long long frameOffset) {
    Rendered out;
    out.latency = engine.latencySamples();
    const auto n = static_cast<std::size_t>(count);
    out.left.resize(n);
    out.right.resize(n);
    out.master.resize(n);
    out.growl.resize(n);
    out.growlPre.resize(n);
    out.sub.resize(n);
    std::vector<float> l(static_cast<std::size_t>(setup.block)), r(l.size()), m(l.size()), g(l.size()), gp(l.size()),
        sb(l.size());
    engine.pitchBend(setup.bend);
    engine.setModCurves(setup.curves);
    engine.setRoutes(setup.routes);

    std::size_t next = 0;
    const double qps = setup.bpm / 60.0 / setup.sampleRate;
    Transport transport;
    transport.bpm = setup.bpm;
    transport.playing = setup.playing;
    for (long long pos = 0; pos < count;) {
        while (next < events.size() && events[next].frame <= pos) {
            const auto& e = events[next++];
            if (e.bendOnly) engine.pitchBend(e.bend);
            else if (e.on)
                engine.noteOn(e.note, e.velocity);
            else engine.noteOff(e.note);
        }
        long long end = std::min(count, pos + setup.block);
        if (next < events.size()) end = std::min(end, std::max(pos + 1, events[next].frame));
        const int len = static_cast<int>(end - pos);
        transport.ppq = setup.ppqStart + static_cast<double>(pos + frameOffset) * qps;
        engine.process(setup.params, transport, l.data(), r.data(), len,
                       Taps{m.data(), g.data(), gp.data(), sb.data()});
        for (int i = 0; i < len; ++i) {
            const auto o = static_cast<std::size_t>(pos + i);
            const auto s = static_cast<std::size_t>(i);
            out.left[o] = l[s];
            out.right[o] = r[s];
            out.master[o] = m[s];
            out.growl[o] = g[s];
            out.growlPre[o] = gp[s];
            out.sub[o] = sb[s];
        }
        const auto& modulation = engine.modulation();
        out.modValues.push_back(modulation.modValue);
        for (std::size_t i = 0; i < out.effectiveMin.size(); ++i) {
            const float v = modulation.effective[i];
            out.effectiveMin[i] = pos == 0 ? v : std::min(out.effectiveMin[i], v);
            out.effectiveMax[i] = pos == 0 ? v : std::max(out.effectiveMax[i], v);
        }
        out.hz.push_back(engine.currentHz());
        out.limiterGr.push_back(engine.gainReductionDb());
        out.growlClip.push_back(engine.growlClipDb());
        pos = end;
    }
    return out;
}

Params playedDefaults() {
    Params p = Params::defaults();
    const auto sources = restingSources(p, 1.0);
    std::array<double, kModDestCount> sum{};
    for (const auto& route : defaultRoutes()) {
        if (route.source == ModSource::velocity || route.source == ModSource::padX || route.source == ModSource::padY)
            sum[static_cast<std::size_t>(route.dest)] += routeSend(route, sources);
    }
    for (std::size_t d = 0; d < kModDests.size(); ++d) {
        if (sum[d] != 0.0)
            p[kModDests[d].param] = static_cast<float>(applyModulation(kModDests[d], p[kModDests[d].param], sum[d]));
    }
    return p;
}

ModRoutes playedRoutes() {
    ModRoutes routes{};
    std::size_t slot = 0;
    for (const auto& route : defaultRoutes()) {
        if (route.source != ModSource::velocity && route.source != ModSource::padX && route.source != ModSource::padY)
            routes[slot++] = route;
    }
    return routes;
}

Params staticPatch() {
    Params p = playedDefaults();
    for (int i = 0; i < kModCount; ++i)
        p[modParam(i, ModField::on)] = 0.0f;
    p[ParamId::drift] = 0.0f;
    p[ParamId::chorus] = 0.0f;
    p[ParamId::fEnvCutoff] = 0.0f;
    p[ParamId::fEnvTract] = 0.0f;
    p[ParamId::ampSustain] = 1.0f;
    p[ParamId::phaseReset] = 1.0f;
    return p;
}

Params hotPatch() {
    Params p = playedDefaults();
    p[ParamId::aModel] = static_cast<float>(VoiceModel::sine);
    p[ParamId::bModel] = static_cast<float>(VoiceModel::sine);
    p[ParamId::aPm] = 0.62f;
    p[ParamId::bPm] = -0.48f;
    p[ParamId::coupling] = 1.0f;
    p[ParamId::drive] = 1.0f;
    p[ParamId::warp] = 1.0f;
    p[ParamId::growlLevel] = 1.0f;
    p[ParamId::midGain] = -7.5f;
    p[ParamId::sideGain] = -3.3f;
    p[ParamId::subFuse] = 1.0f;
    p[ParamId::subLevel] = 0.5f;
    p[ParamId::filterType] = static_cast<float>(FilterType::clean);
    p[ParamId::cutoff] = 4200.0f;
    p[ParamId::filterKeytrack] = 1.0f;
    p[ParamId::fEnvCutoff] = 0.0f;
    p[ParamId::fEnvTract] = 0.0f;
    p[ParamId::ampSustain] = 1.0f;
    p[ParamId::chorus] = 0.0f;
    p[ParamId::drift] = 0.0f;
    p[ParamId::phaseReset] = 1.0f;
    p[ParamId::fbAmount] = 0.6f;
    p[ParamId::squash] = 0.6f;
    return p;
}

Params randomParams(std::mt19937& rng) {
    Params p;
    for (std::size_t i = 0; i < kParams.size(); ++i) {
        const auto& s = kParams[i];
        if (s.kind == ParamKind::continuous) {
            std::uniform_real_distribution<float> d(s.min, s.max);
            p.values[i] = d(rng);
        } else {
            std::uniform_int_distribution<int> d(static_cast<int>(s.min), static_cast<int>(s.max));
            p.values[i] = static_cast<float>(d(rng));
        }
    }
    return p;
}

Curve randomCurve(std::mt19937& rng) {
    Curve c;
    const int n = std::uniform_int_distribution<int>(1, 8)(rng);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f), bipolar(-1.0f, 1.0f);
    for (int i = 0; i < n; ++i) {
        CurvePoint point;
        point.x = unit(rng);
        point.y = bipolar(rng);
        point.tension = bipolar(rng);
        point.segment = static_cast<Segment>(std::uniform_int_distribution<int>(0, 2)(rng));
        addPoint(c, point);
    }
    return c;
}

ModRoutes randomRoutes(std::mt19937& rng) {
    ModRoutes routes{};
    std::uniform_int_distribution<int> source(0, kModSourceCount - 1), dest(0, kModDestCount - 1);
    std::uniform_real_distribution<float> amount(-1.0f, 1.0f);
    for (auto& route : routes)
        route = {static_cast<ModSource>(source(rng)), static_cast<ModDest>(dest(rng)), amount(rng)};
    return routes;
}

std::uint64_t hashOutput(const Rendered& r) {
    hba::core::Fnv1a h;
    for (const auto* sig : { &r.left, &r.right })
        for (double v : *sig)
            h.add(static_cast<float>(v));
    return h.value();
}

double maxAbs(const Signal& x) {
    double m = 0.0;
    for (double v : x) m = std::max(m, std::abs(v));
    return m;
}

bool allFinite(const Signal& x) {
    return std::all_of(x.begin(), x.end(), [](double v) { return std::isfinite(v); });
}

double maxAbsDiff(const Signal& a, const Signal& b) {
    double m = 0.0;
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i) m = std::max(m, std::abs(a[i] - b[i]));
    return a.size() == b.size() ? m : 1e300;
}

Signal slice(const Signal& x, std::size_t begin, std::size_t end) {
    end = std::min(end, x.size());
    begin = std::min(begin, end);
    return Signal(x.begin() + static_cast<long>(begin), x.begin() + static_cast<long>(end));
}

Signal mid(const Rendered& r) {
    Signal m(r.left.size());
    for (std::size_t i = 0; i < m.size(); ++i) m[i] = 0.5 * (r.left[i] + r.right[i]);
    return m;
}

Signal side(const Rendered& r) {
    Signal s(r.left.size());
    for (std::size_t i = 0; i < s.size(); ++i) s[i] = 0.5 * (r.left[i] - r.right[i]);
    return s;
}

double noteHz(double note) { return 440.0 * std::exp2((note - 69.0) / 12.0); }

double splitHz(const Params& params, int note) { return subSplitHz(params[ParamId::subSplit], noteHz(note)); }

long long frames(double seconds, double sampleRate) { return std::llround(seconds * sampleRate); }

}
