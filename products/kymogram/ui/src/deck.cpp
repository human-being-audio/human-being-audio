// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Kymogram's deck: eight stations, the six modulators,
// the matrix, the responses and the library. Every picture is drawn from the laws the engine plays.
#include "drawn.h"
#include "engine_pictures.h"
#include "panels.h"
#include "seam.h"

#include "vn/space_law.h"

#include <hba/kit/controls.h>
#include <hba/kit/deck.h>
#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/mod.h>
#include <hba/kit/motion.h>
#include <hba/kit/page.h>
#include <hba/kit/pads.h>
#include <hba/kit/voicing.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace vn::ui {

namespace {

using hba::kit::Axis;
using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::Trace;
using hba::ui::colour::lerpArgb;
using hba::ui::colour::withAlpha;
using Look = hba::kit::Trace::Look;
using Page = hba::kit::PageOf<Context>;

constexpr float kLowHz = 20.0f;
constexpr float kHighHz = 20000.0f;
inline const Axis kFreqAxis{kLowHz, kHighHz, true};

std::string choiceText(const Context& ctx, ParamId id) { return hba::kit::choiceName(ctx, static_cast<int>(id)); }

float playedOrRest(Context& ctx, ParamId id, bool played) {
    return played ? ctx.model.played(static_cast<int>(id)) : ctx.model.restParams()[id];
}

// The slice the deck's Slice-mode pictures show: the one the stage shows.
int shownSlice(Context& ctx) {
    const SampleData* s = ctx.model.sourceData(choiceOf(ctx, ParamId::source));
    return ctx.sliceInView(s != nullptr ? s->sliceCount : 1);
}

// ============================================================================
// The loop seam: the window's end running into its start as a voice plays it (the crossfade included), with
// each end trimmed sample by sample.
// ============================================================================
class SeamView final : public visage::Frame, public Live {
  public:
    explicit SeamView(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~SeamView() override {
        endTrim();
        ctx_.leaveTip(*this);
        std::erase(ctx_.live, static_cast<Live*>(this));
    }

    void tick() override {
        if (!isDrawing())
            return;
        Key k;
        k.add(ctx_.model.wiredKey());
        for (ParamId id :
             {ParamId::source, ParamId::engine, ParamId::playMode, ParamId::start, ParamId::loopLength,
              ParamId::loopXfade, ParamId::direction, ParamId::freeze, ParamId::zeroLock, ParamId::scanMode})
            k.add(ctx_.model.get(id));
        k.add(static_cast<float>(ctx_.model.visuals().userGeneration + 7u * static_cast<unsigned>(shownSlice(ctx_))));
        k.add(static_cast<float>(hover_));
        const float now = k.asFloat();
        if (now != drawnKey_ || ctx_.model.sounding()) {
            drawnKey_ = now;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& t = ctx_.theme;
        const float w = width(), h = height();
        canvas.setColor(0xff08090du);
        canvas.roundedRectangle(0.0f, 0.0f, w, h, ctx_.px(4.0f));
        const Params p = ctx_.model.playedParams();
        const SampleData* s = ctx_.model.sourceData(p.choice(ParamId::source));
        const float top = ctx_.px(22.0f), bottom = h - ctx_.px(16.0f);
        const float mid = 0.5f * (top + bottom), amp = 0.46f * (bottom - top);
        hline(canvas, 0.0f, mid, w, ctx_.px(1.0f), t.inkA(0.07f));
        if (s == nullptr) {
            caps(canvas, ctx_, "No sample loaded", 0.0f, mid - ctx_.px(6.0f), ctx_.px(12.0f), 0.5f, 9.0f,
                 visage::Font::kCenter, w);
            return;
        }
        if (scansFrames(s, p)) {
            drawFrame(canvas, *s, p, top, bottom);
            return;
        }

        const auto dir = static_cast<Direction>(p.choice(ParamId::direction));
        const seam::Stream st = seam::stream(*s, p, shownSlice(ctx_));
        const int total = static_cast<int>(st.played.size());
        if (total < 2)
            return;

        // The crossfade's span, either side of the jump as played.
        const float perSample = w / static_cast<float>(total);
        const float cx = 0.5f * w;
        if (st.fadeSamples > 0.5) {
            const float fw = static_cast<float>(st.fadeSamples) * perSample;
            canvas.setColor(withAlpha(sapphireLight(), 0.07f));
            canvas.rectangle(cx - fw, top, fw, bottom - top);
        }
        // What fades out (the source past the end) and in (the window's start), faint.
        drawColumns(canvas, st.fadingOut, top, mid, amp, perSample, t.inkA(0.22f));
        drawColumns(canvas, st.fadingIn, top, mid, amp, perSample, withAlpha(vfdLight(), 0.32f));
        drawColumns(canvas, st.played, top, mid, amp, perSample, withAlpha(sapphireLight(), 0.92f));

        vline(canvas, cx, top - ctx_.px(4.0f), bottom - top + ctx_.px(8.0f), ctx_.px(1.4f),
              withAlpha(0xffffffffu, 0.65f));
        const unsigned endInk = hover_ == kEnd || trim_ == kEnd ? sapphireLight() : t.inkA(0.55f);
        const unsigned startInk = hover_ == kStart || trim_ == kStart ? sapphireLight() : t.inkA(0.55f);
        caps(canvas, ctx_, dir == Direction::reverse ? "Trim start" : "Trim end", ctx_.px(8.0f), ctx_.px(6.0f),
             ctx_.px(11.0f), 1.0f, 8.0f, visage::Font::kLeft, 0.0f, endInk);
        caps(canvas, ctx_, dir == Direction::reverse ? "Trim end" : "Trim start", w - ctx_.px(160.0f), ctx_.px(6.0f),
             ctx_.px(11.0f), 1.0f, 8.0f, visage::Font::kRight, ctx_.px(152.0f), startInk);
        char buf[96];
        const double ms = 1000.0 * st.shown / std::max(1.0, s->rate);
        const double fadeMs = 1000.0 * st.fadeSamples / std::max(1.0, s->rate);
        std::snprintf(buf, sizeof buf, "%s  \xc2\xb7  \xc2\xb1%.1f ms  \xc2\xb7  fade %.1f ms", seamName(dir), ms,
                      fadeMs);
        caps(canvas, ctx_, buf, 0.0f, ctx_.px(6.0f), ctx_.px(11.0f), 0.55f, 8.0f, visage::Font::kCenter, w);
    }

    void mouseMove(const visage::MouseEvent& e) override {
        hover_ = e.position.x < 0.5f * width() ? kEnd : kStart;
        ctx_.hoverTip(*this, static_cast<int>(hover_ == kEnd ? ParamId::loopLength : ParamId::start),
                      "The loop's seam as it plays: drag either side to trim that end sample by sample (Shift for "
                      "finer). Wheel sets Classic crossfade.");
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = kNone;
        ctx_.leaveTip(*this);
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (trim_ != kNone)
            return;
        ctx_.hideTip();
        const int side = e.position.x < 0.5f * width() ? kEnd : kStart;
        const ParamId id = side == kEnd ? ParamId::loopLength : ParamId::start;
        if (e.isRightButton()) {
            hba::kit::showControlMenu(ctx_, *this, static_cast<int>(id), e.position);
            return;
        }
        if (!e.isLeftButton())
            return;
        if (e.repeat_click_count >= 2) {
            ctx_.model.begin(id);
            ctx_.model.set(id, spec(id).def);
            ctx_.model.end(id);
            return;
        }
        const Params rest = ctx_.model.restParams();
        const SampleData* s = ctx_.model.sourceData(rest.choice(ParamId::source));
        if (s == nullptr)
            return;
        const auto mode = static_cast<PlayMode>(rest.choice(ParamId::playMode));
        region_ = loop::region(*s, mode, shownSlice(ctx_));
        a0_ = loop::startOf(region_, static_cast<double>(rest[ParamId::start]));
        b0_ = std::min(region_.b, a0_ + loop::width(*s, region_, static_cast<double>(rest[ParamId::loopLength]),
                                                    rest.on(ParamId::freeze)));
        if (scansFrames(s, rest)) {
            frameStart0_ = rest[ParamId::start];
            trim_ = kFrame;
            ctx_.model.begin(ParamId::start);
        } else {
            const auto dir = static_cast<Direction>(rest.choice(ParamId::direction));
            perPx_ = seam::shown(seamOf(*s, rest, shownSlice(ctx_)), dir) * 2.0 / std::max(1.0f, width());
            // In Reverse the seam runs from the window's start back into its end: the sides swap.
            trim_ = dir == Direction::reverse ? (side == kEnd ? kStart : kEnd) : side;
            if (trim_ == kEnd)
                ctx_.model.begin(ParamId::loopLength);
            else
                ctx_.model.beginPair(ParamId::start, ParamId::loopLength);
        }
        press_ = e.position;
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (trim_ == kNone)
            return;
        const double fine = e.isShiftDown() ? 0.1 : 1.0;
        const double dx = static_cast<double>(e.position.x - press_.x);
        if (trim_ == kFrame) {
            store(ParamId::start, static_cast<double>(frameStart0_) + fine * dx / static_cast<double>(width()));
            return;
        }
        const double span = std::max(region_.b - region_.a, loop::kMinLoop);
        const double delta = dx * perPx_ * fine;
        if (trim_ == kEnd) {
            const double b = std::clamp(b0_ + delta, a0_ + loop::kMinLoop, region_.b);
            store(ParamId::loopLength, (b - a0_) / span);
        } else {
            const double a = std::clamp(a0_ + delta, region_.a, b0_ - loop::kMinLoop);
            const double travel = std::max(1.0e-9, span - loop::kMinLoop);
            store(ParamId::start, (a - region_.a) / travel);
            store(ParamId::loopLength, (b0_ - a) / span);
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (e.isLeftButton() || e.isCancelled()) // a cancelled release has no button
            endTrim();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        if (trim_ != kNone || usesEngine(ctx_))
            return true;
        const float turn = hba::kit::WheelSteps::notches(e);
        if (turn == 0.0f)
            return false;
        const float step = turn * (e.isShiftDown() ? 0.01f : 0.05f);
        ctx_.model.beginNudge(ParamId::loopXfade);
        ctx_.model.set(ParamId::loopXfade, std::clamp(ctx_.model.get(ParamId::loopXfade) + step, 0.0f, 1.0f));
        ctx_.model.end(ParamId::loopXfade);
        return true;
    }

  private:
    enum Side { kNone = -1, kEnd = 0, kStart = 1, kFrame = 2 };

    void store(ParamId id, double unit) {
        ctx_.model.set(id, ctx_.model.throughRoutes(id, std::clamp(unit, 0.0, 1.0)));
    }

    void drawColumns(visage::Canvas& canvas, const std::vector<float>& v, float top, float mid, float amp,
                     float perSample, unsigned argb) const {
        const int n = static_cast<int>(v.size());
        canvas.setColor(argb);
        if (perSample >= 1.5f) { // fewer samples than pixels: the line through them
            for (int i = 1; i < n; ++i) {
                const float y0 = v[static_cast<std::size_t>(i - 1)], y1 = v[static_cast<std::size_t>(i)];
                if (std::isnan(y0) || std::isnan(y1))
                    continue;
                canvas.segment(perSample * (static_cast<float>(i) - 0.5f), mid - std::clamp(y0, -1.0f, 1.0f) * amp,
                               perSample * (static_cast<float>(i) + 0.5f), mid - std::clamp(y1, -1.0f, 1.0f) * amp,
                               ctx_.px(1.3f), true);
            }
            return;
        }
        const int cols = std::max(1, static_cast<int>(width()));
        for (int c = 0; c < cols; ++c) { // more samples than pixels: each column's reach
            const int i0 = c * n / cols, i1 = std::max(i0 + 1, (c + 1) * n / cols);
            float lo = 2.0f, hi = -2.0f;
            for (int i = i0; i < i1 && i < n; ++i) {
                const float y = v[static_cast<std::size_t>(i)];
                if (std::isnan(y))
                    continue;
                lo = std::min(lo, y);
                hi = std::max(hi, y);
            }
            if (hi < lo)
                continue;
            const float y0 = mid - std::clamp(hi, -1.0f, 1.0f) * amp;
            const float y1 = mid - std::clamp(lo, -1.0f, 1.0f) * amp;
            canvas.rectangle(static_cast<float>(c), std::min(y0, top + 9999.0f), 1.0f,
                             std::max(ctx_.px(1.0f), y1 - y0));
        }
    }

    // A scan table plays one frame as its cycle: shown twice, so its own seam shows too.
    void drawFrame(visage::Canvas& canvas, const SampleData& s, const Params& p, float top, float bottom) {
        const auto& d = s.mips[0];
        if (d.size() < static_cast<std::size_t>(kScanFrames * kScanFrameLength))
            return;
        const float pos = std::clamp(p[ParamId::start], 0.0f, 1.0f) * static_cast<float>(kScanFrames - 1);
        const float frame = p.choice(ParamId::scanMode) == 1 ? std::round(pos) : pos;
        const int f0 = static_cast<int>(frame), f1 = std::min(f0 + 1, kScanFrames - 1);
        const float xf = frame - static_cast<float>(f0);
        const float mid = 0.5f * (top + bottom), amp = 0.46f * (bottom - top);
        const int pts = std::max(64, static_cast<int>(width()));
        canvas.setColor(withAlpha(sapphireLight(), 0.92f));
        float px = 0.0f, py = 0.0f;
        for (int i = 0; i < pts; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(pts - 1);
            const auto idx = static_cast<std::size_t>(static_cast<int>(2.0f * u * kScanFrameLength) % kScanFrameLength);
            const float y0 = d[static_cast<std::size_t>(f0 * kScanFrameLength) + idx];
            const float y1 = d[static_cast<std::size_t>(f1 * kScanFrameLength) + idx];
            const float y = mid - std::clamp(y0 + (y1 - y0) * xf, -1.0f, 1.0f) * amp;
            const float x = u * width();
            if (i > 0)
                canvas.segment(px, py, x, y, ctx_.px(1.6f), true);
            px = x;
            py = y;
        }
        vline(canvas, 0.5f * width(), top, bottom - top, ctx_.px(1.0f), ctx_.theme.inkA(0.25f));
        char buf[64];
        std::snprintf(buf, sizeof buf, "Frame %.1f of %d  \xc2\xb7  two cycles", static_cast<double>(frame) + 1.0,
                      kScanFrames);
        caps(canvas, ctx_, buf, 0.0f, ctx_.px(6.0f), ctx_.px(11.0f), 0.55f, 8.0f, visage::Font::kCenter, width());
    }

    static const char* seamName(Direction dir) {
        switch (dir) {
        case Direction::pingPong:
            return "Turn";
        case Direction::oneShot:
            return "End";
        case Direction::reverse:
            return "Seam, backwards";
        case Direction::step:
            return "Seam, then a quarter on";
        default:
            return "Seam";
        }
    }

    void endTrim() {
        if (trim_ == kNone)
            return;
        if (trim_ == kFrame)
            ctx_.model.end(ParamId::start);
        else if (trim_ == kEnd)
            ctx_.model.end(ParamId::loopLength);
        else
            ctx_.model.endPair(ParamId::start, ParamId::loopLength);
        trim_ = kNone;
    }

    Context& ctx_;
    int hover_ = kNone, trim_ = kNone;
    loop::Window region_{};
    double a0_ = 0.0, b0_ = 0.0, perPx_ = 1.0;
    float frameStart0_ = 0.0f;
    visage::Point press_{};
    float drawnKey_ = -1.0f;
};

// ============================================================================
// 1. SOURCE: what plays and how its window loops.
// ============================================================================
// Consolidated clips can have long timestamped names. Measure only on a change and keep the
// full name available to a screen reader even when the visible title has to be shortened.
class SourcePage final : public Page {
  public:
    explicit SourcePage(Context& ctx)
        : PageOf(ctx, "SOURCE  \xc2\xb7  LOOP", [this] { return title(); }), sourceContext_(ctx) {}

    std::string groupTitle() const override {
        const auto* source = sourceContext_.model.sourceData(choiceOf(sourceContext_, ParamId::source));
        return source && source->user ? source->name : choiceText(sourceContext_, ParamId::source);
    }

  private:
    std::string title() {
        const auto name = groupTitle();
        if (name != name_ || sourceContext_.scale != scale_ || sourceContext_.displayScale() != displayScale_) {
            name_ = name;
            scale_ = sourceContext_.scale;
            displayScale_ = sourceContext_.displayScale();
            fitted_ = hba::kit::fitText(sourceContext_, name_, sourceContext_.px(hba::kit::kLeftW + 20.0f), 31.0f,
                                        Weight::semibold);
        }
        return fitted_;
    }
    Context& sourceContext_;
    float scale_{}, displayScale_{};
    std::string name_, fitted_;
};

std::unique_ptr<Page> sourcePage(Context& ctx) {
    auto page = std::make_unique<SourcePage>(ctx);
    Page& p = *page;
    p.setRole("What plays, and the window it loops.");
    p.chooser(ParamId::source, "SOURCE");
    p.tokens(ParamId::playMode, "PLAY MODE", 10.5f, 11.0f);
    p.tokens(ParamId::direction, "DIRECTION", 10.5f, 10.0f);
    p.toggle(ParamId::freeze, "Freeze the window");

    auto& seam = p.own<SeamView>(ctx);
    p.place(seam, kCentreX, kPlotTop, kCentreW, 206.0f);
    auto& zero = p.own<hba::kit::Toggle>(ctx, ParamId::zeroLock, "Zero lock");
    p.place(zero, kCentreX, 232.0f, 150.0f, 20.0f);
    // Wavescan on a scan table plays whole single-cycle frames: Start picks the frame, and there is no window.
    const auto scanning = [&ctx] { return scansFrames(ctx); };
    auto& scan = p.own<hba::kit::TokenRow>(ctx, ParamId::scanMode, 10.5f, 11.0f, 22.0f);
    scan.setRelevant(scanning);
    p.place(scan, kCentreX + 236.0f, 230.0f, 200.0f, 24.0f);
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "SCAN", p.px(kCentreX + 150.0f), p.px(236.0f), p.px(11.0f), 0.45f, 8.0f, visage::Font::kRight,
             p.px(76.0f));
    };

    p.valueAt(ParamId::start, "START", 0, 0);
    p.valueAt(ParamId::loopLength, "LOOP LENGTH", 1, 0).setRelevant([scanning] { return !scanning(); });
    p.valueAt(ParamId::loopXfade, "CROSSFADE", 0, 1).setRelevant([scanning, &ctx] {
        return !scanning() && !usesEngine(ctx);
    });
    p.valueAt(ParamId::tune, "TUNE", 1, 1);
    p.valueAt(ParamId::startRnd, "START RANDOM", 0, 2);
    p.valueAt(ParamId::velToStart, "VEL \xe2\x86\x92 START", 1, 2);
    return page;
}

// ============================================================================
// 2. TIME: the window played as tape, stretched, or by its hits, and how fast.
// ============================================================================
// The time map: output time across (to four times the window's length), the window's source up. Varispeed is the
// time head alone; Stretch and Beats lay grains along it, each reading at the key's pitch (drawn at the root key).
struct TimeMap {
    static constexpr double kAcross = 4.0; // the plot spans four times the window: Speed 0.25 reaches its corner
    // Past this many, grains are under a pixel apart: the rest of the head is drawn as one band.
    std::array<stretch::PlannedGrain, 2048> grains{};
    int count = 0;
    double window = 1.0, speed = 1.0, fit = 1.0;
    TimeMode mode = TimeMode::varispeed;
    bool independent = false;
    bool loaded = true, acts = true, reverse = false, frozen = false;
    std::vector<double> onsets;
};

// Everything the map draws, from the window and Time as set (`played`: as modulation plays them).
void mapTime(Context& ctx, const Params& prm, TimeMap& m) {
    m.count = 0;
    m.onsets.clear();
    const SampleData* s = ctx.model.sourceData(prm.choice(ParamId::source));
    const auto mode = static_cast<PlayMode>(prm.choice(ParamId::playMode));
    m.loaded = s != nullptr;
    m.acts = s != nullptr && stretch::timeActs(mode);
    if (!m.acts)
        return;
    const int slice = mode == PlayMode::slice ? ctx.sliceInView(s->sliceCount) : 0;
    const loop::Window w = windowSamples(*s, prm, slice);
    m.window = std::max(1.0e-3, (w.b - w.a) / s->rate);
    const auto dir = static_cast<Direction>(prm.choice(ParamId::direction));
    m.reverse = dir == Direction::reverse;
    m.mode = stretch::timeOf(mode, static_cast<TimeMode>(prm.choice(ParamId::timeMode)));
    m.independent = stretch::usesEngine(prm);
    if (m.independent)
        m.mode = TimeMode::varispeed;
    m.frozen = prm.on(ParamId::freeze) && (m.independent || m.mode != TimeMode::varispeed);
    m.fit = stretch::fitSpeed(s->seconds(), prm.choice(ParamId::timeFit), static_cast<double>(ctx.model.visuals().bpm));
    m.speed = m.frozen ? 0.0 : stretch::playSpeed(static_cast<double>(prm[ParamId::timeSpeed]), m.fit);
    if (m.independent)
        return;
    const auto laid = stretch::grainMode(m.mode, dir, m.speed);
    for (int i = 0; i < s->onsetCount; ++i) {
        const double at = static_cast<double>(s->onsets[static_cast<std::size_t>(i)]);
        if (at > w.a && at < w.b)
            m.onsets.push_back((at - w.a) / s->rate);
    }
    const bool once =
        dir == Direction::oneShot ||
        (mode == PlayMode::slice && prm.choice(ParamId::sliceTrigger) == static_cast<int>(SliceTrigger::oneShot));
    m.count = stretch::plan(laid, TimeMap::kAcross * m.window, m.window, m.speed,
                            0.001 * static_cast<double>(prm[ParamId::timeGrain]),
                            static_cast<double>(prm[ParamId::timeSmooth]), once, m.onsets, m.grains);
}

std::unique_ptr<Page> timePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "TIME", [&ctx] { return timeSummary(ctx); });
    Page& p = *page;
    p.setRole("Set the playback speed or fit the source to the beat.");
    const auto acting = [&ctx] { return timeActs(ctx); };
    p.tokens(ParamId::timeMode, "CLASSIC MODE", 10.5f, 11.0f).setRelevant([&ctx] {
        return !usesEngine(ctx) && timeActs(ctx);
    });
    p.chooser(ParamId::timeFit, "FIT TO THE TEMPO").setRelevant(acting);
    p.tokens(ParamId::sliceTrigger, "SLICE KEYS", 10.5f, 11.0f).setRelevant([&ctx] {
        return static_cast<PlayMode>(choiceOf(ctx, ParamId::playMode)) == PlayMode::slice;
    });
    p.toggle(ParamId::sliceChoke, "Choke the slice before").setRelevant([&ctx] {
        return static_cast<PlayMode>(choiceOf(ctx, ParamId::playMode)) == PlayMode::slice;
    });

    const auto grained = [&ctx] { return classicGrains(ctx); };
    const auto once = [&ctx] {
        return static_cast<Direction>(choiceOf(ctx, ParamId::direction)) == Direction::oneShot ||
               (static_cast<PlayMode>(choiceOf(ctx, ParamId::playMode)) == PlayMode::slice &&
                choiceOf(ctx, ParamId::sliceTrigger) == static_cast<int>(SliceTrigger::oneShot));
    };

    auto& g = p.display(kCentreX, kPlotTop, kCentreW, kPlotH);
    g.setInsets(34.0f, 22.0f, 8.0f, 18.0f);
    auto rest = std::make_shared<TimeMap>();
    {
        // Speed is the head's slope: the handle sits where it leaves the plot and turns it about the origin.
        Graph::Handle h;
        h.name = "Speed";
        h.x = static_cast<int>(ParamId::timeSpeed);
        h.place = [&ctx, rest](bool played) {
            mapTime(ctx, played ? ctx.model.playedParams() : ctx.model.restParams(), *rest);
            const double slope = std::max(1.0e-6, rest->speed) * TimeMap::kAcross;
            const visage::Point up = slope >= 1.0 ? visage::Point{static_cast<float>(1.0 / slope), 1.0f}
                                                  : visage::Point{1.0f, static_cast<float>(slope)};
            return rest->reverse ? visage::Point{up.x, 1.0f - up.y} : up;
        };
        h.pick = [&ctx, rest](visage::Point u) {
            const float y = rest->reverse ? 1.0f - u.y : u.y;
            const double slope = static_cast<double>(std::max(0.0f, y)) / std::max(1.0e-3, static_cast<double>(u.x));
            const double speed = slope / TimeMap::kAcross / std::max(1.0e-6, rest->fit);
            ctx.model.set(ParamId::timeSpeed, ctx.model.throughRoutes(ParamId::timeSpeed, std::clamp(speed, 0.0, 4.0)));
        };
        // Freeze holds the grains of Stretch and Beats still; under Varispeed it holds a short loop Speed still plays.
        h.shown = [&ctx, acting] {
            return acting() && !(flagOf(ctx, ParamId::freeze) &&
                                 (usesEngine(ctx) ||
                                  static_cast<TimeMode>(choiceOf(ctx, ParamId::timeMode)) != TimeMode::varispeed));
        };
        g.addHandle(std::move(h));
    }
    g.describe = [](visage::Point u) {
        char buf[128];
        std::snprintf(buf, sizeof buf,
                      "%.2f\xc3\x97 the window's length out  \xc2\xb7  %.0f%% through the window  \xc2\xb7  drag the "
                      "handle to set Speed",
                      static_cast<double>(u.x) * TimeMap::kAcross, 100.0 * static_cast<double>(u.y));
        return std::string(buf);
    };
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        for (ParamId id : {ParamId::source, ParamId::engine, ParamId::playMode, ParamId::start, ParamId::loopLength,
                           ParamId::direction, ParamId::freeze, ParamId::zeroLock, ParamId::timeMode,
                           ParamId::timeGrain, ParamId::timeSmooth, ParamId::timeFit, ParamId::sliceTrigger})
            k.add(ctx.model.get(id));
        k.add(ctx.model.visuals().bpm);
        k.add(static_cast<float>(ctx.model.visuals().userGeneration));
        k.add(static_cast<float>(ctx.model.visuals().leadSlice));
        return k.asFloat();
    };
    g.animate = [&ctx] { return ctx.model.sounding(); };
    auto map = std::make_shared<TimeMap>();
    g.onPaint = [&ctx, map](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        mapTime(ctx, ctx.model.playedParams(), *map);
        const auto& m = *map;
        const float x0 = graph.plotX(), y0 = graph.plotY(), pw = graph.plotW(), ph = graph.plotH();
        const double across = TimeMap::kAcross * m.window;
        const auto X = [&](double sec) { return x0 + static_cast<float>(std::clamp(sec / across, 0.0, 1.0)) * pw; };
        const auto Y = [&](double src) {
            const double u = std::clamp(src / m.window, 0.0, 1.0);
            return y0 + ph * static_cast<float>(m.reverse ? u : 1.0 - u);
        };
        // The grid: the window's length played once, twice, three and four times as long.
        for (int k = 1; k <= 4; ++k) {
            const float x = X(m.window * k);
            vline(canvas, x, y0, ph, graph.px(1.0f), t.inkA(k == 1 ? 0.16f : 0.07f));
            caps(canvas, ctx, std::to_string(k) + "\xc3\x97", x - graph.px(20.0f), y0 + ph + graph.px(3.0f),
                 graph.px(9.0f), 0.42f, 6.8f, visage::Font::kRight, graph.px(18.0f));
        }
        hline(canvas, x0, y0 + ph, pw, graph.px(1.0f), t.inkA(0.12f));
        if (!m.acts) {
            hba::kit::drawCaption(canvas, graph,
                                  m.loaded ? "WAVESCAN AND LOOP SYNTH PLAY AT THE KEY'S PITCH: TIME DOES NOT ACT"
                                           : "LOAD A SAMPLE TO PLAY IT IN TIME");
            return;
        }
        // The source's transients: where Beats starts its hits (Y takes the distance along the head).
        for (double at : m.onsets) {
            const float y = Y(m.reverse ? m.window - at : at);
            hline(canvas, x0, y, pw, graph.px(1.0f), t.inkA(m.mode == TimeMode::beats ? 0.10f : 0.04f));
            canvas.setColor(withAlpha(amberLight(), m.mode == TimeMode::beats ? 0.8f : 0.3f));
            canvas.rectangle(x0 - graph.px(6.0f), y - graph.px(0.5f), graph.px(5.0f), graph.px(1.5f));
        }
        caps(canvas, ctx, m.reverse ? "WINDOW \xe2\x86\x93" : "WINDOW \xe2\x86\x91", x0 + graph.px(6.0f),
             y0 + graph.px(2.0f), graph.px(9.0f), 0.42f, 6.8f, visage::Font::kLeft, graph.px(80.0f));
        // The time head: where the window is, second by second, at Speed.
        const double toTop = m.speed > 0.0 ? m.window / m.speed : 1.0e30;
        const double headEnd = std::min(across, toTop);
        const bool tape = !m.independent && m.mode == TimeMode::varispeed;
        canvas.setColor(withAlpha(tape ? sapphireLight() : t.ink, tape ? 0.95f : 0.30f));
        canvas.segment(X(0.0), Y(0.0), X(headEnd), Y(m.speed * headEnd), graph.px(tape ? 2.0f : 1.0f), true);
        // The grains, each reading at the key's pitch for its length along the head (Reverse reads back, as the head
        // does); a hit at full strength, a tail at its level.
        const auto grainInk = lerpArgb(sapphireLight(), t.ink, 0.35f);
        double drawnTo = 0.0;
        for (int i = 0; i < m.count; ++i) {
            const auto& gr = m.grains[static_cast<std::size_t>(i)];
            const double a = gr.outStart, b = gr.outStart + gr.outLength;
            drawnTo = std::max(drawnTo, b);
            const bool hit = gr.kind == stretch::PlannedGrain::Kind::hit;
            const float alpha = static_cast<float>(gr.level) * (hit ? 0.95f : 0.62f);
            if (alpha < 0.02f)
                continue;
            canvas.setColor(withAlpha(hit ? sapphireLight() : grainInk, alpha));
            canvas.segment(X(a), Y(gr.srcStart), X(b), Y(gr.srcStart + gr.outLength), graph.px(hit ? 2.2f : 1.5f),
                           true);
        }
        if (m.count == static_cast<int>(m.grains.size()) && drawnTo < headEnd) {
            canvas.setColor(withAlpha(grainInk, 0.5f));
            canvas.segment(X(drawnTo), Y(m.speed * drawnTo), X(headEnd), Y(m.speed * headEnd), graph.px(3.0f), true);
        }
        // While a note sounds: where its head reads now, and its grains.
        const auto& snap = ctx.model.visuals();
        const SampleData* s = ctx.model.sourceData(ctx.model.playedParams().choice(ParamId::source));
        if (snap.leadVoice >= 0 && s != nullptr) {
            const auto& v = snap.voices[static_cast<std::size_t>(snap.leadVoice)];
            const double len = sourceLength(*s);
            const double wa = static_cast<double>(v.windowStart) * len;
            const auto here = [&](float fraction) {
                const double src = (static_cast<double>(fraction) * len - wa) / s->rate;
                return Y(m.reverse ? m.window - src : src);
            };
            if (v.active && v.source == ctx.model.playedParams().choice(ParamId::source)) {
                const float hy = here(v.playhead);
                hline(canvas, x0, hy, pw, graph.px(1.0f), withAlpha(0xffffffffu, 0.22f));
                canvas.setColor(withAlpha(0xffffffffu, 0.9f));
                canvas.circle(x0 - graph.px(4.0f), hy - graph.px(4.0f), graph.px(8.0f));
                for (std::size_t gi = 0; gi < snap.grainAt.size(); ++gi) {
                    if (snap.grainAt[gi] < 0.0f)
                        continue;
                    canvas.setColor(
                        withAlpha(sapphireLight(), 0.25f + 0.75f * std::clamp(snap.grainLevel[gi], 0.0f, 1.0f)));
                    canvas.circle(x0 + pw - graph.px(9.0f), here(snap.grainAt[gi]) - graph.px(3.0f), graph.px(6.0f));
                }
            }
        }
        char cap[160];
        const double out = m.speed > 0.0 ? m.window / m.speed : 0.0;
        const std::string name =
            m.independent ? "INDEPENDENT"
                          : hba::kit::capsText(std::string(choices::timeMode[static_cast<std::size_t>(m.mode)]));
        if (m.speed == 0.0 && !m.frozen && (m.independent || m.mode != TimeMode::varispeed))
            std::snprintf(cap, sizeof cap, "%s  ·  MOVE START TO SCRUB", name.c_str());
        else if (m.frozen)
            std::snprintf(cap, sizeof cap, "%s  \xc2\xb7  FROZEN AT THE LEADING EDGE", name.c_str());
        else if (m.speed <= 0.0)
            std::snprintf(cap, sizeof cap, "%s  \xc2\xb7  SPEED 0: TIME STANDS STILL", name.c_str());
        else if (m.mode == TimeMode::beats)
            std::snprintf(cap, sizeof cap, "BEATS  \xc2\xb7  %zu HITS  \xc2\xb7  %.2f S PLAYS IN %.2f S",
                          m.onsets.size() + 1, m.window, out);
        else
            std::snprintf(cap, sizeof cap, "%s  \xc2\xb7  %.2f S PLAYS IN %.2f S%s", name.c_str(), m.window, out,
                          tape ? "  \xc2\xb7  PITCH FOLLOWS" : "  \xc2\xb7  PITCH HOLDS");
        hba::kit::drawCaption(canvas, graph, cap);
    };

    p.valueAt(ParamId::timeSpeed, "SPEED", 0, 0).setRelevant(acting);
    p.valueAt(ParamId::timeGrain, "GRAIN", 1, 0).setRelevant(grained);
    p.valueAt(ParamId::timeSmooth, "SMOOTH", 0, 1).setRelevant(grained);
    p.valueAt(ParamId::endFade, "END FADE", 1, 1).setRelevant(once);
    return page;
}

// ============================================================================
struct ScrubRoute {
    int lane = -1;
    int slot = -1;
    enum Kind { spare, ramp, other } kind = spare;
    bool operator==(const ScrubRoute&) const = default;
};

bool syncedRamp(const Context& ctx, int lane) {
    const auto field = [lane](ModField f) { return modParam(lane, f); };
    const auto shape = static_cast<ModShape>(choiceOf(ctx, field(ModField::shape)));
    return (shape == ModShape::rampUp || shape == ModShape::rampDown) &&
           choiceOf(ctx, field(ModField::mode)) == static_cast<int>(ModMode::sync) &&
           choiceOf(ctx, field(ModField::follow)) == 0;
}

// Derive the controls from the patch so they also follow undo, recall and edits from Motion.
ScrubRoute scrubRoute(const Context& ctx) {
    ScrubRoute spare, linked;
    std::array<bool, kLfoCount> busy{};
    std::array<int, kLfoCount> startSlots;
    startSlots.fill(-1);
    for (int slot = 0; slot < kModSlotCount; ++slot) {
        const auto route = ctx.model.modRoute(slot);
        if (route == ModRoute{}) {
            if (spare.slot < 0)
                spare.slot = slot;
            continue;
        }
        const ParamId dest = Matrix::destInfo(route.dest).param;
        for (int lane = 0; lane < kLfoCount; ++lane) {
            const auto i = static_cast<std::size_t>(lane);
            const auto source = modulatorSource(lane);
            if (route.source == source && dest == ParamId::start)
                startSlots[i] = slot;
            else if (route.source == source)
                busy[i] = true;
            if (route.via == source || dest == modParam(lane, ModField::speed) ||
                (dest >= modParam(lane, ModField::on) && dest <= modParam(lane, ModField::swing)))
                busy[i] = true;
        }
    }
    for (int i = 0; i < kModCount; ++i) {
        const int follow = choiceOf(ctx, modParam(i, ModField::follow));
        if (follow > 0 && follow <= kLfoCount)
            busy[static_cast<std::size_t>(follow - 1)] = true;
    }
    for (int lane = 0; lane < kLfoCount; ++lane) {
        const auto i = static_cast<std::size_t>(lane);
        if (startSlots[i] >= 0) {
            if (!busy[i] && syncedRamp(ctx, lane))
                return {lane, startSlots[i], ScrubRoute::ramp};
            if (linked.lane < 0)
                linked = {lane, startSlots[i], ScrubRoute::other};
        } else if (!busy[i] && spare.lane < 0)
            spare.lane = lane;
    }
    return linked.lane >= 0 ? linked : spare;
}

std::string scrubLength(double quarters) {
    for (std::size_t i = 0; i < kModRateQuarters.size(); ++i)
        if (std::abs(quarters - kModRateQuarters[i]) < 1.0e-6)
            return std::string(choices::modRate[i]);
    char text[32];
    if (quarters >= 4.0)
        std::snprintf(text, sizeof text, "%.3g bars", quarters / 4.0);
    else
        std::snprintf(text, sizeof text, "%.3g beats", quarters);
    return text;
}

void setScrubLength(Context& ctx, ScrubRoute target, int rate) {
    const auto field = [target](ModField f) { return modParam(target.lane, f); };
    auto& model = ctx.model;
    model.beginMatrixEdit();
    const auto put = [&model](ParamId id, float value) {
        if (model.get(id) == value)
            return;
        model.beginJoined(id);
        model.set(id, value);
        model.end(id);
    };
    put(field(ModField::rate), static_cast<float>(rate));
    put(field(ModField::feel), spec(field(ModField::feel)).def);
    put(field(ModField::speed), 1.0f);
    if (target.kind == ScrubRoute::spare) {
        if (!usesEngine(ctx) && !classicGrains(ctx))
            put(ParamId::timeMode, static_cast<float>(TimeMode::stretch));
        put(ParamId::timeFit, 0.0f);
        put(ParamId::timeSpeed, 0.0f);
        put(ParamId::start, 0.5f);
        for (const auto f : {ModField::follow, ModField::phase, ModField::swing})
            put(field(f), spec(field(f)).def);
        put(field(ModField::on), 1.0f);
        put(field(ModField::mode), static_cast<float>(ModMode::sync));
        put(field(ModField::shape), static_cast<float>(ModShape::rampUp));
        put(field(ModField::depth), 1.0f);
        model.setRoute(target.slot,
                       {static_cast<int>(modulatorSource(target.lane)), static_cast<int>(ParamId::start), 0.5f});
    }
    model.endMatrixEdit();
}

void scrubMenu(Context& ctx, hba::kit::TextButton& button) {
    const auto target = scrubRoute(ctx);
    visage::PopupMenu menu;
    if (target.slot < 0 || target.lane < 0) {
        menu.addOption(0, target.slot < 0 ? "Free a matrix row to scrub" : "Free an LFO to scrub").enable(false);
        ctx.showMenu(menu, button);
        return;
    }

    const auto onId = modParam(target.lane, ModField::on);
    const std::string name(modSourceInfo(modulatorSource(target.lane)).name);
    constexpr int edit = 100, stretch = 101, enable = 102;
    if (target.kind != ScrubRoute::other) {
        const bool routed = target.kind == ScrubRoute::ramp;
        const auto time = ctx.model.curveTime(target.lane);
        const auto suffix = routed ? std::string{} : "  ·  " + name + " Ramp Up → Start";
        for (int rate : {5, 4, 3, 6, 7})
            menu.addOption(rate, std::string(choices::modRate[static_cast<std::size_t>(rate)]) + suffix)
                .select(routed && time &&
                        std::abs(time->quarters - kModRateQuarters[static_cast<std::size_t>(rate)]) < 1.0e-6);
        menu.addBreak();
        if (routed && time && (time->speed != 1.0 || time->feel != 0))
            menu.addOption(0, "New lengths use straight timing at ×1").enable(false);
        if (routed && !flagOf(ctx, onId))
            menu.addOption(enable, "Turn on " + name);
    } else {
        menu.addOption(0, syncedRamp(ctx, target.lane) ? name + " is shared" : "Use a synced Ramp Up or Down")
            .enable(false);
    }
    if (target.kind != ScrubRoute::spare) {
        if (!usesEngine(ctx) && !classicGrains(ctx))
            menu.addOption(stretch, "Switch Classic to Stretch for scrubbing");
        menu.addOption(edit, "Edit " + name + " → Start");
    } else {
        menu.addOption(0, usesEngine(ctx) || classicGrains(ctx) ? "Fit off, Speed 0%, Start 50%"
                                                                : "Stretch, Fit off, Speed 0%, Start 50%")
            .enable(false);
    }
    if (ctx.model.get(ParamId::motion) == 0.0f)
        menu.addOption(0, "Raise Motion to hear the sweep").enable(false);
    menu.onSelection() = [&ctx, target, onId](int item) {
        if (!timeActs(ctx) || scrubRoute(ctx) != target)
            return;
        if (item == edit)
            ctx.openMotion(target.lane);
        else if (item == stretch)
            setParam(ctx, ParamId::timeMode, static_cast<float>(TimeMode::stretch));
        else if (item == enable)
            setParam(ctx, onId, 1.0f);
        else if (item >= 3 && item <= 7) {
            const auto time = ctx.model.curveTime(target.lane);
            if (target.kind == ScrubRoute::spare || !time ||
                std::abs(time->quarters - kModRateQuarters[static_cast<std::size_t>(item)]) >= 1.0e-6)
                setScrubLength(ctx, target, item);
        }
    };
    ctx.showMenu(menu, button);
}

void addScrubControls(Page& p, Context& ctx) {
    using Button = hba::kit::TextButton;
    auto& fit = p.own<hba::kit::Chooser>(ctx, ParamId::timeFit, "FIT");
    fit.setRelevant([&ctx] { return timeActs(ctx); });
    auto& scrub = p.own<Button>(ctx, "Scrub", [] {}, 10.5f);
    scrub.setMenu(true);
    scrub.setLook(Button::Look::framed);
    scrub.setOnClick([&ctx, &scrub] { scrubMenu(ctx, scrub); });
    auto& ramp = p.own<Button>(
        ctx, "Ramp ↑",
        [&ctx] {
            const auto target = scrubRoute(ctx);
            if (target.kind != ScrubRoute::ramp || !timeActs(ctx))
                return;
            const auto shape = modParam(target.lane, ModField::shape);
            const auto current = static_cast<ModShape>(choiceOf(ctx, shape));
            setParam(ctx, shape,
                     static_cast<float>(current == ModShape::rampUp ? ModShape::rampDown : ModShape::rampUp));
        },
        10.5f);
    ramp.setLook(Button::Look::framed);
    p.place(fit, kLeftX, 199.0f, 96.0f, 22.0f);
    p.place(scrub, 162.0f, 199.0f, 106.0f, 22.0f);
    p.place(ramp, 274.0f, 199.0f, 70.0f, 22.0f);
    auto& start = p.value(ParamId::start, "START", kLeftX, 227.0f);
    auto& speed = p.value(ParamId::timeSpeed, "SPEED", kLeftX + kLeftW - hba::kit::kValueW, 227.0f);
    speed.setRelevant([&ctx] { return timeActs(ctx); });

    p.onLayout = [&ctx, &p, &fit, &scrub, &ramp, &start, &speed, before = std::move(p.onLayout)] {
        before();
        if (!ctx.touch)
            return;
        const float y = p.rowAfter(fit.height());
        for (auto* control : std::array<visage::Frame*, 3>{&fit, &scrub, &ramp})
            control->setBounds(control->x(), y, control->width(), control->height());
        for (auto* value : {&start, &speed})
            value->setBounds(value->x(), y + hba::ui::TouchRouter::kSquare, value->width(), value->height());
    };
    p.onTick = [&ctx, &scrub, &ramp, before = std::move(p.onTick)] {
        const auto target = scrubRoute(ctx);
        const bool active = timeActs(ctx);
        const bool routed = target.kind == ScrubRoute::ramp;
        const bool down =
            routed && choiceOf(ctx, modParam(target.lane, ModField::shape)) == static_cast<int>(ModShape::rampDown);
        scrub.setEnabled(active);
        std::string label = "Scrub";
        if (routed) {
            if (!flagOf(ctx, modParam(target.lane, ModField::on)))
                label += " Off";
            else if (const auto time = ctx.model.curveTime(target.lane))
                label += " " + scrubLength(time->quarters);
        }
        scrub.setLabel(std::move(label));
        ramp.setEnabled(active && routed);
        ramp.setLabel(down ? "Ramp ↓" : "Ramp ↑");
        return before();
    };
}

std::unique_ptr<Page> enginePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "ENGINE", [&ctx] { return engineSummary(ctx); });
    auto& p = *page;
    p.setRole("Scrub sets the length. Ramp reverses the sweep.");
    const auto acting = [&ctx] { return timeActs(ctx); };
    p.tokens(ParamId::engine, "ENGINE", 11.0f, 12.0f).setRelevant(acting);
    p.tokens(ParamId::playMode, "PLAY MODE", 10.5f, 11.0f);
    auto& seam = p.own<SeamView>(ctx);
    p.place(seam, kCentreX, kPlotTop, kCentreW, kPlotH);
    pictures::populate(p, ctx, seam);
    addScrubControls(p, ctx);
    return page;
}

// 3. CONVERTER: the clock, the bits, the output filter and the preamp.
// ============================================================================
// Bits for a quantiser step `db` below full scale: stepDb inverted.
float bitsForStep(double db, bool muLaw) {
    double lo = 6.0, hi = 24.0;
    for (int i = 0; i < 40; ++i) {
        const double m = 0.5 * (lo + hi);
        (dac::stepDb(m, muLaw) > db ? lo : hi) = m;
    }
    return static_cast<float>(0.5 * (lo + hi));
}

std::unique_ptr<Page> converterPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "CONVERTER", [&ctx] {
        char buf[48];
        std::snprintf(buf, sizeof buf, "%.1f kHz  \xc2\xb7  %d-bit",
                      static_cast<double>(ctx.model.get(ParamId::dacClock)) / 1000.0,
                      static_cast<int>(std::lround(ctx.model.get(ParamId::bits))));
        return std::string(buf);
    });
    Page& p = *page;
    p.setRole("A sampler's converter: its clock, depth and filter.");
    p.chooser(ParamId::interp, "INTERPOLATION").setRelevant([&ctx] { return !usesEngine(ctx); });
    p.chooser(ParamId::recon, "OUTPUT FILTER");
    p.toggle(ParamId::muLaw, "\xc2\xb5-law companding");
    p.tokens(ParamId::subOctave, "SUB OCTAVE", 10.5f, 12.0f);

    static constexpr float kDbFloor = -140.0f, kDbCeil = 12.0f; // 24 bits' step is -138.5 dB
    static constexpr float kTopHz = 24000.0f;
    static const Axis kAxisX{kLowHz, kTopHz, true};
    static const Axis kAxisY{kDbFloor, kDbCeil};
    auto& g = p.display(kCentreX, kPlotTop, 330.0f, kPlotH - 8.0f);
    g.setInsets(30.0f, 22.0f, 8.0f, 18.0f);
    {
        Graph::Handle h;
        h.name = "Clock \xc2\xb7 Bits";
        h.x = static_cast<int>(ParamId::dacClock);
        h.y = static_cast<int>(ParamId::bits);
        h.place = [&ctx](bool played) {
            const float clock = playedOrRest(ctx, ParamId::dacClock, played);
            const float bits = playedOrRest(ctx, ParamId::bits, played);
            const bool mu = flagOf(ctx, ParamId::muLaw);
            return visage::Point{kAxisX.unit(0.5f * clock),
                                 kAxisY.unit(static_cast<float>(dac::stepDb(static_cast<double>(bits), mu)))};
        };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(
                ParamId::dacClock,
                ctx.model.throughRoutes(ParamId::dacClock, std::clamp(2.0 * static_cast<double>(kAxisX.value(u.x)),
                                                                      dac::kMinClockHz, dac::kMaxClockHz)));
            const float bits = bitsForStep(static_cast<double>(kAxisY.value(u.y)), flagOf(ctx, ParamId::muLaw));
            ctx.model.set(ParamId::bits, ctx.model.throughRoutes(ParamId::bits, bits));
        };
        g.addHandle(std::move(h));
    }
    g.describe = [](visage::Point) {
        return std::string("Across: half the clock (where images begin)  \xc2\xb7  up and down: the smallest step");
    };
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::recon));
        k.add(ctx.model.get(ParamId::muLaw));
        return k.asFloat();
    };
    auto response = std::make_shared<Trace>();
    g.onPaint = [&ctx, response](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const Params played = ctx.model.playedParams();
        const double clock = static_cast<double>(played[ParamId::dacClock]);
        const bool mu = played.on(ParamId::muLaw);
        const double step = dac::stepDb(static_cast<double>(played[ParamId::bits]), mu);
        hba::kit::drawGrid(canvas, graph, kAxisX, hba::kit::frequencyLines(kLowHz, kTopHz), kAxisY,
                           {{0.0f, "0 dB", true}, {-48.0f, "-48"}, {-96.0f, "-96"}});
        // Above half the clock: where the converter's images fold in.
        const float nx = graph.toX(kAxisX.unit(static_cast<float>(0.5 * clock)));
        canvas.setColor(withAlpha(amberLight(), 0.06f));
        canvas.rectangle(nx, graph.plotY(), graph.plotX() + graph.plotW() - nx, graph.plotH());
        vline(canvas, nx, graph.plotY(), graph.plotH(), graph.px(1.0f), withAlpha(amberLight(), 0.55f));
        // The quantiser's smallest step.
        const float fy = graph.toY(kAxisY.unit(static_cast<float>(step)));
        hline(canvas, graph.plotX(), fy, graph.plotW(), graph.px(1.0f), withAlpha(vfdLight(), 0.6f));
        constexpr int kN = 160;
        std::array<float, kN> db{};
        for (int i = 0; i < kN; ++i) {
            const float hz = kAxisX.value(static_cast<float>(i) / static_cast<float>(kN - 1));
            db[static_cast<std::size_t>(i)] = std::clamp(
                static_cast<float>(ctx.model.probeReconDb(played, static_cast<double>(hz))), kDbFloor, kDbCeil);
        }
        response->set(db, kDbFloor, kDbCeil);
        response->draw(canvas, graph, Look::light, 0.0f);
        char cap[112];
        const auto recon = static_cast<Recon>(played.choice(ParamId::recon));
        if (recon == Recon::raw)
            std::snprintf(cap, sizeof cap, "NO OUTPUT FILTER  \xc2\xb7  STEP %.0f dB", step);
        else
            std::snprintf(cap, sizeof cap, "-3 dB NEAR %.1f kHz  \xc2\xb7  STEP %.0f dB",
                          dac::reconCornerHz(recon, clock, ctx.model.filterRate()) / 1000.0, step);
        hba::kit::drawCaption(canvas, graph, cap);
        (void)t;
    };

    // The preamp's curve, input across and output up.
    auto& shaper = p.display(kCentreX + 342.0f, kPlotTop, 146.0f, kPlotH - 8.0f);
    shaper.setInsets(10.0f, 22.0f, 10.0f, 18.0f);
    {
        Graph::Handle h;
        h.name = "Preamp";
        h.y = static_cast<int>(ParamId::preamp);
        h.place = [&ctx](bool played) { return visage::Point{0.88f, playedOrRest(ctx, ParamId::preamp, played)}; };
        h.pick = [&ctx](visage::Point u) {
            ctx.model.set(ParamId::preamp, ctx.model.throughRoutes(ParamId::preamp, std::clamp(u.y, 0.0f, 1.0f)));
        };
        shaper.addHandle(std::move(h));
    }
    shaper.watch = [&ctx] { return ctx.model.get(ParamId::preamp); };
    shaper.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const double amount = static_cast<double>(ctx.model.playedParams()[ParamId::preamp]);
        const float cx = graph.plotX() + 0.5f * graph.plotW(), cy = graph.plotY() + 0.5f * graph.plotH();
        hline(canvas, graph.plotX(), cy, graph.plotW(), graph.px(1.0f), t.inkA(0.08f));
        vline(canvas, cx, graph.plotY(), graph.plotH(), graph.px(1.0f), t.inkA(0.08f));
        canvas.setColor(t.inkA(0.14f));
        canvas.segment(graph.plotX(), graph.plotY() + graph.plotH(), graph.plotX() + graph.plotW(), graph.plotY(),
                       graph.px(1.0f), false);
        constexpr int kN = 96;
        canvas.setColor(sapphireLight());
        float px = 0.0f, py = 0.0f;
        for (int i = 0; i < kN; ++i) {
            const double x = -1.5 + 3.0 * static_cast<double>(i) / static_cast<double>(kN - 1);
            const double y = std::clamp(dac::preampTransfer(x, amount), -1.5, 1.5);
            const float sx = graph.plotX() + static_cast<float>((x + 1.5) / 3.0) * graph.plotW();
            const float sy = graph.plotY() + static_cast<float>((1.5 - y) / 3.0) * graph.plotH();
            if (i > 0)
                canvas.segment(px, py, sx, sy, graph.px(1.8f), true);
            px = sx;
            py = sy;
        }
        hba::kit::drawCaption(canvas, graph, "PREAMP");
    };

    p.valueAt(ParamId::dacClock, "CLOCK", 0, 0);
    p.valueAt(ParamId::bits, "BITS", 1, 0);
    p.valueAt(ParamId::preamp, "PREAMP", 0, 1);
    p.valueAt(ParamId::fine, "FINE", 1, 1);
    p.valueAt(ParamId::subLevel, "SUB", 0, 2);
    return page;
}

// ============================================================================
// 4. FILTER: the z-plane's response over what plays.
// ============================================================================
std::unique_ptr<Page> filterPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "FILTER  \xc2\xb7  Z-PLANE", [&ctx] { return choiceText(ctx, ParamId::zModel); });
    Page& p = *page;
    p.setRole("Sixteen pole-and-zero models, morphed.");
    p.chooser(ParamId::zModel, "MODEL");
    p.tokens(ParamId::zPoles, "POLES", 11.0f, 14.0f);
    p.leftValue(ParamId::velToFilt, "VEL \xe2\x86\x92 FREQ");

    static constexpr float kFloor = -36.0f, kCeil = 24.0f;
    static const Axis kAxisY{kFloor, kCeil};
    auto& g = p.display();
    g.setInsets(30.0f, 22.0f, 8.0f, 18.0f);
    g.addHandle(zPlaneHandle(ctx));
    g.describe = [](visage::Point) {
        return std::string("Across: the model's main resonance (Frequency)  \xc2\xb7  up: Morph");
    };
    g.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::zModel));
        k.add(ctx.model.get(ParamId::zPoles));
        k.add(ctx.model.get(ParamId::zTransform));
        return k.asFloat();
    };
    auto trace = std::make_shared<Trace>();
    auto rest = std::make_shared<Trace>();
    g.onPaint = [&ctx, trace, rest](visage::Canvas& canvas, Graph& graph) {
        const auto& snap = ctx.model.visuals();
        hba::kit::drawGrid(canvas, graph, kFreqAxis, hba::kit::frequencyLines(kLowHz, kHighHz), kAxisY,
                           {{12.0f, "+12"}, {0.0f, "0 dB", true}, {-12.0f, "-12"}, {-24.0f, "-24"}});
        if (snap.active) {
            for (int b = 0; b < kTelemetrySpecBins; ++b) {
                const float lvl = std::clamp(snap.spectrum[static_cast<std::size_t>(b)], 0.0f, 1.0f);
                const float x0 = graph.toX(kFreqAxis.unit(static_cast<float>(spectrumBandHz(b - 0.5))));
                const float x1 = graph.toX(kFreqAxis.unit(static_cast<float>(spectrumBandHz(b + 0.5))));
                const float bh = lvl * graph.plotH() * 0.8f;
                canvas.setColor(withAlpha(ctx.theme.accent, 0.08f + 0.14f * lvl));
                canvas.rectangle(x0, graph.plotY() + graph.plotH() - bh, std::max(1.0f, x1 - x0 - 1.0f), bh);
            }
        }
        constexpr int kN = 192;
        const auto fill = [&ctx](const Params& prm, bool played, std::array<float, kN>& out) {
            for (int i = 0; i < kN; ++i) {
                const float hz = kFreqAxis.value(static_cast<float>(i) / static_cast<float>(kN - 1));
                out[static_cast<std::size_t>(i)] = std::clamp(
                    static_cast<float>(ctx.model.probeZPlaneDb(prm, static_cast<double>(hz), played)), kFloor, kCeil);
            }
        };
        std::array<float, kN> db{};
        if (snap.active) {
            fill(ctx.model.restParams(), false, db);
            rest->set(db, kFloor, kCeil);
            rest->draw(canvas, graph, Look::ghost);
        }
        const Params played = ctx.model.playedParams();
        fill(played, true, db);
        trace->set(db, kFloor, kCeil);
        trace->draw(canvas, graph, Look::light, 0.0f);
        char cap[96];
        std::snprintf(cap, sizeof cap, "%s  \xc2\xb7  %s  \xc2\xb7  MORPH %.0f%%",
                      std::string(choices::zModel[static_cast<std::size_t>(played.choice(ParamId::zModel))]).c_str(),
                      std::string(choices::zPoles[static_cast<std::size_t>(played.choice(ParamId::zPoles))]).c_str(),
                      static_cast<double>(played[ParamId::zMorph] * 100.0f));
        hba::kit::drawCaption(canvas, graph, hba::kit::capsText(cap));
    };

    p.valueAt(ParamId::zMorph, "MORPH", 0, 0);
    p.valueAt(ParamId::zFreq, "FREQUENCY", 1, 0);
    p.valueAt(ParamId::zTransform, "TRANSFORM", 0, 1);
    p.valueAt(ParamId::zDrive, "DRIVE", 1, 1);
    p.valueAt(ParamId::zKeytrack, "KEY TRACK", 0, 2);
    p.valueAt(ParamId::zEnvAmt, "ENV \xe2\x86\x92 FREQ", 1, 2);
    return page;
}

// ============================================================================
// 5. ENVELOPES
// ============================================================================
std::unique_ptr<Page> envelopesPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "ENVELOPES", [&ctx] {
        return "Release " + ctx.model.format(ParamId::ampRelease, ctx.model.get(ParamId::ampRelease));
    });
    Page& p = *page;
    p.setRole("The level's and the filter's shape over each note.");
    p.leftValue(ParamId::velToAmp, "VEL \xe2\x86\x92 LEVEL");
    p.leftValue(ParamId::zEnvAmt, "ENV \xe2\x86\x92 FREQ");

    auto& amp = p.own<hba::kit::EnvGraph>(ctx, ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain,
                                          ParamId::ampRelease, [&ctx] { return ctx.model.visuals().ampEnvPeak; });
    auto& flt = p.own<hba::kit::EnvGraph>(ctx, ParamId::fltAttack, ParamId::fltDecay, ParamId::fltSustain,
                                          ParamId::fltRelease, [&ctx] { return ctx.model.visuals().fltEnvPeak; });
    p.place(amp, kCentreX, 30.0f, 238.0f, 226.0f);
    p.place(flt, kCentreX + 250.0f, 30.0f, 238.0f, 226.0f);
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "AMP ENVELOPE", p.px(kCentreX), p.px(12.0f), p.px(11.0f), 0.62f, 8.2f);
        caps(canvas, ctx, "FILTER ENVELOPE", p.px(kCentreX + 250.0f), p.px(12.0f), p.px(11.0f), 0.62f, 8.2f,
             visage::Font::kLeft, 0.0f, sapphireLight());
    };

    p.valueAt(ParamId::ampAttack, "AMP ATTACK", 0, 0);
    p.valueAt(ParamId::fltAttack, "FLT ATTACK", 1, 0);
    p.valueAt(ParamId::ampDecay, "AMP DECAY", 0, 1);
    p.valueAt(ParamId::fltDecay, "FLT DECAY", 1, 1);
    p.valueAt(ParamId::ampSustain, "AMP SUSTAIN", 0, 2);
    p.valueAt(ParamId::fltSustain, "FLT SUSTAIN", 1, 2);
    p.valueAt(ParamId::ampRelease, "AMP RELEASE", 0, 3);
    p.valueAt(ParamId::fltRelease, "FLT RELEASE", 1, 3);
    return page;
}

// ============================================================================
// 6. SPACE: drive and ensemble, the dub delay's taps and the room's tail.
// ============================================================================
std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  \xc2\xb7  OUTPUT", [&ctx] {
        return "Room " + ctx.model.format(ParamId::roomSize, ctx.model.get(ParamId::roomSize));
    });
    Page& p = *page;
    p.setRole("Bus drive, ensemble, dub delay and room.");
    p.chooser(ParamId::delayDiv, "DELAY TIME");
    p.toggle(ParamId::delayPingPong, "Ping-pong");
    p.toggle(ParamId::limit, "Limiter");
    p.leftValue(ParamId::ceiling, "CEILING").setRelevant([&ctx] { return flagOf(ctx, ParamId::limit); });

    // The delay: each repeat at its time in beats, as loud as the first times Feedback per repeat (Mix scales them
    // all: drawn as how bright they are).
    static const Axis kBeats{0.0f, 8.0f};
    static const Axis kTapLevel{0.0f, 1.0f};
    auto& delay = p.display(kCentreX, kPlotTop, 290.0f, 200.0f);
    delay.setInsets(26.0f, 22.0f, 8.0f, 18.0f);
    {
        Graph::Handle h;
        h.name = "Time \xc2\xb7 Feedback";
        h.x = static_cast<int>(ParamId::delayDiv);
        h.y = static_cast<int>(ParamId::delayFeedback);
        h.place = [&ctx](bool played) { // on the second repeat
            const int div = std::clamp(static_cast<int>(std::lround(playedOrRest(ctx, ParamId::delayDiv, played))), 0,
                                       static_cast<int>(kDelayDivQuarters.size()) - 1);
            const float fb = playedOrRest(ctx, ParamId::delayFeedback, played);
            return visage::Point{
                kBeats.unit(static_cast<float>(2.0 * kDelayDivQuarters[static_cast<std::size_t>(div)])),
                kTapLevel.unit(fb)};
        };
        h.pick = [&ctx](visage::Point u) {
            const double beats = std::max(0.05, 0.5 * static_cast<double>(kBeats.value(u.x)));
            std::size_t best = 0;
            for (std::size_t i = 1; i < kDelayDivQuarters.size(); ++i)
                if (std::abs(std::log(kDelayDivQuarters[i] / beats)) <
                    std::abs(std::log(kDelayDivQuarters[best] / beats)))
                    best = i;
            ctx.model.set(ParamId::delayDiv, static_cast<float>(best));
            ctx.model.set(
                ParamId::delayFeedback,
                ctx.model.throughRoutes(ParamId::delayFeedback, std::clamp(static_cast<double>(kTapLevel.value(u.y)),
                                                                           0.0, space::kMaxDelayFeedback)));
        };
        delay.addHandle(std::move(h));
    }
    delay.describe = [](visage::Point) {
        return std::string("Across: the second repeat (Time)  \xc2\xb7  up: its level against the first (Feedback)");
    };
    delay.watch = [&ctx] {
        Key k;
        k.add(ctx.model.wiredKey());
        k.add(ctx.model.get(ParamId::delayPingPong));
        return k.asFloat();
    };
    delay.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const Params pl = ctx.model.playedParams();
        hba::kit::drawGrid(canvas, graph, kBeats, {{1.0f, "1"}, {2.0f, "2"}, {4.0f, "4 beats", true}, {8.0f, "8"}},
                           kTapLevel, {{1.0f, "1st", true}, {0.5f, "\xc2\xbd"}});
        const double q = kDelayDivQuarters[static_cast<std::size_t>(
            std::clamp(pl.choice(ParamId::delayDiv), 0, static_cast<int>(kDelayDivQuarters.size()) - 1))];
        const float mix = std::clamp(pl[ParamId::delayMix], 0.0f, 1.0f);
        const double fb = std::clamp(static_cast<double>(pl[ParamId::delayFeedback]), 0.0, space::kMaxDelayFeedback);
        const bool pp = pl.on(ParamId::delayPingPong);
        const float bright = 0.25f + 0.75f * mix;
        double level = 1.0;
        for (int k = 1; static_cast<double>(k) * q <= 8.0 && level > 1.0e-3; ++k) {
            const float x = graph.toX(kBeats.unit(static_cast<float>(static_cast<double>(k) * q)));
            const float y = graph.toY(kTapLevel.unit(static_cast<float>(level)));
            const unsigned col = pp && k % 2 == 0 ? vfdLight() : sapphireLight();
            canvas.setColor(withAlpha(col, bright));
            canvas.rectangle(x - graph.px(1.5f), y, graph.px(3.0f), graph.plotY() + graph.plotH() - y);
            level *= fb;
        }
        // Ping-pong shows in the taps' alternating colour and its own toggle: the caption fits at 70%.
        char cap[80];
        std::snprintf(cap, sizeof cap, "DELAY  \xc2\xb7  %s  \xc2\xb7  MIX %.0f%%",
                      hba::kit::capsText(choiceText(ctx, ParamId::delayDiv)).c_str(),
                      static_cast<double>(mix * 100.0f));
        hba::kit::drawCaption(canvas, graph, cap);
    };

    // The room: its tail falling 60 dB over the decay Size sets, from the level Mix sends.
    static const Axis kSeconds{0.0f, 8.5f};
    static const Axis kTailDb{-60.0f, 0.0f};
    auto& room = p.display(kCentreX + 302.0f, kPlotTop, 186.0f, 200.0f);
    room.setInsets(10.0f, 22.0f, 8.0f, 18.0f);
    {
        Graph::Handle h;
        h.name = "Size \xc2\xb7 Mix";
        h.x = static_cast<int>(ParamId::roomSize);
        h.y = static_cast<int>(ParamId::roomMix);
        h.place = [&ctx](bool played) {
            const double t = space::roomDecaySeconds(static_cast<double>(playedOrRest(ctx, ParamId::roomSize, played)));
            const double mix = static_cast<double>(playedOrRest(ctx, ParamId::roomMix, played));
            return visage::Point{kSeconds.unit(static_cast<float>(t)),
                                 kTailDb.unit(static_cast<float>(20.0 * std::log10(std::max(mix, 1.0e-3))))};
        };
        h.pick = [&ctx](visage::Point u) {
            const double t = std::clamp(static_cast<double>(kSeconds.value(u.x)), 0.35, 8.0);
            ctx.model.set(ParamId::roomSize, ctx.model.throughRoutes(ParamId::roomSize, std::sqrt((t - 0.35) / 7.65)));
            const double db = static_cast<double>(kTailDb.value(u.y));
            ctx.model.set(ParamId::roomMix,
                          ctx.model.throughRoutes(ParamId::roomMix, u.y <= 0.0f ? 0.0 : std::pow(10.0, db / 20.0)));
        };
        room.addHandle(std::move(h));
    }
    room.describe = [](visage::Point) {
        return std::string("Across: seconds to fall 60 dB (Size)  \xc2\xb7  up: Mix");
    };
    room.watch = [&ctx] { return ctx.model.wiredKey(); };
    room.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const Params pl = ctx.model.playedParams();
        hba::kit::drawGrid(canvas, graph, kSeconds, {{2.0f, "2 s"}, {4.0f, "4"}, {8.0f, "8"}}, kTailDb,
                           {{0.0f, "", true}, {-30.0f, ""}});
        const double t60 = space::roomDecaySeconds(static_cast<double>(pl[ParamId::roomSize]));
        const double mixDb = 20.0 * std::log10(std::max(static_cast<double>(pl[ParamId::roomMix]), 1.0e-3));
        const float x0 = graph.toX(0.0f), y0 = graph.toY(kTailDb.unit(static_cast<float>(mixDb)));
        const float x1 = graph.toX(kSeconds.unit(static_cast<float>(t60)));
        const float y1 = graph.toY(kTailDb.unit(static_cast<float>(std::max(-60.0, mixDb - 60.0))));
        // The tail's shape at full send, then as Mix sends it.
        canvas.setColor(ctx.theme.inkA(0.18f));
        canvas.segment(x0, graph.toY(1.0f), x1, graph.toY(0.0f), graph.px(1.0f), true);
        canvas.setColor(withAlpha(sapphireLight(), 0.16f));
        canvas.triangle(x0, y0, x1, y1, x0, graph.plotY() + graph.plotH());
        canvas.triangle(x1, y1, x1, graph.plotY() + graph.plotH(), x0, graph.plotY() + graph.plotH());
        canvas.setColor(sapphireLight());
        canvas.segment(x0, y0, x1, y1, graph.px(1.8f), true);
        const float shimmer = std::clamp(pl[ParamId::roomShimmer], 0.0f, 1.0f);
        if (shimmer > 0.01f) {
            canvas.setColor(withAlpha(amberLight(), 0.3f + 0.5f * shimmer));
            canvas.segment(x0, y0 + graph.px(6.0f), x1, y1 + graph.px(6.0f) - graph.plotH() * 0.2f * (1.0f - shimmer),
                           graph.px(1.0f), true);
        }
        char cap[48];
        std::snprintf(cap, sizeof cap, "ROOM  \xc2\xb7  %.1f s", t60);
        hba::kit::drawCaption(canvas, graph, cap);
    };

    constexpr float kSubW = 91.0f, kSubPitch = 99.2f, kSubY = 222.0f;
    p.value(ParamId::busDrive, "BUS DRIVE", kCentreX, kSubY, kSubW);
    p.value(ParamId::chorusMix, "ENS MIX", kCentreX + kSubPitch, kSubY, kSubW);
    p.value(ParamId::chorusDepth, "ENS DEPTH", kCentreX + 2.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::chorusRate, "ENS RATE", kCentreX + 3.0f * kSubPitch, kSubY, kSubW);
    p.value(ParamId::delayTone, "DELAY TONE", kCentreX + 4.0f * kSubPitch, kSubY, kSubW);

    p.valueAt(ParamId::delayMix, "DELAY", 0, 0);
    p.valueAt(ParamId::delayFeedback, "FEEDBACK", 1, 0);
    p.valueAt(ParamId::roomMix, "ROOM", 0, 1);
    p.valueAt(ParamId::roomSize, "SIZE", 1, 1);
    p.valueAt(ParamId::roomShimmer, "SHIMMER", 0, 2);
    p.valueAt(ParamId::roomDamp, "DAMP", 1, 2);
    p.valueAt(ParamId::spread, "SPREAD", 0, 3);
    p.valueAt(ParamId::outputGain, "OUTPUT", 1, 3);
    return page;
}

// ============================================================================
// 7. VOICING: the keyboard as it plays the source, and the standard voicing.
// ============================================================================
std::unique_ptr<Page> voicingPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "VOICING", [&ctx] { return choiceText(ctx, ParamId::voiceMode); });
    Page& p = *page;
    p.setRole("How notes take voices, and where each key lands.");
    hba::kit::voicingColumn(p, voicing());

    auto& keys = p.display(kCentreX, kPlotTop, kCentreW, 120.0f);
    keys.setInsets(6.0f, 22.0f, 6.0f, 6.0f);
    keys.animate = [&ctx] { return ctx.model.sounding(); };
    keys.watch = [&ctx] {
        Key k;
        k.add(ctx.model.get(ParamId::source));
        k.add(ctx.model.get(ParamId::playMode));
        k.add(ctx.model.get(ParamId::octave));
        k.add(static_cast<float>(ctx.model.visuals().userGeneration));
        return k.asFloat();
    };
    keys.onPaint = [&ctx](visage::Canvas& canvas, Graph& graph) {
        const auto& t = ctx.theme;
        const auto& snap = ctx.model.visuals();
        const Params set = ctx.model.setValues();
        const SampleData* s = ctx.model.sourceData(set.choice(ParamId::source));
        const auto mode = static_cast<PlayMode>(set.choice(ParamId::playMode));
        constexpr int kLow = 36, kHigh = 96; // C2 .. C7
        constexpr std::array<bool, 12> kBlack{false, true,  false, true,  false, false,
                                              true,  false, true,  false, true,  false};
        int whites = 0;
        for (int n = kLow; n <= kHigh; ++n)
            whites += kBlack[static_cast<std::size_t>(n % 12)] ? 0 : 1;
        const float kw = graph.plotW() / static_cast<float>(whites);
        const float kh = graph.plotH();
        std::array<bool, 128> live{};
        for (const auto& v : snap.voices)
            if (v.active && v.ampEnv > 0.02f && v.midiNote >= 0 && v.midiNote < 128)
                live[static_cast<std::size_t>(v.midiNote)] = true;
        const int slices = s != nullptr && mode == PlayMode::slice ? std::max(1, s->sliceCount) : 0;
        // Every key plays a slice, wrapped as the engine wraps it; the keys from C4 hold the first pass brightest.
        const auto sliceOf = [slices](int note) {
            const int i = note - kSliceBaseNote;
            return slices > 0 ? ((i % slices) + slices) % slices : -1;
        };
        const auto home = [slices](int note) { return note >= kSliceBaseNote && note < kSliceBaseNote + slices; };
        // White keys, then black keys over them.
        for (int pass = 0; pass < 2; ++pass) {
            int wi = 0;
            for (int n = kLow; n <= kHigh; ++n) {
                const bool black = kBlack[static_cast<std::size_t>(n % 12)];
                if (!black)
                    ++wi;
                if (black != (pass == 1))
                    continue;
                const float x = black ? graph.plotX() + static_cast<float>(wi) * kw - kw * 0.32f
                                      : graph.plotX() + static_cast<float>(wi - 1) * kw;
                const float w = black ? kw * 0.64f : kw - graph.px(1.0f);
                const float h = black ? kh * 0.6f : kh;
                const int slice = sliceOf(n);
                unsigned fill = black ? 0xff15161cu : t.inkA(0.10f);
                if (slice >= 0)
                    fill = home(n) ? withAlpha(sapphireLight(), black ? 0.45f : 0.22f)
                                   : withAlpha(sapphireLight(), black ? 0.22f : 0.09f);
                if (live[static_cast<std::size_t>(n)])
                    fill = withAlpha(sapphireLight(), 0.9f);
                canvas.setColor(fill);
                canvas.roundedRectangle(x, graph.plotY(), w, h, graph.px(2.0f));
                if (slice >= 0 && !black)
                    caps(canvas, ctx, std::to_string(slice + 1), x, graph.plotY() + kh - graph.px(14.0f),
                         graph.px(10.0f), home(n) ? 0.9f : 0.42f, 7.0f, visage::Font::kCenter, w);
                if (n % 12 == 0)
                    caps(canvas, ctx, midiNoteName(n), x, graph.plotY() + kh + graph.px(1.0f), graph.px(9.0f), 0.4f,
                         6.6f, visage::Font::kLeft, kw * 2.0f);
            }
        }
        std::string cap;
        if (slices > 0)
            cap = std::to_string(slices) + " SLICES FROM " + midiNoteName(kSliceBaseNote);
        else if (s != nullptr && mode == PlayMode::chromatic)
            cap = "CHROMATIC  \xc2\xb7  ROOT " + hba::kit::noteName(static_cast<float>(s->rootHz));
        else
            cap = hba::kit::capsText(choiceText(ctx, ParamId::playMode)) + "  \xc2\xb7  PITCH FROM THE KEY";
        hba::kit::drawCaption(canvas, graph, cap);
    };

    auto& glide = hba::kit::glideGraph(p, voicing(), kCentreX, 150.0f, kCentreW, 108.0f);
    glide.animate = [&ctx] { return ctx.model.sounding(); };

    p.valueAt(ParamId::drift, "DRIFT", 0, 0);
    p.valueAt(ParamId::motion, "MOTION", 1, 0);
    return page;
}

// ============================================================================
// 8. MOTION: the six modulators and the matrix.
// ============================================================================
const std::vector<std::string>& motionTabs() {
    static const std::vector<std::string> tabs{"L1", "L2", "L3", "L4", "F1", "F2", "MATRIX"};
    return tabs;
}

std::unique_ptr<Page> modPage(Context& ctx, int mod) {
    const auto field = [mod](ModField f) { return modParam(mod, f); };
    const std::string eyebrow = "MOTION  \xc2\xb7  " + hba::kit::capsText(modSourceInfo(modulatorSource(mod)).name);
    auto page = std::make_unique<Page>(ctx, eyebrow, [&ctx, field] {
        const auto mode = static_cast<ModMode>(std::lround(ctx.model.get(field(ModField::mode))));
        return mode == ModMode::oneShot ? std::string("Envelope") : choiceText(ctx, field(ModField::shape));
    });
    Page& p = *page;
    p.setTabs(
        motionTabs(), [&ctx] { return std::clamp(ctx.motionTab, 0, kMatrixTab); },
        [&ctx](int tab) { ctx.setMotion(tab); });
    p.toggle(field(ModField::on), "On");
    p.tokens(field(ModField::shape), nullptr, 11.0f, 11.0f);
    p.tokens(field(ModField::mode), "MODE", 11.0f, 11.0f);
    p.toggle(field(ModField::loop), "Loop to sustain");

    auto& follow = p.own<hba::kit::Chooser>(ctx, field(ModField::follow), "FOLLOW");
    auto& ratio = p.own<hba::kit::Chooser>(ctx, field(ModField::ratio), "RATIO");
    ratio.setRelevant([&ctx, field] { return std::lround(ctx.model.get(field(ModField::follow))) != 0; });
    p.onLayout = [&p, &follow, &ratio] {
        const float half = (kLeftW - 16.0f) * 0.5f;
        const float y = p.leftBottom() + p.px(2.0f);
        follow.setBounds(p.px(kLeftX), y, p.px(half), p.px(22.0f));
        ratio.setBounds(p.px(kLeftX + half + 16.0f), y, p.px(half), p.px(22.0f));
    };

    hba::kit::MotionValues values;
    values.length = static_cast<int>(field(ModField::rate));
    values.hz = static_cast<int>(field(ModField::hz));
    values.feel = static_cast<int>(field(ModField::feel));
    values.speed = static_cast<int>(field(ModField::speed));
    values.phase = static_cast<int>(field(ModField::phase));
    values.swing = static_cast<int>(field(ModField::swing));
    values.sustain = static_cast<int>(field(ModField::sustain));
    values.depth = static_cast<int>(field(ModField::depth));
    hba::kit::addMotionValues(p, mod, values);
    hba::kit::addMotion(p, mod);
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    p.setTabs(
        motionTabs(), [&ctx] { return std::clamp(ctx.motionTab, 0, kMatrixTab); },
        [&ctx](int tab) { ctx.setMotion(tab); });
    p.value(ParamId::motion, "MOTION", kLeftX, 110.0f, 200.0f);
    hba::kit::addMatrix(p, 176.0f);
    return page;
}

class Deck final : public hba::kit::DeckPages<Panel> {
  public:
    explicit Deck(Context& ctx) : DeckPages(ctx) {
        addPage(sourcePage(ctx));
        addPage(timePage(ctx));
        addPage(enginePage(ctx));
        addPage(converterPage(ctx));
        addPage(filterPage(ctx));
        addPage(envelopesPage(ctx));
        addPage(spacePage(ctx));
        addPage(voicingPage(ctx));
        for (int m = 0; m < kModCount; ++m)
            addPage(modPage(ctx, m));
        addPage(matrixPage(ctx));
        addPage(hba::kit::makeResponsesPage(ctx));
        addPage(makeLibrary(ctx));
        showInitialPage();
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        hline(canvas, 0.0f, 0.5f, width(), 1.0f, context_.theme.inkA(0.07f));
    }

  private:
    std::size_t wanted() const override {
        switch (context_.focus) {
        case Focus::motion:
            return static_cast<std::size_t>(kStationCount + std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
            return pageCount() - 1;
        default:
            return static_cast<std::size_t>(context_.focus);
        }
    }
};

} // namespace

Graph::Handle zPlaneHandle(Context& ctx) {
    Graph::Handle h;
    h.name = "Frequency \xc2\xb7 Morph";
    h.x = static_cast<int>(ParamId::zFreq);
    h.y = static_cast<int>(ParamId::zMorph);
    h.place = [&ctx](bool played) {
        const Params prm = played ? ctx.model.playedParams() : ctx.model.restParams();
        const zplane::Setting set = ctx.model.zSetting(prm, played);
        const float hz = static_cast<float>(zAnchorHz(set, ctx.model.filterRate()));
        return visage::Point{kFreqAxis.unit(hz), std::clamp(prm[ParamId::zMorph], 0.0f, 1.0f)};
    };
    h.pick = [&ctx](visage::Point u) {
        ctx.model.set(ParamId::zMorph, ctx.model.throughRoutes(ParamId::zMorph, std::clamp(u.y, 0.0f, 1.0f)));
        const zplane::Setting set = ctx.model.zSetting(ctx.model.restParams(), false);
        ctx.model.set(ParamId::zFreq, ctx.model.throughRoutes(
                                          ParamId::zFreq, zFreqForAnchor(set, static_cast<double>(kFreqAxis.value(u.x)),
                                                                         ctx.model.filterRate())));
    };

    return h;
}

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace vn::ui
