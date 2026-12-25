// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "pictures.h"
#include "gallery.h"

#include <hba/dsp/picture_grid.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numbers>

namespace dp::ui {

float gridHz(int i, int points) {
    const float t = static_cast<float>(i) / static_cast<float>(points - 1);
    return kLowHz * std::pow(kHighHz / kLowHz, t);
}

namespace {
float dbOf(std::complex<double> h) { return static_cast<float>(20.0 * std::log10(std::max(std::abs(h), 1.0e-9))); }

bool isComb(hba::dsp::FilterModel model) {
    return model == hba::dsp::FilterModel::combPos || model == hba::dsp::FilterModel::combNeg;
}

// Sample a Kymogram resonance at least twice across its bandwidth. Morph interpolates frequency and
// bandwidth logarithmically, so the highest Q is at an endpoint. Size the grid once per model rather
// than resizing and resampling at a different spacing every frame while Transform or Morph moves.
int curvePoints(const Circuit& circuit) {
    float q = 0.0f;
    int least = kCurvePoints;
    for (const auto& filter : circuit.filter) {
        const int id = filter.model.instrument();
        if (id == 0 && isComb(filter.model.studio()))
            least = hba::dsp::kPicturePoints;
        if (id < kFirstKymogram)
            continue;
        for (const auto& s : vn::zplane::model(id - kFirstKymogram).sections)
            q = std::max({q, s.f0 / s.bw0, s.f1 / s.bw1});
    }
    const double sharpest = q / vn::zplane::transformFactor(1.0);
    return std::max(least, 1 + static_cast<int>(std::ceil(2.0 * sharpest * std::log(kHighHz / kLowHz))));
}

// Everything a picture reads: the two filters, the circuit and the levels.
constexpr ParamId kFirstDrawn = ParamId::f1Cutoff;
constexpr ParamId kLastDrawn = ParamId::outputGain;
} // namespace

std::uint64_t Pictured::keyOf(const Params& params) const {
    Key k;
    for (int id = static_cast<int>(kFirstDrawn); id <= static_cast<int>(kLastDrawn); ++id)
        k(static_cast<double>(params[static_cast<ParamId>(id)]));
    k(params[ParamId::f1Instrument])(params[ParamId::f2Instrument])(ctx_.model.filterRate());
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
    const int points = curvePoints(circuit);
    const double step = hba::dsp::pictureStep(static_cast<double>(kLowHz), static_cast<double>(kHighHz), points);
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
        out.singsHz[i] = static_cast<float>(response_.singsAtHz(f, channel));
    }
    for (int channel = 0; channel < 2; ++channel) {
        const auto c = static_cast<std::size_t>(channel);
        out.drawable[c] = response_.drawable(channel);
        if (channel == 1 && sharesChannels(circuit.routing) && circuit.filter[0].spread == 0.0 &&
            circuit.filter[1].spread == 0.0) {
            for (auto& filter : out.filter)
                filter[1] = filter[0];
            out.total[1] = out.total[0];
            out.phase[1] = out.phase[0];
            out.parts = false;
            return;
        }
        for (auto& filter : out.filter)
            filter[c].resize(static_cast<std::size_t>(points));
        out.total[c].resize(static_cast<std::size_t>(points));
        out.phase[c].resize(static_cast<std::size_t>(points));
        for (int i = 0; i < points; ++i) {
            const auto at = static_cast<std::size_t>(i);
            const double hz = static_cast<double>(gridHz(i, points));
            std::array<hba::dsp::PictureRead, kFilterCount> read{};
            std::array<double, kFilterCount> through{};
            for (int f = 0; f < kFilterCount; ++f) {
                const auto n = static_cast<std::size_t>(f);
                read[n] = response_.pictureRead(f, channel, hz, step);
                out.filter[n][c][at] = dbOf(response_.filter(f, channel, read[n].hz));
                if (!response_.playsIn(f, channel))
                    read[n] = {hz};
                through[n] = std::abs(response_.total(channel, read[n].hz));
            }
            out.total[c][at] = dbOf(hba::dsp::picturedTogether(read[0], through[0], read[1], through[1]));
            out.phase[c][at] = static_cast<float>(std::arg(response_.total(channel, hz)) * 180.0 / std::numbers::pi);
        }
    }
    out.parts = !sharesChannels(circuit.routing);
    for (int i = 0; i < points && !out.parts; ++i)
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

hba::dsp::FilterInfo modelInfo(const Context& ctx, int filter) {
    const auto choice = selected(ctx, filter);
    const auto id = choice.instrument();
    if (id == 0)
        return hba::dsp::filterInfo(choice.studio());
    hba::dsp::FilterInfo info;
    info.name = choices::instrument[static_cast<std::size_t>(id)];
    info.nonlinear = true;
    if (id >= kFirstKymogram) {
        info.cutoff = "Frequency";
        info.res = "Transform";
        info.shape = "Morph";
    } else {
        constexpr std::array<std::string_view, kNitrideModels.size()> names{"Sine",       "Saturation", "Edge",
                                                                            "Saturation", "Morph",      "Depth"};
        info.shape = names[static_cast<std::size_t>(id - 1)];
    }
    return info;
}

} // namespace dp::ui
