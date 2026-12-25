// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pictures.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <utility>

namespace pf::ui {

namespace {
using response::Complex;

double toDb(Complex h) { return 20.0 * std::log10(std::max(std::abs(h), 1.0e-6)); }

// The oversampler's round trip at the grid's frequencies, measured once per factor and rate.
const std::array<Complex, kCurvePoints>& oversamplerGrid(int factor, double rate) {
    struct Cache {
        int factor = 0;
        double rate = 0.0;
        std::array<Complex, kCurvePoints> values{};
    };
    static Cache cache;
    if (cache.factor != factor || cache.rate != rate) {
        const response::OversamplerResponse os(factor, rate);
        for (int i = 0; i < kCurvePoints; ++i)
            cache.values[static_cast<std::size_t>(i)] = os.at(static_cast<double>(gridHz(i)));
        cache.factor = factor;
        cache.rate = rate;
    }
    return cache.values;
}
} // namespace

float gridHz(int i) {
    const float t = static_cast<float>(i) / static_cast<float>(kCurvePoints - 1);
    return kLowHz * std::pow(kHighHz / kLowHz, t);
}

Responses computeResponses(const Params& params, const ImprintData& imprint, double sampleRate, int oversampling) {
    Responses out;
    const int factor = oversampling == 2 || oversampling == 8 ? oversampling : 4;
    const response::EffectResponse effect(params, &imprint, sampleRate, factor);
    const auto& os = oversamplerGrid(factor, std::max(sampleRate, 22050.0));
    out.latticeL = effect.left();
    out.latticeR = effect.right();
    out.sampleRate = effect.sampleRate();
    out.osRate = effect.osRate();
    out.stages = kStageCounts[static_cast<std::size_t>(params.choice(ParamId::stages))];
    const auto topology = static_cast<Topology>(params.choice(ParamId::topology));
    const double makeup = std::max(static_cast<double>(out.latticeL.makeupLinear), 1.0e-5);
    std::array<response::SectionCoefs, kNumStages> coefs{};
    for (int s = 0; s < out.stages; ++s)
        coefs[static_cast<std::size_t>(s)] =
            response::sectionCoefs(out.latticeL.stages[static_cast<std::size_t>(s)], out.osRate);
    const double share = topology == Topology::parallel ? 1.0 : std::pow(makeup, 1.0 / out.stages);
    out.centreHz = static_cast<float>(response::poleCentreHz(params, &imprint));
    for (int i = 0; i < kCurvePoints; ++i) {
        const auto idx = static_cast<std::size_t>(i);
        const double hz = static_cast<double>(gridHz(i));
        Complex latLeft{};
        const auto h = effect.atWith(hz, os[idx], &latLeft);
        out.left[idx] = static_cast<float>(toDb(h.left));
        out.right[idx] = static_cast<float>(toDb(h.right));
        out.phaseLeft[idx] = static_cast<float>(std::arg(latLeft) * 180.0 / std::numbers::pi);
        out.latticeLeft[idx] = static_cast<float>(toDb(latLeft));
        for (int s = 0; s < out.stages; ++s) {
            const auto& c = coefs[static_cast<std::size_t>(s)];
            const Complex sec = topology == Topology::parallel ? response::sectionBandResponse(c, hz, out.osRate)
                                                               : share * response::sectionResponse(c, hz, out.osRate);
            out.sections[static_cast<std::size_t>(s)][idx] = static_cast<float>(toDb(sec));
        }
        if (std::abs(out.left[idx] - out.right[idx]) > 0.05f)
            out.parts = true;
    }
    return out;
}

namespace {
// Where `hz` falls between the grid's points: the point below it and how far towards the next.
std::pair<std::size_t, float> gridPosition(float hz) {
    const float at = kFreqAxis.unit(hz) * static_cast<float>(kCurvePoints - 1);
    const int i = std::clamp(static_cast<int>(std::floor(at)), 0, kCurvePoints - 2);
    return {static_cast<std::size_t>(i), std::clamp(at - static_cast<float>(i), 0.0f, 1.0f)};
}
} // namespace

float curveAt(const Curve& curve, float hz) {
    const auto [i, t] = gridPosition(hz);
    return curve[i] + (curve[i + 1] - curve[i]) * t;
}

float phaseAt(const Curve& phase, float hz) {
    const auto [i, t] = gridPosition(hz);
    const float step = std::remainder(phase[i + 1] - phase[i], 360.0f);
    return std::remainder(phase[i] + step * t, 360.0f);
}

void dropFreqAt(Model& model, float unitX) {
    const auto imprint = model.imprint();
    const double target =
        response::freqForPoleCentre(model.restParams(), &imprint, static_cast<double>(kFreqAxis.value(unitX)));
    model.set(ParamId::freq, model.throughRoutes(ParamId::freq, target));
}

float fitCrestUnit(float fitDegrees, float last) {
    // The sub is sin(phase + Fit) over two cycles of phase: its crests sit where phase = 90 - Fit, every 360 degrees.
    const float first = std::fmod(std::fmod(90.0f - fitDegrees, 360.0f) + 360.0f, 360.0f) / 720.0f;
    float best = first;
    for (const float crest : {first + 0.5f, first + 1.0f})
        if (crest <= 1.0f && std::abs(crest - last) < std::abs(best - last))
            best = crest;
    return best;
}

const Responses& ResponseCache::get(const Params& params, Cached& cached) {
    const auto imprint = ctx_.model.imprint();
    const double sampleRate = ctx_.model.sampleRate();
    const int oversampling = ctx_.model.oversampling();
    const float key = responsesKey(params, imprint, sampleRate, oversampling);
    if (key != cached.key || !cached.valid) {
        cached.r = computeResponses(params, imprint, sampleRate, oversampling);
        cached.key = key;
        cached.valid = true;
    }
    return cached.r;
}

std::vector<hba::kit::GridLine> dbLines(const hba::kit::Graph& graph) {
    const bool shorter = graph.plotH() < graph.px(180.0f);
    std::vector<hba::kit::GridLine> ys;
    for (const float db : {-36.0f, -24.0f, -12.0f, 0.0f, 12.0f, 24.0f}) {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%+.0f", static_cast<double>(db));
        const bool named = !shorter || std::lround(db) % 24 == 0;
        ys.push_back({db, !named ? "" : db == 0.0f ? "0" : buf, db == 0.0f});
    }
    return ys;
}

std::string cornerName(const Context& ctx, int corner, int cube, const ImprintData& imprint) {
    if (cube == kNumCubes - 1 && corner < kNumImprintSlots && imprint.slotEnabled(corner)) {
        const auto label = ctx.model.imprintSlotLabel(corner);
        if (!label.empty())
            return label;
    }
    return std::string(cubeAt(cube).cornerNames[static_cast<std::size_t>(corner)]);
}

std::string cornerName(const Context& ctx, int corner) {
    return cornerName(ctx, corner, choiceOf(ctx, ParamId::cube), ctx.model.imprint());
}

float responsesKey(const Params& params, const ImprintData& imprint, double sampleRate, int oversampling) {
    Key k;
    for (const auto id : {ParamId::morphX,    ParamId::morphY,     ParamId::morphZ,   ParamId::freq, ParamId::res,
                          ParamId::transform, ParamId::spread,     ParamId::mix,      ParamId::cube, ParamId::topology,
                          ParamId::stages,    ParamId::stereoMode, ParamId::drive,    ParamId::asym, ParamId::foldType,
                          ParamId::drivePos,  ParamId::subLock,    ParamId::subSplit, ParamId::fit,  ParamId::inputGain,
                          ParamId::outputGain})
        k(static_cast<double>(params[id]));
    k(sampleRate)(static_cast<double>(oversampling));
    for (int s = 0; s < kNumImprintSlots; ++s) {
        const bool on = imprint.slotEnabled(s);
        k(static_cast<double>(s))(static_cast<double>(on ? 1 : 0));
        if (on) {
            const auto& c = imprint.slotCorner(s);
            k(static_cast<double>(c.makeupDb));
            for (const auto& st : c.stages)
                k(static_cast<double>(st.poleHz))(static_cast<double>(st.poleQ))(static_cast<double>(st.zeroHz))(
                    static_cast<double>(st.zeroQ));
        }
    }
    return k.asFloat();
}

float spectrumAt(const std::array<float, Visuals::kSpectrumBands>& bands, float hz) {
    if (hz < 20.0f || hz > 20000.0f)
        return -120.0f;
    const float pos = std::clamp(std::log(hz / 20.0f) / std::log(1000.0f), 0.0f, 1.0f) *
                      static_cast<float>(Visuals::kSpectrumBands - 1);
    const auto i = static_cast<std::size_t>(pos);
    const std::size_t j = std::min(i + 1, static_cast<std::size_t>(Visuals::kSpectrumBands - 1));
    return lerp(bands[i], bands[j], pos - static_cast<float>(i));
}

std::array<float, kNumCorners> cornerWeights(float x, float y, float z) {
    std::array<float, kNumCorners> w{};
    for (int c = 0; c < kNumCorners; ++c) {
        const float wx = (c & 1) != 0 ? x : 1.0f - x;
        const float wy = (c & 2) != 0 ? y : 1.0f - y;
        const float wz = (c & 4) != 0 ? z : 1.0f - z;
        w[static_cast<std::size_t>(c)] = wx * wy * wz;
    }
    return w;
}

void drawPole(visage::Canvas& canvas, float x, float y, float r, float thickness, unsigned argb) {
    canvas.setColor(argb);
    canvas.segment(x - r, y - r, x + r, y + r, thickness, true);
    canvas.segment(x - r, y + r, x + r, y - r, thickness, true);
}

void drawZero(visage::Canvas& canvas, float x, float y, float r, float thickness, unsigned argb) {
    canvas.setColor(argb);
    canvas.ring(x - r, y - r, 2.0f * r, thickness);
}

std::string hzText(double hz) {
    char buf[24];
    if (hz >= 1000.0)
        std::snprintf(buf, sizeof buf, hz >= 10000.0 ? "%.1f kHz" : "%.2f kHz", hz / 1000.0);
    else
        std::snprintf(buf, sizeof buf, "%.0f Hz", hz);
    return buf;
}

} // namespace pf::ui
