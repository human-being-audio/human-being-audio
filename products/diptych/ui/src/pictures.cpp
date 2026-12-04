// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pictures.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>

namespace dp::ui {

float gridHz(int i) {
    const float t = static_cast<float>(i) / static_cast<float>(kCurvePoints - 1);
    return kLowHz * std::pow(kHighHz / kLowHz, t);
}

namespace {
float dbOf(std::complex<double> h) { return static_cast<float>(20.0 * std::log10(std::max(std::abs(h), 1.0e-9))); }

// Everything a picture reads: the two filters, the circuit and the levels.
constexpr ParamId kFirstDrawn = ParamId::f1Cutoff;
constexpr ParamId kLastDrawn = ParamId::outputGain;
} // namespace

std::uint64_t Pictured::keyOf(const Params& params) const {
    Key k;
    for (int id = static_cast<int>(kFirstDrawn); id <= static_cast<int>(kLastDrawn); ++id)
        k(static_cast<double>(params[static_cast<ParamId>(id)]));
    k(ctx_.model.filterRate());
    return k.value();
}

const Pictures& Pictured::get(const Params& params, Cached& cached) {
    const std::uint64_t key = keyOf(params);
    if (cached.valid && key == cached.key)
        return cached.p;
    cached.key = key;
    cached.valid = true;
    fillPictures(cached.p, params, ctx_.model.filterRate(), response_);
    return cached.p;
}

void fillPictures(Pictures& out, const Params& params, double filterRate, CircuitResponse& response_) {
    const Circuit circuit = Circuit::of(params);
    response_.set(circuit, filterRate);
    out.routing = circuit.routing;
    for (int f = 0; f < kFilterCount; ++f) {
        const auto i = static_cast<std::size_t>(f);
        const FilterSetting& setting = circuit.filter[i];
        out.on[i] = setting.on > 0.0;
        out.hasResponse[i] = response_.hasResponse(f);
        out.in[i] = circuit.in(f);
        const int channel = out.channelOf(f);
        out.handleHz[i] = static_cast<float>(setting.cutoffHz);
        // On its own curve where it is drawn: at the cutoff it shows (Spread moves the curve under it, not the handle).
        out.handleDb[i] = out.hasResponse[i] ? dbOf(response_.filter(f, channel, setting.cutoffHz)) : 0.0f;
        const auto& model = response_.model(f, channel);
        out.singsHz[i] = model.selfOscillates() ? static_cast<float>(model.singsAtHz()) : 0.0f;
    }
    for (int channel = 0; channel < 2; ++channel) {
        const auto c = static_cast<std::size_t>(channel);
        out.drawable[c] = response_.drawable(channel);
        for (int i = 0; i < kCurvePoints; ++i) {
            const auto at = static_cast<std::size_t>(i);
            const double hz = static_cast<double>(gridHz(i));
            for (int f = 0; f < kFilterCount; ++f)
                out.filter[static_cast<std::size_t>(f)][c][at] = dbOf(response_.filter(f, channel, hz));
            const auto total = response_.total(channel, hz);
            out.total[c][at] = dbOf(total);
            out.phase[c][at] = static_cast<float>(std::arg(total) * 180.0 / std::numbers::pi);
        }
    }
    out.parts = !sharesChannels(circuit.routing);
    for (int i = 0; i < kCurvePoints && !out.parts; ++i)
        out.parts =
            std::abs(out.total[0][static_cast<std::size_t>(i)] - out.total[1][static_cast<std::size_t>(i)]) > 0.02f;
}

hba::kit::Graph::Handle filterHandle(Context& ctx, std::shared_ptr<Pictured> pictured, int filter) {
    auto h = hba::kit::handle(ctx.model, "Filter " + std::to_string(filter + 1),
                              filterParam(filter, FilterField::cutoff), filterParam(filter, FilterField::res));
    h.follow = false;
    h.place = [pictured = std::move(pictured), filter](bool played) {
        const Pictures& p = played ? pictured->now() : pictured->rest();
        const auto f = static_cast<std::size_t>(filter);
        return visage::Point{kFreqAxis.unit(p.handleHz[f]), dbUnit(p.handleDb[f])};
    };
    return h;
}

std::vector<hba::kit::GridLine> dbLines() {
    std::vector<hba::kit::GridLine> ys;
    for (const float db : {-36.0f, -24.0f, -12.0f, 0.0f, 12.0f, 24.0f}) {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%+.0f", static_cast<double>(db));
        ys.push_back({db, db == 0.0f ? "0" : buf, db == 0.0f});
    }
    return ys;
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

std::string hzText(double hz) {
    char buf[24];
    if (hz >= 1000.0)
        std::snprintf(buf, sizeof buf, hz >= 10000.0 ? "%.1f kHz" : "%.2f kHz", hz / 1000.0);
    else
        std::snprintf(buf, sizeof buf, "%.0f Hz", hz);
    return buf;
}

const char* channelName(Routing routing, int channel) {
    if (routing == Routing::midSide)
        return channel == 0 ? "M" : "S";
    return channel == 0 ? "L" : "R";
}

const hba::dsp::FilterInfo& modelInfo(const Context& ctx, int filter) {
    return hba::dsp::filterInfo(modelAt(choiceOf(ctx, filterParam(filter, FilterField::model))));
}

} // namespace dp::ui
