// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "panels.h"
#include "pictures.h"

#include <hba/kit/graph.h>
#include <hba/kit/hotspot.h>
#include <hba/kit/mod.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace st::ui {

namespace {

using hba::kit::Graph;
using hba::kit::Hotspot;

constexpr float kMarginX = 60.0f;
constexpr float kStageW = 1160.0f;
constexpr float kHeroY = 46.0f, kHeroH = 288.0f;
constexpr float kKnobsW = 716.0f;
constexpr float kSoundX = kMarginX + kKnobsW + 20.0f;
constexpr float kSoundW = kMarginX + kStageW - kSoundX;
constexpr float kStationLine = 348.0f, kStationH = 55.0f;

struct Station {
    const char* name;
    Focus focus;
};
constexpr std::array<Station, kStationCount> kStations{
    {{"Knobs", Focus::knobs}, {"Sound", Focus::sound}, {"Track", Focus::track}}};

std::string stationValue(Context& ctx, Focus f) {
    auto& m = ctx.model;
    switch (f) {
    case Focus::knobs: {
        const auto routed = m.restParams();
        int moved = 0;
        for (int k = 0; k < kKnobCount; ++k)
            moved += std::abs(routed[knobParam(k)] - 0.5f) > 0.005f ? 1 : 0;
        return moved == 0 ? "The scene's own settings" : std::to_string(moved) + " of 8 moved";
    }
    case Focus::sound:
        return "Sens  " + m.format(ParamId::sens, m.get(ParamId::sens));
    case Focus::track:
        return std::string(kRoles[static_cast<std::size_t>(std::clamp(m.trackRole(), 0, 4))]) +
               (m.visuals().connected ? "  \xc2\xb7  On screen" : "  \xc2\xb7  Screen closed");
    default:
        return {};
    }
}

class Stage final : public Panel {
  public:
    explicit Stage(Context& ctx) : Panel(ctx) {
        setName("Stage");
        knobs_ = &add<Graph>(ctx);
        knobsGraph(ctx, *knobs_);
        sound_ = &add<Graph>(ctx);
        soundGraph(ctx, *sound_);
        std::vector<int> list;
        for (int m = 0; m < kModCount; ++m)
            list.push_back(static_cast<int>(modulatorSource(m)));
        for (const auto s : kHeardSources)
            list.push_back(static_cast<int>(s));
        for (const auto s : {ModSource::key, ModSource::velocity, ModSource::bend, ModSource::wheel, ModSource::slide,
                             ModSource::pressure})
            list.push_back(static_cast<int>(s));
        list.push_back(hba::kit::kNoSource);
        sources_ = &add<hba::kit::SourceStrip>(ctx, std::move(list));
        for (const auto& st : kStations) {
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

    void resized() override {
        sources_->setBounds(px(kMarginX), px(10.0f), px(kStageW), px(26.0f));
        knobs_->setBounds(px(kMarginX), px(kHeroY + 6.0f), px(kKnobsW), px(kHeroH - 6.0f));
        sound_->setBounds(px(kSoundX), px(kHeroY + 6.0f), px(kSoundW), px(kHeroH - 6.0f));
        const float w = px(kStageW / static_cast<float>(kStationCount));
        for (std::size_t i = 0; i < stations_.size(); ++i)
            stations_[i]->setBounds(px(kMarginX) + w * static_cast<float>(i), px(kStationLine), w, px(kStationH));
    }

    void tick() override {
        const float k = drawKey();
        if (k != syncedKey_) {
            syncedKey_ = k;
            for (auto* s : stations_)
                s->sync();
        }
        bool moving = false;
        for (std::size_t i = 0; i < glow_.size(); ++i) {
            glow_[i].target = static_cast<int>(i) == hover_ ? 1.0f : 0.0f;
            moving = glow_[i].step(context_.dt, 0.06f) || moving;
        }
        if (moving || k != drawnKey_)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        drawnKey_ = drawKey();
        const auto& t = context_.theme;
        for (const auto& [x, w] : {std::pair{kMarginX, kKnobsW}, std::pair{kSoundX, kSoundW}}) {
            canvas.setColor(visage::Brush::vertical(visage::Color(t.inkA(0.035f)), visage::Color(t.inkA(0.012f))));
            canvas.roundedRectangle(px(x), px(kHeroY), px(w), px(kHeroH), px(6.0f));
            canvas.setColor(t.inkA(0.07f));
            canvas.roundedRectangleBorder(px(x), px(kHeroY), px(w), px(kHeroH), px(6.0f), 1.0f);
        }
        const float y = px(kStationLine), w = px(kStageW / static_cast<float>(kStationCount));
        hline(canvas, px(kMarginX), y, px(kStageW), 1.0f, t.inkA(0.08f));
        for (std::size_t i = 0; i < kStations.size(); ++i) {
            const bool on = context_.focus == kStations[i].focus;
            const float glow = glow_[i].value, x = px(kMarginX) + w * static_cast<float>(i);
            if (on || glow > 0.0f) {
                canvas.setColor(on ? t.accentA(0.085f) : t.inkA(0.04f * glow));
                canvas.roundedRectangle(x + px(4.0f), y + px(4.0f), w - px(8.0f), px(48.0f), px(6.0f));
            }
            if (on) {
                canvas.setColor(t.accent);
                canvas.rectangle(x + w * 0.15f, y, w * 0.7f, px(2.0f));
            }
            text(canvas, context_, kStations[i].name, x, y + px(10.0f), w, px(17.0f), 13.0f,
                 on ? 0.98f : lerp(0.68f, 0.90f, glow), on ? Weight::semibold : Weight::medium, visage::Font::kCenter,
                 on ? t.accent : t.ink);
            text(canvas, context_, stationValue(context_, kStations[i].focus), x, y + px(29.0f), w, px(15.0f), 10.8f,
                 on ? 0.78f : 0.62f, Weight::regular, visage::Font::kCenter);
        }
    }

    void mouseMove(const visage::MouseEvent& e) override { hover(stationAt(e.position.x, e.position.y)); }
    void mouseExit(const visage::MouseEvent&) override { hover(-1); }
    void mouseDown(const visage::MouseEvent& e) override {
        const int station = stationAt(e.position.x, e.position.y);
        if (e.isLeftButton() && station >= 0)
            context_.openStation(kStations[static_cast<std::size_t>(station)].focus);
    }

  private:
    void hover(int station) {
        if (station == hover_)
            return;
        hover_ = station;
        setCursorStyle(station >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
        redraw();
    }

    int stationAt(float x, float y) const {
        if (y < px(kStationLine) || y > px(kStationLine + kStationH))
            return -1;
        const int i =
            static_cast<int>(std::floor((x - px(kMarginX)) / px(kStageW / static_cast<float>(kStationCount))));
        return i >= 0 && i < kStationCount ? i : -1;
    }

    float drawKey() {
        auto& m = context_.model;
        Key k;
        k(static_cast<double>(context_.focus))(m.trackRole())(m.visuals().connected ? 1 : 0)(m.get(ParamId::sens));
        for (int i = 0; i < kKnobCount; ++i)
            k(m.restParams()[knobParam(i)]);
        return k.asFloat();
    }

    Graph* knobs_ = nullptr;
    Graph* sound_ = nullptr;
    hba::kit::SourceStrip* sources_ = nullptr;
    std::vector<Hotspot*> stations_;
    std::array<Smooth, kStationCount> glow_{};
    int hover_ = -1;
    float syncedKey_ = -1.0f, drawnKey_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeStage(Context& context) { return std::make_unique<Stage>(context); }

} // namespace st::ui
