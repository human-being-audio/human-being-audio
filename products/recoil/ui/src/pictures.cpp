// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pictures.h"

#include <hba/dsp/filter_response.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/svf_response.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace rc::ui {

float gridHz(int index) {
    const float u = static_cast<float>(index) / static_cast<float>(kCurvePoints - 1);
    return kLowHz * std::pow(kHighHz / kLowHz, u);
}

float dbUnit(float db) { return std::clamp((db - kFloorDb) / (kCeilingDb - kFloorDb), 0.0f, 1.0f); }

std::vector<hba::kit::GridLine> filterDbLines() {
    return {{-18.0f, "-18", false},
            {-12.0f, "-12", false},
            {-6.0f, "-6", false},
            {0.0f, "0 dB", true},
            {6.0f, "+6", false}};
}

std::vector<hba::kit::GridLine> trajHzLines() {
    return {{4.0f, "4 Hz", false}, {10.0f, "10 Hz", false}, {30.0f, "30 Hz", true},
            {87.3f, "F2", false},  {220.0f, "A3", false},   {523.3f, "C5", false}};
}

std::string hzText(double hz) {
    char buf[24];
    if (hz >= 1000.0)
        std::snprintf(buf, sizeof buf, "%.2f kHz", hz * 0.001);
    else if (hz >= 100.0)
        std::snprintf(buf, sizeof buf, "%.0f Hz", hz);
    else
        std::snprintf(buf, sizeof buf, "%.1f Hz", hz);
    return buf;
}

std::string msText(double ms) {
    char buf[24];
    if (ms >= 1000.0)
        std::snprintf(buf, sizeof buf, "%.2f s", ms * 0.001);
    else if (ms >= 10.0)
        std::snprintf(buf, sizeof buf, "%.0f ms", ms);
    else
        std::snprintf(buf, sizeof buf, "%.1f ms", ms);
    return buf;
}

float spectrumAt(const std::array<float, Visuals::kSpectrumBands>& bands, float hz) {
    const float u = kFreqAxis.unit(hz);
    const float f = std::clamp(u * static_cast<float>(Visuals::kSpectrumBands - 1), 0.0f,
                               static_cast<float>(Visuals::kSpectrumBands - 1));
    const int i0 = static_cast<int>(f);
    const int i1 = std::min(Visuals::kSpectrumBands - 1, i0 + 1);
    const float t = f - static_cast<float>(i0);
    return lerp(bands[static_cast<std::size_t>(i0)], bands[static_cast<std::size_t>(i1)], t);
}

Pictures Pictured::compute(const Params& p, double sr, double bpm, const std::array<float, 8>& imprint) {
    Pictures out{};
    out.shape = static_cast<Shape>(p.choice(ParamId::shape));
    out.trigger = static_cast<TriggerMode>(p.choice(ParamId::trigger));
    out.tone = static_cast<CarrierTone>(p.choice(ParamId::carrierTone));
    out.chord = static_cast<ChordMode>(p.choice(ParamId::chordMode));
    out.release = static_cast<ReleaseMode>(p.choice(ParamId::releaseMode));
    out.captureBand = static_cast<CaptureBand>(p.choice(ParamId::captureBand));
    out.subOctave = static_cast<SubOctave>(p.choice(ParamId::subOctave));
    out.source = static_cast<SourceMode>(p.choice(ParamId::source));
    out.kitHit = static_cast<KitHit>(p.choice(ParamId::kitHit));
    out.filterModel = filterModelAt(p.choice(ParamId::filterModel));

    out.bpm = std::clamp(bpm, 30.0, 300.0);
    out.spanBeats = resolvedSpanBeats(p.choice(ParamId::span));
    out.durSec = std::max(0.05, out.spanBeats * 60.0 / out.bpm);
    out.startHz = resolvedStartHz(p.choice(ParamId::startRate), static_cast<double>(p[ParamId::startHz]), out.bpm);
    out.targetNote = static_cast<double>(p[ParamId::targetNote]);
    out.targetHz = resolvedTargetHz(out.targetNote, static_cast<double>(p[ParamId::fineTune]));
    out.curve = static_cast<double>(p[ParamId::curve]);
    out.apex = static_cast<double>(p[ParamId::apex]);
    out.dynamics = static_cast<double>(p[ParamId::dynamics]);
    out.audioThreshDb = static_cast<double>(p[ParamId::audioThresh]);
    out.fusionDrive = static_cast<double>(p[ParamId::fusionDrive]);
    out.subLevel = static_cast<double>(p[ParamId::subLevel]);
    out.subSplitHz = static_cast<double>(p[ParamId::subSplitHz]);
    out.captureStartMs = static_cast<double>(p[ParamId::captureStart]);
    out.grainWidth = static_cast<double>(p[ParamId::grainWidth]);
    out.grainPitch = static_cast<double>(p[ParamId::grainPitch]);
    out.filterCutoffHz = static_cast<double>(p[ParamId::filterCutoff]);
    out.filterRes = static_cast<double>(p[ParamId::filterRes]);
    out.filterShape = static_cast<double>(p[ParamId::filterShape]);
    out.filterFusion = static_cast<double>(p[ParamId::filterFusion]);
    out.filterFusedCutoffHz = std::clamp(out.filterCutoffHz * std::exp2(out.filterFusion * 4.0), 20.0, 20000.0);
    out.satDrive = static_cast<double>(p[ParamId::satDrive]);
    out.character = static_cast<double>(p[ParamId::character]);
    out.stereoWidth = static_cast<double>(p[ParamId::stereoWidth]);
    out.spaceMix = static_cast<double>(p[ParamId::spaceMix]);
    out.spaceDecayMs = static_cast<double>(p[ParamId::spaceDecay]);
    out.spaceDampHz = static_cast<double>(p[ParamId::spaceDamp]);
    out.dryDuck = static_cast<double>(p[ParamId::dryDuck]);
    out.mix = static_cast<double>(p[ParamId::mix]);
    out.subLock = p.flag(ParamId::subLock);
    out.reverse = p.flag(ParamId::reverse);
    out.freeze = p.flag(ParamId::freeze);

    // Exact shared ballistic preview (same solver profile as engine).
    const auto bp = p.ballisticParams(out.bpm);
    out.traj = hba::dsp::computeBallisticPreview(bp, out.durSec);

    // Exact FilterResponse (matches sine probe <= 0.08 dB) for both resting and fused-swept cutoffs.
    const auto rate = hba::dsp::FilterRate::make(sr);
    hba::dsp::FilterCoefs restC{}, fusedC{};
    restC.set({out.filterModel, out.filterCutoffHz, out.filterRes, out.filterShape}, rate);
    fusedC.set({out.filterModel, out.filterFusedCutoffHz, out.filterRes, out.filterShape}, rate);
    const hba::dsp::FilterResponse restResp(restC);
    const hba::dsp::FilterResponse fusedResp(fusedC);

    for (int i = 0; i < kCurvePoints; ++i) {
        const double hz = static_cast<double>(gridHz(i));
        out.filterRestDb[static_cast<std::size_t>(i)] = static_cast<float>(
            std::clamp(restResp.db(hz), static_cast<double>(kFloorDb - 6.0f), static_cast<double>(kCeilingDb + 6.0f)));
        out.filterFusedDb[static_cast<std::size_t>(i)] = static_cast<float>(
            std::clamp(fusedResp.db(hz), static_cast<double>(kFloorDb - 6.0f), static_cast<double>(kCeilingDb + 6.0f)));

        const double loMag = std::abs(hba::dsp::response::lr4Lp(hz, out.subSplitHz, sr));
        const double hiMag = std::abs(hba::dsp::response::lr4Hp(hz, out.subSplitHz, sr));
        out.subLowDb[static_cast<std::size_t>(i)] =
            static_cast<float>(std::clamp(hba::dsp::gainToDb(loMag), -36.0, 6.0));
        out.subHighDb[static_cast<std::size_t>(i)] =
            static_cast<float>(std::clamp(hba::dsp::gainToDb(hiMag), -36.0, 6.0));
    }

    // Harmonic carrier spectrum bars matching engine's carrierSample() voices.
    switch (out.tone) {
    case CarrierTone::pure:
        out.carrierHarmonics = {0.95f, 0.26f, 0.05f, 0.02f, 0.0f, 0.0f, 0.0f, 0.0f};
        break;
    case CarrierTone::growl:
        out.carrierHarmonics = {0.92f, 0.56f, 0.36f, 0.24f, 0.16f, 0.11f, 0.08f, 0.05f};
        break;
    case CarrierTone::saw:
        out.carrierHarmonics = {1.00f, 0.50f, 0.33f, 0.25f, 0.20f, 0.16f, 0.14f, 0.12f};
        break;
    case CarrierTone::metal:
        out.carrierHarmonics = {0.82f, 0.18f, 0.72f, 0.28f, 0.14f, 0.52f, 0.10f, 0.36f};
        break;
    case CarrierTone::matched: {
        float peak = 0.0f;
        for (float v : imprint)
            peak = std::max(peak, v);
        if (peak > 0.05f)
            out.carrierHarmonics = imprint;
        else
            out.carrierHarmonics = {0.92f, 0.56f, 0.38f, 0.28f, 0.21f, 0.16f, 0.12f, 0.09f};
        break;
    }
    }

    return out;
}

void Pictured::refresh() {
    const double sr = ctx_.model.sampleRate();
    const auto& eng = ctx_.model.visuals().engine;
    const double bpm =
        eng.bpm >= 30.0f ? static_cast<double>(eng.bpm) : static_cast<double>(ctx_.model.get(ParamId::internalBpm));
    const Params nowP = ctx_.model.playedParams();
    const Params& restP = ctx_.model.restParams();

    Key h;
    h.add(static_cast<float>(sr));
    h.add(static_cast<float>(bpm));
    for (int i = static_cast<int>(ParamId::shape); i < static_cast<int>(ParamId::motion); ++i) {
        h.add(nowP.values[static_cast<std::size_t>(i)]);
        h.add(restP.values[static_cast<std::size_t>(i)]);
    }
    h.add(nowP[ParamId::dynamics]);
    h.add(restP[ParamId::dynamics]);
    h.add(nowP[ParamId::chordMode]);
    h.add(nowP[ParamId::releaseMode]);
    h.add(nowP[ParamId::captureBand]);
    h.add(nowP[ParamId::subLock]);
    h.add(nowP[ParamId::audioThresh]);
    h.add(nowP[ParamId::internalBpm]);
    for (float v : eng.imprint)
        h.add(v);

    const std::uint64_t digest = h.value();
    if (valid_ && digest == lastHash_)
        return;
    lastHash_ = digest;
    key_ = h.asFloat();
    now_ = compute(nowP, sr, bpm, eng.imprint);
    rest_ = compute(restP, sr, bpm, eng.imprint);
    valid_ = true;
}

const Pictures& Pictured::now() {
    refresh();
    return now_;
}

const Pictures& Pictured::rest() {
    refresh();
    return rest_;
}

float Pictured::key() {
    refresh();
    return key_;
}

} // namespace rc::ui
