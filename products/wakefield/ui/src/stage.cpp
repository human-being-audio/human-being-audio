// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "panels.h"
#include "pictures.h"

#include <hba/kit/controls.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>
#include <hba/kit/narrow.h>
#include <hba/kit/page.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace wk::ui {

namespace {

using hba::kit::Hotspot;
using hba::kit::TextButton;
using hba::ui::colour::withAlpha;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kHeroY = 50.0f, kHeroH = 282.0f;
constexpr float kFieldW = 876.0f;
constexpr float kSideX = kMarginX + kFieldW + 22.0f;
constexpr float kSideW = kMarginX + kStageW - kSideX;
constexpr float kMiniY = 342.0f, kMiniH = 22.0f;
constexpr float kStationLine = 368.0f, kStationH = 40.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{{
    {"Surface", Focus::surface},
    {"Kinetic", Focus::kinetic},
    {"Clamp", Focus::clamp},
    {"Pickups", Focus::pickups},
    {"Output", Focus::output},
}};

struct OrbitChip {
    const char* label;
    int value;
};
constexpr std::array<OrbitChip, 4> kOrbitChips{{
    {"MAN", 0},
    {"ORB", 1},
    {"FIG8", 2},
    {"PICK", 3},
}};

std::string pct(float v) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d%%", static_cast<int>(std::lround(v * 100.0f)));
    return buf;
}

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::surface:
        return hba::kit::choiceName(ctx, static_cast<int>(ParamId::surfaceMode)) + "  " +
               pct(m.effective(ParamId::crash));
    case Focus::kinetic:
        return "Wake  " + pct(m.effective(ParamId::machWake));
    case Focus::clamp:
        return hba::kit::choiceName(ctx, static_cast<int>(ParamId::clampShape));
    case Focus::pickups:
        return "Sub  " + m.format(ParamId::subPivot, m.effective(ParamId::subPivot));
    case Focus::output:
        return pct(m.effective(ParamId::mix)) + " mix  " +
               m.format(ParamId::outputGain, m.effective(ParamId::outputGain));
    default:
        return {};
    }
}

void panelBox(visage::Canvas& canvas, const Context& ctx, float x, float y, float w, float h) {
    const auto& t = ctx.theme;
    canvas.setColor(visage::Brush::vertical(visage::Color(t.inkA(0.036f)), visage::Color(t.inkA(0.012f))));
    canvas.roundedRectangle(x, y, w, h, ctx.px(6.0f));
    canvas.setColor(t.inkA(0.08f));
    canvas.roundedRectangleBorder(x, y, w, h, ctx.px(6.0f), 1.0f);
}

class Stage final : public Panel, public hba::kit::NarrowStage {
  public:
    explicit Stage(Context& ctx) : Panel(ctx) {
        setName("Stage");
        surfaceRow_ = &add<hba::kit::TokenRow>(ctx, ParamId::surfaceMode, 10.2f, 9.5f, 22.0f);
        sources_ = &add<hba::kit::SourceStrip>(
            ctx, std::vector<int>{static_cast<int>(ModSource::mod1), static_cast<int>(ModSource::mod2),
                                  static_cast<int>(ModSource::mod3), static_cast<int>(ModSource::mod4),
                                  static_cast<int>(ModSource::env), static_cast<int>(ModSource::key),
                                  static_cast<int>(ModSource::bend), static_cast<int>(ModSource::wheel),
                                  static_cast<int>(ModSource::slide), static_cast<int>(ModSource::pressure),
                                  hba::kit::kNoSource});

        field_ = &add<Graph>(ctx);
        wavefieldStageGraph(ctx, *field_, false);

        for (std::size_t i = 0; i < kOrbitChips.size(); ++i) {
            const float val = static_cast<float>(kOrbitChips[i].value);
            auto& btn = add<TextButton>(
                ctx, kOrbitChips[i].label,
                [&ctx, val] {
                    auto& m = ctx.model;
                    m.begin(ParamId::orbitMode);
                    m.set(ParamId::orbitMode, val);
                    m.end(ParamId::orbitMode);
                },
                9.2f);
            btn.setLook(TextButton::Look::framed);
            btn.setOnRightClick([&ctx, &btn] {
                hba::kit::showControlMenu(ctx, btn, static_cast<int>(ParamId::orbitMode),
                                          {btn.width() * 0.5f, btn.height() * 0.5f});
            });
            orbitBtns_[i] = &btn;
        }

        strikeBtn_ = &add<TextButton>(ctx, "STRIKE", [&ctx] { ctx.model.strike(1.65f); }, 9.4f);
        strikeBtn_->setLook(TextButton::Look::framed);

        dampBtn_ = &add<TextButton>(ctx, "DAMP", [&ctx] { ctx.model.damp(); }, 9.4f);
        dampBtn_->setLook(TextButton::Look::framed);

        freezeBtn_ = &add<TextButton>(
            ctx, "FREEZE",
            [&ctx] {
                auto& m = ctx.model;
                const bool on = m.get(ParamId::freeze) < 0.5f;
                m.begin(ParamId::freeze);
                m.set(ParamId::freeze, on ? 1.0f : 0.0f);
                m.end(ParamId::freeze);
            },
            9.4f);
        freezeBtn_->setLook(TextButton::Look::framed);
        freezeBtn_->setOnRightClick([&ctx, this] {
            hba::kit::showControlMenu(ctx, *freezeBtn_, static_cast<int>(ParamId::freeze),
                                      {freezeBtn_->width() * 0.5f, freezeBtn_->height() * 0.5f});
        });

        for (std::size_t i = 0; i < kStations.size(); ++i) {
            const auto st = kStations[i];
            touchTabs_[i] = &add<TextButton>(ctx, st.name, [&ctx, st] { ctx.openStation(st.focus); }, 10.0f);
            stations_.push_back(&add<Hotspot>(
                ctx,
                [&ctx, st] {
                    return std::string(st.name) + " page" + (ctx.focus == st.focus ? ", open" : "") + ", " +
                           stationValue(ctx, st.focus);
                },
                [&ctx, st] { ctx.openStation(st.focus); }));
            stations_.back()->setRow(&stations_);
        }
    }

    float rowHeight() const { return std::max(48.f, px(48.f)); }
    float stationsHeight() const override { return 2.f * rowHeight(); }
    std::optional<hba::kit::NarrowPicture> narrowPicture(float) const override { return std::nullopt; }
    float sourcesHeight(float w) override { return rowHeight() * static_cast<float>(sources_->rowsIn(w)); }

    void placeNarrow(visage::Bounds stations, std::optional<visage::Bounds>,
                     std::optional<visage::Bounds> sources) override {
        field_->setVisible(false);
        surfaceRow_->setVisible(false);
        sources_->setVisible(sources.has_value());
        if (sources)
            sources_->setBounds(sources->x(), sources->y(), sources->width(), sources->height());
        touchButtons(stations.x(), stations.y(), stations.width());
    }

    void touchButtons(float x, float y, float w) {
        const float row = rowHeight();
        const auto buttons = [&](auto& items, float start, float span) {
            const auto slot = span / static_cast<float>(items.size());
            for (std::size_t i = 0; i < items.size(); ++i)
                items[i]->setBounds(x + start + static_cast<float>(i) * slot + 2.f, y + 2.f, slot - 4.f, row - 4.f);
        };
        std::array<TextButton*, 7> topRow{orbitBtns_[0], orbitBtns_[1], orbitBtns_[2], orbitBtns_[3],
                                          strikeBtn_,    dampBtn_,      freezeBtn_};
        buttons(topRow, 0.f, w);
        y += row;
        buttons(touchTabs_, 0.f, w);
    }

    void touchLayout(float w) {
        const float margin = std::max(18.f, px(12.f));
        const float inner = w - 2.f * margin;
        float y = px(4.f);
        const float sourceWidth = std::min(sources_->touchWidth(), inner);
        const float sourceHeight = sourcesHeight(sourceWidth);
        const float modeWidth = inner - sourceWidth - 8.f;
        const float modeHeight = std::max(rowHeight(), surfaceRow_->preferredHeight(modeWidth));
        surfaceRow_->setBounds(margin, y, modeWidth, modeHeight);
        sources_->setBounds(margin + inner - sourceWidth, y, sourceWidth, sourceHeight);
        y += std::max(modeHeight, sourceHeight);
        const float plot = std::max(45.f, height() - y - stationsHeight() - 14.f);
        field_->setBounds(margin, y, inner, plot);
        touchButtons(margin, y + plot, inner);
    }

    void resized() override {
        for (std::size_t i = 0; i < stations_.size(); ++i) {
            stations_[i]->setVisible(!context_.touch);
            touchTabs_[i]->setVisible(context_.touch);
        }
        if (context_.narrow)
            return;
        field_->setVisible(true);
        surfaceRow_->setVisible(true);
        sources_->setVisible(true);
        if (context_.touch) {
            touchLayout(width());
            return;
        }
        surfaceRow_->setBounds(px(kMarginX), px(14.0f), px(500.0f), px(24.0f));
        sources_->setBounds(px(572.0f), px(12.0f), px(648.0f), px(26.0f));
        field_->setBounds(px(kMarginX), px(kHeroY), px(kFieldW), px(kHeroH));

        const float pad = 12.0f;
        const float innerW = kSideW - 2.0f * pad;
        const float chipGap = 6.0f;
        const float chipW = (innerW - 3.0f * chipGap) * 0.25f;
        for (std::size_t i = 0; i < orbitBtns_.size(); ++i)
            orbitBtns_[i]->setBounds(px(kSideX + pad + static_cast<float>(i) * (chipW + chipGap)), px(kHeroY + 186.0f),
                                     px(chipW), px(24.0f));

        const float gap = 6.0f;
        const float btnW = (kSideW - 2.0f * gap) / 3.0f;
        strikeBtn_->setBounds(px(kSideX), px(kHeroY + 230.0f), px(btnW), px(28.0f));
        dampBtn_->setBounds(px(kSideX + btnW + gap), px(kHeroY + 230.0f), px(btnW), px(28.0f));
        freezeBtn_->setBounds(px(kSideX + 2.0f * (btnW + gap)), px(kHeroY + 230.0f), px(btnW), px(28.0f));

        const float colW = px(kStageW / static_cast<float>(kStations.size()));
        for (std::size_t i = 0; i < stations_.size(); ++i)
            stations_[i]->setBounds(px(kMarginX) + static_cast<float>(i) * colW, px(kMiniY - 4.0f), colW,
                                    px(kStationLine + kStationH - kMiniY + 4.0f));
    }

    void tick() override {
        const float k = drawKey();
        if (k != syncedKey_) {
            syncedKey_ = k;
            const int orb = static_cast<int>(std::lround(context_.model.get(ParamId::orbitMode)));
            for (std::size_t i = 0; i < orbitBtns_.size(); ++i) {
                const bool on = orb == kOrbitChips[i].value;
                orbitBtns_[i]->setLook(on ? TextButton::Look::primary : TextButton::Look::framed);
                orbitBtns_[i]->setActive(on);
            }
            const bool frozen = context_.model.get(ParamId::freeze) > 0.5f;
            freezeBtn_->setLabel(frozen ? "FROZEN" : "FREEZE");
            freezeBtn_->setLook(frozen ? TextButton::Look::primary : TextButton::Look::framed);
            freezeBtn_->setActive(frozen);
            for (std::size_t i = 0; i < touchTabs_.size(); ++i)
                touchTabs_[i]->setActive(context_.focus == kStations[i].focus);
            for (auto* st : stations_)
                st->sync();
        }
        bool moving = false;
        for (std::size_t i = 0; i < glow_.size(); ++i) {
            glow_[i].target = static_cast<int>(i) == hover_ ? 1.0f : 0.0f;
            moving = glow_[i].step(context_.dt, 0.06f) || moving;
        }
        if (moving || k != drawnKey_ || context_.model.sounding())
            redraw();
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int h = stationAt(e.position.x, e.position.y);
        if (h != hover_) {
            hover_ = h;
            setCursorStyle(h >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
    }

    void mouseExit(const visage::MouseEvent&) override {
        if (hover_ != -1) {
            hover_ = -1;
            setCursorStyle(visage::MouseCursor::Arrow);
            redraw();
        }
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (!e.isLeftButton())
            return;
        const int st = stationAt(e.position.x, e.position.y);
        if (st >= 0)
            context_.openStation(kStations[static_cast<std::size_t>(st)].focus);
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = drawKey();
        const auto& t = context_.theme;
        canvas.setColor(t.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());

        if (context_.touch)
            return;
        panelBox(canvas, context_, px(kMarginX), px(kHeroY), px(kFieldW), px(kHeroH));

        // Mach & GPU Engine Telemetry Card on right.
        const float sx = px(kSideX), sy = px(kHeroY), sw = px(kSideW), sh = px(220.0f);
        panelBox(canvas, context_, sx, sy, sw, sh);
        caps(canvas, context_, "KINETIC MACH", sx + px(14.0f), sy + px(13.0f), px(12.0f), 0.55f, 9.0f);

        const auto& eng = context_.model.visuals().engine;
        const float mach = eng.machNumber;
        char mbuf[32];
        std::snprintf(mbuf, sizeof mbuf, "%.2f×", static_cast<double>(mach));
        tabular(canvas, context_, mbuf, sx + px(14.0f), sy + px(28.0f), px(34.0f), 27.0f, 1.0f, Weight::semibold,
                visage::Font::kLeft, sw - px(28.0f), mach >= 1.0f ? machColour(mach) : t.accent);

        const char* regime = mach >= 1.0f    ? "SUPERSONIC MACH WAKE"
                             : mach >= 0.25f ? "STRIBECK BOW FRICTION"
                             : eng.frozen    ? "FRICTIONLESS FREEZE"
                                             : "READY · DRAG OR STRIKE";
        caps(canvas, context_, regime, sx + px(14.0f), sy + px(65.0f), px(12.0f), 0.72f, 8.6f, visage::Font::kLeft,
             sw - px(28.0f), mach >= 1.0f ? machColour(mach) : t.ink);

        // Live Mach gauge bar (0 .. 2.5x with Mach 1.0 sonic tick) + PDE telemetry readout.
        const float gx = sx + px(14.0f), gy = sy + px(92.0f), gw = sw - px(28.0f), gh = px(10.0f);
        canvas.setColor(t.inkA(0.10f));
        canvas.roundedRectangle(gx, gy, gw, gh, px(5.0f));
        const float fillU = std::clamp(mach / 2.5f, 0.0f, 1.0f);
        if (fillU > 0.01f) {
            canvas.setColor(machColour(mach));
            canvas.roundedRectangle(gx, gy, gw * fillU, gh, px(5.0f));
        }
        const float sonicTick = gx + gw * (1.0f / 2.5f);
        vline(canvas, sonicTick, gy - px(4.0f), gh + px(8.0f), std::max(1.2f, px(1.5f)),
              withAlpha(machColour(1.2f), 0.85f));
        caps(canvas, context_, "M1", sonicTick - px(10.0f), gy + gh + px(5.0f), px(11.0f), 0.55f, 7.6f,
             visage::Font::kCenter, px(20.0f), t.ink);

        // Live physical surface summary (Grid, Clamp, Vortex).
        char physBuf[64];
        std::snprintf(physBuf, sizeof physBuf, "GRID %d²  ·  CLAMP %s", eng.gridN > 0 ? eng.gridN : 128,
                      hba::kit::choiceName(context_, static_cast<int>(ParamId::clampShape)).c_str());
        text(canvas, context_, physBuf, sx + px(14.0f), sy + px(126.0f), sw - px(28.0f), px(16.0f), 9.6f, 0.68f,
             Weight::medium);

        char flqBuf[64];
        const float flqD = context_.model.effective(ParamId::floquetDepth);
        if (flqD > 0.01f)
            std::snprintf(flqBuf, sizeof flqBuf, "VORTEX %d%%  ·  %+.0f Hz",
                          static_cast<int>(std::lround(flqD * 100.0f)),
                          static_cast<double>(context_.model.effective(ParamId::floquetRate)));
        else
            std::snprintf(flqBuf, sizeof flqBuf, "ORBIT %s  ·  %.1f Hz",
                          hba::kit::choiceName(context_, static_cast<int>(ParamId::orbitMode)).c_str(),
                          static_cast<double>(context_.model.effective(ParamId::orbitRate)));
        text(canvas, context_, flqBuf, sx + px(14.0f), sy + px(148.0f), sw - px(28.0f), px(16.0f), 9.4f, 0.54f,
             Weight::regular);

        // Bottom GPU engine status line with live indicator dot.
        const unsigned dotCol = eng.frozen                           ? hba::kit::oklchArgb(72.0f, 0.80f, 0.14f)
                                : eng.backend != ComputeBackend::cpu ? t.accent
                                                                     : t.inkA(0.45f);
        const float dotR = px(2.7f);
        const float footY = px(kHeroY + 264.0f);
        canvas.setColor(dotCol);
        canvas.circle(sx + px(2.0f), footY + px(8.0f) - dotR, dotR * 2.0f);
        char stBuf[96];
        if (eng.gpuBlockUs > 1.0f)
            std::snprintf(stBuf, sizeof stBuf, "%s · %d² · %.2f ms · %s", backendShortName(eng.backend),
                          eng.gridN > 0 ? eng.gridN : 128, static_cast<double>(eng.gpuBlockUs) * 0.001,
                          eng.frozen ? "Frozen" : "GPU Live");
        else
            std::snprintf(stBuf, sizeof stBuf, "%s · %d² · %s", backendShortName(eng.backend),
                          eng.gridN > 0 ? eng.gridN : 128, eng.frozen ? "Frozen" : "Ready");
        text(canvas, context_, stBuf, sx + px(12.0f), footY, sw - px(12.0f), px(16.0f), 9.6f, 0.56f, Weight::regular);

        drawStationMinis(canvas);
        drawStations(canvas);
    }

  private:
    float drawKey() const {
        const auto& v = context_.model.visuals();
        Key k;
        k(static_cast<int>(context_.focus))(pictureKey(context_));
        k(std::round(static_cast<double>(std::max(v.peakDbLeft, -90.0f))));
        k(std::round(static_cast<double>(std::max(v.peakDbRight, -90.0f))));
        return k.asFloat();
    }

    int stationAt(float x, float y) const {
        if (context_.touch || y < px(kMiniY - 4.0f) || y > px(kStationLine + kStationH))
            return -1;
        const float colW = px(kStageW / static_cast<float>(kStations.size()));
        const int i = static_cast<int>(std::floor((x - px(kMarginX)) / colW));
        return i >= 0 && i < kStationCount ? i : -1;
    }

    void drawStationMinis(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        auto& m = context_.model;
        const float colW = px(kStageW / static_cast<float>(kStations.size()));
        const float w = colW - px(108.0f), h = px(kMiniH);
        const float y = px(kMiniY);
        const float line = std::max(1.0f, px(1.2f));

        for (std::size_t i = 0; i < kStations.size(); ++i) {
            const auto st = kStations[i];
            const bool on = context_.focus == st.focus;
            const float bright = on ? 1.0f : lerp(0.45f, 0.85f, glow_[i].value);
            const float x = px(kMarginX) + (static_cast<float>(i) + 0.5f) * colW - w * 0.5f;

            switch (st.focus) {
            case Focus::surface: {
                auto& d = minis_[i];
                constexpr int cnt = 32;
                d.setNumPoints(cnt);
                const float crash = m.effective(ParamId::crash);
                for (int k = 0; k < cnt; ++k) {
                    const float u = static_cast<float>(k) / (cnt - 1);
                    const float ratio = 1.0f + crash * (u * u / (0.25f + u * u));
                    d[k] = 1.0f - std::clamp((ratio - 0.9f) / 1.3f, 0.05f, 0.95f);
                }
                canvas.setColor(withAlpha(t.accent, 0.92f * bright));
                canvas.graphLine(d, x, y, w, h, line);
                break;
            }
            case Focus::kinetic: {
                const float mach = m.visuals().engine.machNumber;
                const float fill = std::clamp(mach / 2.5f, 0.08f, 1.0f);
                canvas.setColor(t.inkA(0.12f * bright));
                canvas.roundedRectangle(x, y + h * 0.36f, w, px(6.0f), px(3.0f));
                canvas.setColor(withAlpha(machColour(mach), 0.92f * bright));
                canvas.roundedRectangle(x, y + h * 0.36f, w * fill, px(6.0f), px(3.0f));
                vline(canvas, x + w * 0.4f, y + h * 0.16f, h * 0.68f, line, t.inkA(0.7f * bright));
                break;
            }
            case Focus::clamp: {
                const float cx = x + std::clamp(m.effective(ParamId::clampPos), 0.12f, 0.92f) * w;
                canvas.setColor(t.inkA(0.14f * bright));
                canvas.roundedRectangle(x, y + px(2.0f), w, h - px(4.0f), px(3.0f));
                vline(canvas, cx, y + px(2.0f), h - px(4.0f), line * 1.3f, withAlpha(t.accent, 0.9f * bright));
                break;
            }
            case Focus::pickups: {
                const float split = x + kFrequency.unit(m.effective(ParamId::subPivot)) * w;
                canvas.setColor(withAlpha(t.accent, 0.16f * bright));
                canvas.rectangle(x, y + px(2.0f), std::max(0.0f, split - x), h - px(4.0f));
                vline(canvas, split, y + px(2.0f), h - px(4.0f), line, withAlpha(t.accent, 0.85f * bright));
                auto& d = minis_[i];
                constexpr int cnt = 36;
                d.setNumPoints(cnt);
                const auto pivot = m.effective(ParamId::subPivot);
                const auto tilt = m.effective(ParamId::tilt);
                for (int k = 0; k < cnt; ++k) {
                    const float hz = kFrequency.value(static_cast<float>(k) / (cnt - 1));
                    d[k] = 0.5f - toneGainDb(hz, pivot, tilt, m.sampleRate()) / 16.0f;
                }
                canvas.setColor(t.inkA(0.75f * bright));
                canvas.graphLine(d, x, y, w, h, line);
                break;
            }
            case Focus::output: {
                const auto& v = m.visuals();
                const float lvl = std::clamp((std::max(v.peakDbLeft, v.peakDbRight) + 60.0f) / 60.0f, 0.0f, 1.0f);
                const float ceilU = std::clamp((m.effective(ParamId::ceiling) + 60.0f) / 60.0f, 0.0f, 1.0f);
                canvas.setColor(t.inkA(0.12f * bright));
                canvas.roundedRectangle(x, y + h * 0.38f, w, px(6.0f), px(3.0f));
                canvas.setColor(withAlpha(t.accent, 0.92f * bright));
                canvas.roundedRectangle(x, y + h * 0.38f, w * lvl, px(6.0f), px(3.0f));
                vline(canvas, x + w * ceilU, y + h * 0.2f, h * 0.6f, line, t.inkA(0.8f * bright));
                break;
            }
            default:
                break;
            }
        }
    }

    void drawStations(visage::Canvas& canvas) {
        const auto& t = context_.theme;
        const float y = px(kStationLine);
        hline(canvas, px(kMarginX), y, px(kStageW), 1.0f, t.inkA(0.08f));
        const float colW = px(kStageW / static_cast<float>(kStations.size()));
        for (std::size_t i = 0; i < kStations.size(); ++i) {
            const auto st = kStations[i];
            const bool on = context_.focus == st.focus;
            const float glow = glow_[i].value;
            const float x = px(kMarginX) + static_cast<float>(i) * colW;
            const float cx = x + colW * 0.5f;
            if (on || glow > 0.01f) {
                canvas.setColor(on ? withAlpha(t.accent, 0.08f) : t.inkA(0.04f * glow));
                canvas.roundedRectangle(x + px(4.0f), px(kMiniY - 4.0f), colW - px(8.0f),
                                        px(kStationLine + kStationH - kMiniY), px(6.0f));
            }
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(cx - colW * 0.35f, y - px(1.0f), colW * 0.7f, px(2.0f));
            }
            caps(canvas, context_, st.name, x, y + px(7.0f), px(12.0f), on ? 1.0f : lerp(0.58f, 0.90f, glow), 9.6f,
                 visage::Font::kCenter, colW, on ? t.accent : t.ink);
            text(canvas, context_, stationValue(context_, st.focus), x, y + px(21.0f), colW, px(15.0f), 10.6f,
                 on ? 0.85f : lerp(0.50f, 0.72f, glow), Weight::medium, visage::Font::kCenter);
        }
    }

    hba::kit::TokenRow* surfaceRow_ = nullptr;
    hba::kit::SourceStrip* sources_ = nullptr;
    Graph* field_ = nullptr;
    std::array<TextButton*, 4> orbitBtns_{};
    TextButton* strikeBtn_ = nullptr;
    TextButton* dampBtn_ = nullptr;
    TextButton* freezeBtn_ = nullptr;
    std::array<TextButton*, kStationCount> touchTabs_{};
    std::vector<Hotspot*> stations_;
    std::array<Smooth, kStationCount> glow_{};
    std::array<visage::GraphData, kStationCount> minis_{};
    int hover_ = -1;
    float syncedKey_ = -1.0f;
    float drawnKey_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace wk::ui
