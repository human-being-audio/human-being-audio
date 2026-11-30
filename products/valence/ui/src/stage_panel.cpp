// SPDX-License-Identifier: AGPL-3.0-or-later
// Valence Live Stage:
//   Left  (63%): Interactive Dual Filter (F1 + F2) log-frequency response + live oscilloscope + draggable F1/F2 orbs
//   Right (37%): Real-time ADAA2 Saturation Transfer Curve + HyperSaw Swarm density/detune/spread visualiser
#include "panels.h"

#include <hba/dsp/adaa.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace vl::ui {

namespace {
constexpr float kMinFreq = 20.0f;
constexpr float kMaxFreq = 20000.0f;
constexpr int kCurvePts = 128;

float freqToNorm(float hz) {
    const float c = std::clamp(hz, kMinFreq, kMaxFreq);
    return std::log(c / kMinFreq) / std::log(kMaxFreq / kMinFreq);
}

float normToFreq(float norm) { return kMinFreq * std::pow(kMaxFreq / kMinFreq, std::clamp(norm, 0.0f, 1.0f)); }

float evalVowelCurve(float f, float fc, float res) {
    const float norm = std::clamp(std::log2(std::max(fc, 60.0f) / 120.0f) / 6.0f, 0.0f, 1.0f) * 4.0f;
    const auto v0 = static_cast<std::size_t>(std::min(3.0f, std::floor(norm)));
    const std::size_t v1 = std::min(v0 + 1u, std::size_t{4});
    const float frac = norm - static_cast<float>(v0);
    constexpr std::array<std::array<float, 3>, 5> kFormants{{
        {730.0f, 1090.0f, 2440.0f},
        {530.0f, 1840.0f, 2480.0f},
        {270.0f, 2290.0f, 3010.0f},
        {570.0f, 840.0f, 2410.0f},
        {300.0f, 870.0f, 2240.0f},
    }};
    constexpr std::array<float, 3> kW{0.62f, 0.56f, 0.36f};
    const float sharp = 6.0f + res * 12.0f;
    float sum = 0.0f;
    for (std::size_t k = 0; k < 3u; ++k) {
        const float fk = kFormants[v0][k] + frac * (kFormants[v1][k] - kFormants[v0][k]);
        const float d = std::log2(std::max(f / fk, 1.0e-4f));
        sum += kW[k] * std::exp(-d * d * sharp);
    }
    return std::clamp(0.14f + sum * (0.68f + res * 0.25f), 0.06f, 0.96f);
}

float evalStagger5Curve(float f, float fc, float res) {
    constexpr std::array<float, 5> kRatios{0.36f, 0.64f, 1.00f, 1.62f, 2.55f};
    constexpr std::array<float, 5> kGains{0.58f, 0.44f, 0.76f, 0.52f, 0.42f};
    const float sharp = 4.5f + res * 11.0f;
    float sum = 0.0f;
    for (std::size_t k = 0; k < 5u; ++k) {
        const float d = std::log2(std::max(f / std::max(fc * kRatios[k], 20.0f), 1.0e-4f));
        sum += kGains[k] * std::exp(-d * d * sharp);
    }
    const float body = 0.26f / std::sqrt(1.0f + std::pow(std::max(f / std::max(fc * 0.55f, 20.0f), 1e-4f), 4.0f));
    return std::clamp(0.14f + body + sum * (0.52f + res * 0.34f), 0.06f, 0.96f);
}

float evalFilterCurve(int mode, bool isFilt2, float f, float fc, float res) {
    const float r = std::max(f / std::max(fc, 15.0f), 1.0e-4f);
    const float lr = std::log2(r);
    const float qBoost = res * 0.44f;

    if (isFilt2) {
        switch (static_cast<Filt2Type>(
            std::clamp(mode, 0, static_cast<int>(spec(ParamId::filt2Type).choices.size()) - 1))) {
        case Filt2Type::lp12:
            return std::clamp(0.14f + 0.62f / std::sqrt(1.0f + std::pow(r, 4.0f)) + qBoost * std::exp(-lr * lr * 12.0f),
                              0.05f, 0.96f);
        case Filt2Type::lp24:
        case Filt2Type::ladder24:
            return std::clamp(0.14f + 0.64f / std::sqrt(1.0f + std::pow(r, 8.0f)) + qBoost * std::exp(-lr * lr * 18.0f),
                              0.05f, 0.96f);
        case Filt2Type::hp12:
            return std::clamp(0.14f + 0.62f / std::sqrt(1.0f + std::pow(1.0f / r, 4.0f)) +
                                  qBoost * std::exp(-lr * lr * 12.0f),
                              0.05f, 0.96f);
        case Filt2Type::bp12:
            return std::clamp(0.12f + (0.64f + qBoost * 0.45f) * std::exp(-lr * lr * (1.8f + res * 6.0f)), 0.05f,
                              0.96f);
        case Filt2Type::notch:
            return std::clamp(0.70f - 0.56f * std::exp(-lr * lr * (5.0f + res * 12.0f)), 0.06f, 0.94f);
        case Filt2Type::vowel:
            return evalVowelCurve(f, fc, res);
        case Filt2Type::combPos:
        case Filt2Type::combNeg: {
            const float sign = static_cast<Filt2Type>(mode) == Filt2Type::combNeg ? -1.0f : 1.0f;
            const float ripples = 0.5f + 0.5f * sign * std::cos(f / std::max(fc * 0.35f, 16.0f) * 6.2831853f);
            return std::clamp(0.44f + (ripples - 0.5f) * (0.28f + res * 0.48f) * 1.4f, 0.08f, 0.94f);
        }
        case Filt2Type::bypass:
            return 0.62f;
        case Filt2Type::stagger5:
            return evalStagger5Curve(f, fc, res);
        case Filt2Type::freqShift: {
            const float shiftNorm = std::clamp(std::log2(std::max(fc, 20.0f) / 1000.0f) / 4.3f, -1.0f, 1.0f);
            const float wave =
                std::sin((std::log2(f / 40.0f) * (2.5f + std::abs(shiftNorm) * 4.0f)) + shiftNorm * 4.0f);
            return std::clamp(0.52f + wave * (0.14f + 0.26f * res), 0.12f, 0.92f);
        }
        case Filt2Type::variSlope: {
            const float order = 4.0f + 8.0f * std::clamp(res, 0.0f, 1.0f);
            return std::clamp(0.14f + 0.64f / std::sqrt(1.0f + std::pow(r, order)) +
                                  qBoost * std::exp(-lr * lr * 20.0f),
                              0.05f, 0.96f);
        }
        }
    }

    switch (
        static_cast<Filt1Type>(std::clamp(mode, 0, static_cast<int>(spec(ParamId::filt1Type).choices.size()) - 1))) {
    case Filt1Type::lp24:
    case Filt1Type::ladder24:
        return std::clamp(0.14f + 0.64f / std::sqrt(1.0f + std::pow(r, 8.0f)) + qBoost * std::exp(-lr * lr * 18.0f),
                          0.05f, 0.96f);
    case Filt1Type::ladder18:
        return std::clamp(0.14f + 0.64f / std::sqrt(1.0f + std::pow(r, 6.0f)) + qBoost * std::exp(-lr * lr * 15.0f),
                          0.05f, 0.96f);
    case Filt1Type::lp12:
    case Filt1Type::ladder12:
        return std::clamp(0.14f + 0.62f / std::sqrt(1.0f + std::pow(r, 4.0f)) + qBoost * std::exp(-lr * lr * 12.0f),
                          0.05f, 0.96f);
    case Filt1Type::ladder6:
        return std::clamp(0.14f + 0.62f / std::sqrt(1.0f + r * r) + qBoost * 0.5f * std::exp(-lr * lr * 8.0f), 0.05f,
                          0.96f);
    case Filt1Type::hp12:
        return std::clamp(0.14f + 0.62f / std::sqrt(1.0f + std::pow(1.0f / r, 4.0f)) +
                              qBoost * std::exp(-lr * lr * 12.0f),
                          0.05f, 0.96f);
    case Filt1Type::bp12:
        return std::clamp(0.12f + (0.66f + qBoost * 0.45f) * std::exp(-lr * lr * (1.8f + res * 6.0f)), 0.05f, 0.96f);
    case Filt1Type::notch:
        return std::clamp(0.70f - 0.56f * std::exp(-lr * lr * (5.0f + res * 12.0f)), 0.06f, 0.94f);
    case Filt1Type::vowel:
        return evalVowelCurve(f, fc, res);
    case Filt1Type::combPos:
    case Filt1Type::combNeg: {
        const float sign = static_cast<Filt1Type>(mode) == Filt1Type::combNeg ? -1.0f : 1.0f;
        const float ripples = 0.5f + 0.5f * sign * std::cos(f / std::max(fc * 0.35f, 16.0f) * 6.2831853f);
        return std::clamp(0.44f + (ripples - 0.5f) * (0.28f + res * 0.48f) * 1.4f, 0.08f, 0.94f);
    }
    case Filt1Type::stagger5:
        return evalStagger5Curve(f, fc, res);
    case Filt1Type::freqShift: {
        const float shiftNorm = std::clamp(std::log2(std::max(fc, 20.0f) / 1000.0f) / 4.3f, -1.0f, 1.0f);
        const float wave = std::sin((std::log2(f / 40.0f) * (2.5f + std::abs(shiftNorm) * 4.0f)) + shiftNorm * 4.0f);
        return std::clamp(0.52f + wave * (0.14f + 0.26f * res), 0.12f, 0.92f);
    }
    case Filt1Type::variSlope: {
        const float order = 4.0f + 8.0f * std::clamp(res, 0.0f, 1.0f);
        return std::clamp(0.14f + 0.64f / std::sqrt(1.0f + std::pow(r, order)) + qBoost * std::exp(-lr * lr * 20.0f),
                          0.05f, 0.96f);
    }
    }
    return 0.5f;
}

float evalSatVisual(SatType type, float x, float drive) {
    if (type == SatType::off || drive <= 0.005f)
        return x;
    const double g = std::exp(static_cast<double>(drive) * 2.15);
    const double xd = static_cast<double>(x);
    switch (type) {
    case SatType::off:
        return x;
    case SatType::lightAsym:
        return static_cast<float>(hba::dsp::AsymLightShaper::eval(xd * 0.95 * g) * 1.15);
    case SatType::softAsym:
        return static_cast<float>(hba::dsp::AsymSoftShaper::eval(xd * 0.85 * g) * 1.55);
    case SatType::tubeAsym:
        return static_cast<float>(hba::dsp::AsymMiddleShaper::eval(xd * 1.15 * g) * 1.35);
    case SatType::hardAsym:
        return std::clamp(x * 1.35f * static_cast<float>(g) + 0.42f * drive, -1.0f, 1.0f) -
               std::clamp(0.42f * drive, -1.0f, 1.0f);
    case SatType::parabolicC1:
        return static_cast<float>(hba::dsp::ParabolicClipShaper::eval(xd * 0.85 * g));
    case SatType::sineFold:
        return std::sin(x * 1.15f * static_cast<float>(g));
    case SatType::digitalWrap:
        return static_cast<float>(hba::dsp::ModuloWrapShaper::eval(xd * 0.95 * g));
    case SatType::bitRate: {
        const float steps = std::max(3.0f, 14.0f - 10.0f * drive);
        return std::round(x * steps) / steps;
    }
    case SatType::rectifier:
        return static_cast<float>(hba::dsp::RectifierShaper::eval(xd * 1.15 * g) * 1.5 - 0.55);
    case SatType::softBounce:
        return static_cast<float>(hba::dsp::SoftBounceShaper::eval(xd * 1.10 * g));
    case SatType::rateFollow: {
        const float steps = std::max(4.0f, 18.0f - 13.0f * drive);
        return std::round(x * steps) / steps;
    }
    case SatType::mintDrive:
        return static_cast<float>(hba::dsp::ParabolicClipShaper::eval(xd * (1.0 + 3.2 * drive)));
    case SatType::curryDrive:
        return static_cast<float>(hba::dsp::AsymMiddleShaper::eval(xd * 1.15 * g) * 1.45);
    case SatType::saffronFuzz:
        return static_cast<float>(hba::dsp::AsymSoftShaper::eval(xd * 1.25 * g) * 1.75);
    case SatType::onionBite:
        return static_cast<float>(0.55 * (hba::dsp::RectifierShaper::eval(xd * 1.2 * g) * 1.4 - 0.45) +
                                  0.65 * std::tanh(xd * 1.1 * g));
    case SatType::chiliMetal:
        return static_cast<float>(hba::dsp::HardClipShaper::eval(hba::dsp::AsymSoftShaper::eval(xd * 1.4 * g) * 2.1));
    }
    return x;
}

struct Rect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    bool contains(float px, float py) const { return px >= x && px <= x + w && py >= y && py <= y + h; }
};

class StagePanel final : public Panel {
  public:
    explicit StagePanel(Context& ctx) : Panel(ctx) {}

    void tick() override { redraw(); }

    void resized() override {
        const float pad = px(10.0f);
        const float gap = px(10.0f);
        const float innerW = width() - 2.0f * pad - gap;
        const float leftW = std::floor(innerW * 0.62f);
        const float rightW = innerW - leftW;
        const float innerH = height() - 2.0f * pad;

        specRect_ = {pad, pad, leftW, innerH};
        rightRect_ = {pad + leftW + gap, pad, rightW, innerH};
    }

    void draw(visage::Canvas& canvas) override {
        drawChrome(canvas);
        drawFilterWell(canvas);
        drawSatAndSwarmWell(canvas);
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const float mx = e.position.x;
        const float my = e.position.y;
        if (!specRect_.contains(mx, my))
            return;

        const Rect plot = spectrumPlotRect();
        const float f1x = plot.x + freqToNorm(context_.model.get(ParamId::cutoff1)) * plot.w;
        const float f1y = plot.y + (1.0f - context_.model.get(ParamId::res1)) * plot.h;
        const float f2x = plot.x + freqToNorm(context_.model.get(ParamId::cutoff2)) * plot.w;
        const float f2y = plot.y + (1.0f - context_.model.get(ParamId::res2)) * plot.h;

        const float d1 = std::hypot(mx - f1x, my - f1y);
        const float d2 = std::hypot(mx - f2x, my - f2y);
        dragMode_ = (d2 < d1) ? DragMode::filt2 : DragMode::filt1;

        if (dragMode_ == DragMode::filt1)
            context_.model.beginPair(ParamId::cutoff1, ParamId::res1);
        else
            context_.model.beginPair(ParamId::cutoff2, ParamId::res2);
        applyDrag(mx, my);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (dragMode_ != DragMode::none)
            applyDrag(e.position.x, e.position.y);
    }

    void mouseUp(const visage::MouseEvent&) override {
        if (dragMode_ == DragMode::filt1)
            context_.model.endPair(ParamId::cutoff1, ParamId::res1);
        else if (dragMode_ == DragMode::filt2)
            context_.model.endPair(ParamId::cutoff2, ParamId::res2);
        dragMode_ = DragMode::none;
    }

  private:
    enum class DragMode { none, filt1, filt2 };

    Rect spectrumPlotRect() const {
        const float padX = px(12.0f);
        const float top = px(30.0f);
        const float bot = px(18.0f);
        return {specRect_.x + padX, specRect_.y + top, std::max(40.0f, specRect_.w - 2.0f * padX),
                std::max(40.0f, specRect_.h - top - bot)};
    }

    void applyDrag(float mx, float my) {
        const Rect plot = spectrumPlotRect();
        const float nx = std::clamp((mx - plot.x) / std::max(1.0f, plot.w), 0.0f, 1.0f);
        const float ny = std::clamp(1.0f - (my - plot.y) / std::max(1.0f, plot.h), 0.0f, 1.0f);
        const float hz = normToFreq(nx);
        if (dragMode_ == DragMode::filt1) {
            context_.model.set(ParamId::cutoff1, clampToRange(spec(ParamId::cutoff1), hz));
            context_.model.set(ParamId::res1, ny);
        } else if (dragMode_ == DragMode::filt2) {
            context_.model.set(ParamId::cutoff2, clampToRange(spec(ParamId::cutoff2), hz));
            context_.model.set(ParamId::res2, ny);
        }
        redraw();
    }

    void drawFilterWell(visage::Canvas& canvas) {
        const float sc = context_.scale;
        const auto& tel = context_.model.visuals();
        const Rect& r = specRect_;
        const Rect plot = spectrumPlotRect();

        drawPanel(canvas, context_, r.x, r.y, r.w, r.h, 0xff080b12u, metric::radiusSmall);
        canvas.setColor(colour::withAlpha(colour::filt, 0.28f));
        canvas.roundedRectangleBorder(r.x, r.y, r.w, r.h, metric::radiusSmall * sc, 1.0f * sc);

        const int routingIdx = static_cast<int>(std::lround(context_.model.get(ParamId::filterRouting)));
        const auto routingLbl =
            spec(ParamId::filterRouting).choices[static_cast<std::size_t>(std::clamp(routingIdx, 0, 3))];
        const std::string title = "DUAL FILTER \xc2\xb7 " + std::string(routingLbl);
        drawLabel(canvas, context_, title, r.x + px(12.0f), r.y + px(7.0f), px(230.0f), px(16.0f), colour::filt,
                  visage::Font::kLeft, 9.4f, Weight::semibold);

        char stats[112];
        std::snprintf(stats, sizeof stats, "F1 %.0f Hz   \xc2\xb7   F2 %.0f Hz   \xc2\xb7   ENV %.0f%%",
                      static_cast<double>(tel.effCutoff1), static_cast<double>(tel.effCutoff2),
                      static_cast<double>(tel.envFiltValue * 100.0f));
        drawLabel(canvas, context_, stats, r.x + r.w - px(290.0f), r.y + px(7.0f), px(278.0f), px(16.0f),
                  colour::textDim, visage::Font::kRight, 9.2f, Weight::medium);

        // Log frequency gridlines
        constexpr std::array<float, 6> kGridHz{50.0f, 120.0f, 350.0f, 1000.0f, 4000.0f, 12000.0f};
        constexpr std::array<const char*, 6> kGridLbl{"50", "120", "350", "1k", "4k", "12k"};
        for (std::size_t i = 0; i < kGridHz.size(); ++i) {
            const float gx = plot.x + freqToNorm(kGridHz[i]) * plot.w;
            canvas.setColor(colour::withAlpha(colour::edge, 0.55f));
            canvas.rectangle(gx, plot.y, 1.0f * sc, plot.h);
            drawLabel(canvas, context_, kGridLbl[i], gx - px(16.0f), plot.y + plot.h + px(1.0f), px(32.0f), px(14.0f),
                      colour::textFaint, visage::Font::kCenter, 8.4f);
        }

        // Emerald Mono Sub LR4 Crossover curtain (bass phase-safety indicator)
        const float monoHz = context_.model.get(ParamId::monoSubHz);
        if (monoHz > 22.0f) {
            const float subX = plot.x + freqToNorm(monoHz) * plot.w;
            canvas.setColor(colour::withAlpha(colour::mod, 0.11f));
            canvas.rectangle(plot.x, plot.y, std::max(0.0f, subX - plot.x), plot.h);
            canvas.setColor(colour::withAlpha(colour::mod, 0.72f));
            canvas.rectangle(subX - 0.75f * sc, plot.y, 1.5f * sc, plot.h);
            drawLabel(canvas, context_, "MONO SUB", plot.x + px(4.0f), plot.y + px(3.0f), px(72.0f), px(13.0f),
                      colour::withAlpha(colour::mod, 0.88f), visage::Font::kLeft, 8.2f, Weight::semibold);
        }

        // Background live waveform scope
        drawCurve(canvas, context_, tel.scope, plot.x, plot.y + plot.h * 0.16f, plot.w, plot.h * 0.68f,
                  colour::withAlpha(colour::text, 0.22f), -1.0f, 1.0f, 0.0f, 0.0f, 1.2f);

        // Filter 1 (amber) & Filter 2 (cyan) response curves
        const int f1Mode = static_cast<int>(std::lround(context_.model.get(ParamId::filt1Type)));
        const int f2Mode = static_cast<int>(std::lround(context_.model.get(ParamId::filt2Type)));
        const float r1 = context_.model.get(ParamId::res1);
        const float r2 = context_.model.get(ParamId::res2);

        std::array<float, kCurvePts> c1{}, c2{};
        for (int i = 0; i < kCurvePts; ++i) {
            const float hz = normToFreq(static_cast<float>(i) / static_cast<float>(kCurvePts - 1));
            c1[static_cast<std::size_t>(i)] = evalFilterCurve(f1Mode, false, hz, tel.effCutoff1, r1);
            c2[static_cast<std::size_t>(i)] = evalFilterCurve(f2Mode, true, hz, tel.effCutoff2, r2);
        }

        drawCurve(canvas, context_, c2, plot.x, plot.y, plot.w, plot.h, colour::osc, 0.0f, 1.0f, 0.11f, 0.0f, 1.8f);
        drawCurve(canvas, context_, c1, plot.x, plot.y, plot.w, plot.h, colour::filt, 0.0f, 1.0f, 0.16f, 0.0f, 2.2f);

        const auto drawOrb = [&](float baseHz, float effHz, float res, unsigned col, const char* tag, bool active) {
            const float bx = plot.x + freqToNorm(baseHz) * plot.w;
            const float ex = plot.x + freqToNorm(effHz) * plot.w;
            const float y = plot.y + (1.0f - std::clamp(res, 0.0f, 1.0f)) * plot.h;

            if (std::abs(ex - bx) > 2.0f * sc) {
                canvas.setColor(colour::withAlpha(col, 0.45f));
                canvas.segment(bx, y, ex, y, 1.5f * sc, true);
                const float md = 9.0f * sc;
                canvas.setColor(colour::withAlpha(col, 0.30f));
                canvas.circle(ex - md * 0.5f, y - md * 0.5f, md);
            }

            const float halo = (active ? 22.0f : 16.0f) * sc;
            canvas.setColor(colour::withAlpha(col, active ? 0.34f : 0.20f));
            canvas.circle(bx - halo * 0.5f, y - halo * 0.5f, halo);

            const float dot = 9.0f * sc;
            canvas.setColor(col);
            canvas.circle(bx - dot * 0.5f, y - dot * 0.5f, dot);
            canvas.setColor(0xffffffffu);
            canvas.circle(bx - 2.0f * sc, y - 2.0f * sc, 4.0f * sc);

            drawLabel(canvas, context_, tag, bx - px(14.0f), y - px(18.0f), px(28.0f), px(14.0f), col,
                      visage::Font::kCenter, 8.6f, Weight::semibold);
        };

        drawOrb(context_.model.get(ParamId::cutoff2), tel.effCutoff2, r2, colour::osc, "F2",
                dragMode_ == DragMode::filt2);
        drawOrb(context_.model.get(ParamId::cutoff1), tel.effCutoff1, r1, colour::filt, "F1",
                dragMode_ == DragMode::filt1);
    }

    void drawSatAndSwarmWell(visage::Canvas& canvas) {
        const float sc = context_.scale;
        const auto& tel = context_.model.visuals();
        const Rect& r = rightRect_;

        const float gap = px(8.0f);
        const float halfW = std::floor((r.w - gap) * 0.5f);
        const Rect satR{r.x, r.y, halfW, r.h};
        const Rect swarmR{r.x + halfW + gap, r.y, r.w - halfW - gap, r.h};

        // --- Left sub-well: ADAA2 Saturation Transfer Curve ---
        drawPanel(canvas, context_, satR.x, satR.y, satR.w, satR.h, 0xff080b12u, metric::radiusSmall);
        canvas.setColor(colour::withAlpha(colour::sat, 0.30f));
        canvas.roundedRectangleBorder(satR.x, satR.y, satR.w, satR.h, metric::radiusSmall * sc, 1.0f * sc);

        const int satIdx = std::clamp(static_cast<int>(std::lround(context_.model.get(ParamId::satType))), 0,
                                      static_cast<int>(spec(ParamId::satType).choices.size()) - 1);
        const std::string satName(spec(ParamId::satType).choices[static_cast<std::size_t>(satIdx)]);
        drawLabel(canvas, context_, "ADAA2 \xc2\xb7 " + satName, satR.x + px(10.0f), satR.y + px(7.0f),
                  satR.w - px(20.0f), px(16.0f), colour::sat, visage::Font::kLeft, 9.2f, Weight::semibold);

        const float pxPad = px(12.0f);
        const Rect sp{satR.x + pxPad, satR.y + px(28.0f), satR.w - 2.0f * pxPad, satR.h - px(44.0f)};
        canvas.setColor(colour::withAlpha(colour::edge, 0.55f));
        canvas.rectangle(sp.x, sp.y + sp.h * 0.5f, sp.w, 1.0f * sc);
        canvas.rectangle(sp.x + sp.w * 0.5f, sp.y, 1.0f * sc, sp.h);
        // Unity diagonal reference
        canvas.setColor(colour::withAlpha(colour::textFaint, 0.30f));
        canvas.segment(sp.x, sp.y + sp.h, sp.x + sp.w, sp.y, 1.0f * sc, false);

        std::array<float, 65> xfer{};
        const auto satType = static_cast<SatType>(satIdx);
        for (std::size_t i = 0; i < xfer.size(); ++i) {
            const float x = -1.0f + 2.0f * static_cast<float>(i) / static_cast<float>(xfer.size() - 1u);
            xfer[i] = std::clamp(evalSatVisual(satType, x, tel.effDrive), -1.05f, 1.05f);
        }
        drawCurve(canvas, context_, xfer, sp.x, sp.y, sp.w, sp.h, colour::sat, -1.1f, 1.1f, 0.12f, 0.0f, 2.0f);

        const char* posTxt = context_.model.get(ParamId::satPost) >= 0.5f ? "POST-FILTERS"
                                                                          : "INTER-FILTER (F1\xe2\x86\x92"
                                                                            "F2)";
        drawLabel(canvas, context_, posTxt, satR.x + px(8.0f), satR.y + satR.h - px(16.0f), satR.w - px(16.0f),
                  px(13.0f), colour::textFaint, visage::Font::kCenter, 8.2f, Weight::medium);

        // --- Right sub-well: HyperSaw / Oscillator Swarm Visualiser ---
        drawPanel(canvas, context_, swarmR.x, swarmR.y, swarmR.w, swarmR.h, 0xff080b12u, metric::radiusSmall);
        canvas.setColor(colour::withAlpha(colour::osc, 0.30f));
        canvas.roundedRectangleBorder(swarmR.x, swarmR.y, swarmR.w, swarmR.h, metric::radiusSmall * sc, 1.0f * sc);

        const int oscMode = std::clamp(static_cast<int>(std::lround(context_.model.get(ParamId::osc1Mode))), 0, 7);
        const std::string modeName(spec(ParamId::osc1Mode).choices[static_cast<std::size_t>(oscMode)]);
        drawLabel(canvas, context_, "OSC 1 \xc2\xb7 " + modeName, swarmR.x + px(10.0f), swarmR.y + px(7.0f),
                  swarmR.w - px(20.0f), px(16.0f), colour::osc, visage::Font::kLeft, 9.2f, Weight::semibold);

        const Rect wp{swarmR.x + px(12.0f), swarmR.y + px(30.0f), swarmR.w - px(24.0f), swarmR.h - px(48.0f)};
        const auto modeEnum = static_cast<OscMode>(oscMode);
        if (modeEnum == OscMode::hyperSaw || modeEnum == OscMode::hyperPulse) {
            const bool isPulse = (modeEnum == OscMode::hyperPulse);
            const float dens = std::clamp(context_.model.get(ParamId::hyperDensity), 1.0f, 9.0f);
            const float det = std::clamp(tel.effDetune, 0.0f, 1.0f);
            const float spread = std::clamp(context_.model.get(ParamId::hyperSpread), 0.0f, 1.0f);
            const float span = 0.375f + 0.125f * (dens - 1.0f);
            const int nFull = static_cast<int>(std::floor(dens));
            const float frac = dens - static_cast<float>(nFull);
            const int active = std::min(9, frac > 0.001f ? nFull + 1 : nFull);
            constexpr std::array<float, 9> kRing{0.0f, 1.0f, -1.0f, 2.0f, -2.0f, 3.0f, -3.0f, 4.0f, -4.0f};
            const float denom = std::max(1.0f, (dens - 1.0f) * 0.5f);

            canvas.setColor(colour::withAlpha(colour::edge, 0.6f));
            canvas.rectangle(wp.x, wp.y + wp.h, wp.w, 1.0f * sc);

            const float cx = wp.x + wp.w * 0.5f;
            const float barW = px(isPulse ? 6.0f : 5.0f);
            for (int i = 0; i < active; ++i) {
                const float wv = (i == nFull && frac > 0.001f) ? frac : 1.0f;
                const float normPos = active > 1 ? (kRing[static_cast<std::size_t>(i)] / denom) : 0.0f;
                const float xOff = normPos * (0.14f + 0.34f * det * span) * wp.w;
                const float hBar = wp.h * (0.35f + 0.60f * wv) * (i == 0 ? 1.0f : (0.72f + 0.24f * spread));
                const unsigned col =
                    i == 0 ? colour::text
                           : colour::lerpArgb(isPulse ? colour::osc2 : colour::osc,
                                              isPulse ? colour::osc : colour::osc2, std::abs(normPos) * 0.7f);
                canvas.setColor(colour::withAlpha(col, 0.28f + 0.62f * wv));
                canvas.roundedRectangle(cx + xOff - barW * 0.5f, wp.y + wp.h - hBar, barW, hBar, barW * 0.4f);
            }

            char swInfo[64];
            std::snprintf(swInfo, sizeof swInfo, "%.1f %s  \xc2\xb7  %.0f%% WIDE  \xc2\xb7  MORPH %.0f%%",
                          static_cast<double>(dens), isPulse ? "PULSES" : "SAWS", static_cast<double>(spread * 100.0f),
                          static_cast<double>(tel.effMorph * 100.0f));
            drawLabel(canvas, context_, swInfo, swarmR.x + px(8.0f), swarmR.y + swarmR.h - px(16.0f),
                      swarmR.w - px(16.0f), px(13.0f), colour::textFaint, visage::Font::kCenter, 8.2f, Weight::medium);
        } else {
            // Live single-cycle waveform visualizer for Wavetable, WavePWM, Formant, Grain, TZFM, Classic VA
            canvas.setColor(colour::withAlpha(colour::edge, 0.55f));
            canvas.rectangle(wp.x, wp.y + wp.h * 0.5f, wp.w, 1.0f * sc);
            drawCurve(canvas, context_, tel.oscWave, wp.x, wp.y, wp.w, wp.h, colour::osc, -1.25f, 1.25f, 0.16f, 0.0f,
                      2.0f);

            const int bankIdx = std::clamp(static_cast<int>(std::lround(context_.model.get(ParamId::osc1Wave))), 0,
                                           static_cast<int>(spec(ParamId::osc1Wave).choices.size()) - 1);
            std::string bankName(spec(ParamId::osc1Wave).choices[static_cast<std::size_t>(bankIdx)]);
            if (bankIdx == 16) {
                const std::string uw = context_.model.userWavName();
                bankName = uw.empty() ? "Drop WAV -> User WT" : ("WAV: " + uw);
            }
            char wfInfo[96];
            std::snprintf(wfInfo, sizeof wfInfo, "%s  \xc2\xb7  MORPH %.0f%%", bankName.c_str(),
                          static_cast<double>(tel.effMorph * 100.0f));
            drawLabel(canvas, context_, wfInfo, swarmR.x + px(8.0f), swarmR.y + swarmR.h - px(16.0f),
                      swarmR.w - px(16.0f), px(13.0f), colour::textFaint, visage::Font::kCenter, 8.2f, Weight::medium);
        }
    }

    Rect specRect_{};
    Rect rightRect_{};
    DragMode dragMode_ = DragMode::none;
};

} // namespace

std::unique_ptr<Panel> makeStagePanel(Context& context) { return std::make_unique<StagePanel>(context); }

} // namespace vl::ui
