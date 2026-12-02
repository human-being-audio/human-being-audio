// SPDX-License-Identifier: AGPL-3.0-or-later
// The deck: the page of whatever is in focus. This file holds the deck itself and the pages for playing live (the
// Perform page with its Mood x Energy field), the parts (each part's notes as played, with its velocity and length
// as handles on them, and its other takes), the groove, and Motion (the modulators, the matrix, the responses).
#include "deck.h"
#include "score.h"

#include <hba/kit/graph.h>
#include <hba/kit/mapping.h>
#include <hba/kit/motion.h>

#include <visage/ui.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace lg::ui {

using hba::kit::Graph;
using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kPlotH;
using hba::kit::kPlotTop;
using hba::kit::kRightW;
using hba::kit::kRightX;
using hba::kit::kValuePitch;
using hba::kit::kValueTop;

// ---- Shared ---------------------------------------------------------------------------------------------

hba::kit::TextButton& ButtonRow::add(std::string label, std::function<void()> onClick, float designWidth) {
    buttons_.push_back(std::make_unique<hba::kit::TextButton>(ctx_, std::move(label), std::move(onClick), 11.0f));
    widths_.push_back(designWidth);
    addChild(buttons_.back().get());
    return *buttons_.back();
}

void ButtonRow::resized() {
    float x = 0.0f;
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        auto& b = *buttons_[i];
        const float w = widths_[i] > 0.0f ? ctx_.px(widths_[i])
                                          : (width() - ctx_.px(6.0f) * static_cast<float>(buttons_.size() - 1)) /
                                                static_cast<float>(buttons_.size());
        b.setBounds(x, 0.0f, w, height());
        x += w + ctx_.px(6.0f);
    }
}

int focusedSection(const Context& ctx) {
    if (ctx.item.isBridge())
        return -1;
    return validItem(ctx.song(), ctx.item) ? ctx.item.index : -1;
}

int focusedBridge(const Context& ctx) {
    if (!ctx.item.isBridge())
        return -1;
    return validItem(ctx.song(), ctx.item) ? ctx.item.index : -1;
}

namespace {

const char* voicingName(VoicingStyle v) {
    switch (v) {
    case VoicingStyle::close:
        return "Close";
    case VoicingStyle::drop2:
        return "Drop 2";
    case VoicingStyle::spread:
        return "Spread";
    case VoicingStyle::shell:
        return "Shell";
    case VoicingStyle::quartal:
        return "Quartal";
    case VoicingStyle::open:
        return "Open";
    }
    return "";
}

std::string partEyebrow(Role role) {
    std::string name = partName(role);
    for (auto& ch : name)
        ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return "PART  \xc2\xb7  " + name;
}

// ---------------------------------------------------------------------------------------------------------
// Perform: what the song plays with, live.

std::unique_ptr<Page> makePerform(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "PERFORM", [] { return std::string("Perform"); });
    Page& p = *page;
    p.setRole("Play it live: launch from the strip above, and steer the mood, the energy and the feel from here.");
    p.toggle(ParamId::audition, "Built-in sound");
    p.tokens(ParamId::voices, nullptr, 11.0f, 12.0f);
    p.toggle(ParamId::beat, "Click");
    p.toggle(ParamId::keyChords, "One-key chords (C4 to B5)");
    p.chooser(ParamId::role, "INSTANCE");

    // Mood across (the mode the song is written in), energy up (how open the voicings, how busy the parts).
    auto& g = p.display();
    g.setInsets(56.0f, 18.0f, 14.0f, 20.0f);
    auto h = hba::kit::handle(ctx.model, "Mood and energy", static_cast<int>(ParamId::mood),
                              static_cast<int>(ParamId::energy));
    g.addHandle(std::move(h));
    const auto keyMode = [&ctx] {
        const int s = focusedSection(ctx);
        const auto& sections = ctx.song().sections;
        return sections.empty() ? Mode::minor : sections[static_cast<std::size_t>(s >= 0 ? s : 0)].key.mode;
    };
    g.watch = [keyMode] { return static_cast<float>(keyMode() == Mode::major); };
    g.onPaint = [&ctx, keyMode](visage::Canvas& c, Graph& gr) {
        const auto& th = ctx.theme;
        const Mode mode = keyMode();
        // The modes across: where Mood changes which mode the parts are written in.
        int last = -2;
        float from = 0.0f;
        std::vector<std::pair<float, int>> bands; // start, mode index
        for (int i = 0; i <= 200; ++i) {
            const float m = static_cast<float>(i) / 200.0f;
            const int idx = moodModeIndex(mode, m);
            if (idx != last) {
                bands.push_back({m, idx});
                last = idx;
            }
        }
        for (std::size_t b = 0; b < bands.size(); ++b) {
            from = bands[b].first;
            const float to = b + 1 < bands.size() ? bands[b + 1].first : 1.0f;
            const float x0 = gr.toX(from), x1 = gr.toX(to);
            if (b % 2 == 1) {
                c.setColor(th.inkA(0.025f));
                c.rectangle(x0, gr.plotY(), x1 - x0, gr.plotH());
            }
            if (b > 0)
                vline(c, x0, gr.plotY(), gr.plotH(), std::max(1.0f, ctx.px(0.8f)), th.inkA(0.08f));
            const int idx = bands[b].second;
            const std::string name =
                idx < 0 ? std::string() : std::string(kMoodModeNames[static_cast<std::size_t>(idx)]);
            const std::string label = idx < 0 ? std::string("Key") : name;
            if (capsWidth(ctx, label, 8.0f) + ctx.px(4.0f) <= x1 - x0)
                caps(c, ctx, label, x0, gr.plotY() + gr.plotH() + ctx.px(4.0f), ctx.px(12.0f), 0.45f, 8.0f,
                     visage::Font::kCenter, x1 - x0);
        }
        // The voicings up: where Energy changes how the chords are spread (the generator's own thresholds).
        float bandFrom = 0.0f;
        VoicingStyle style = energyVoicing(0.0f);
        for (int i = 1; i <= 201; ++i) {
            const float e = std::min(1.0f, static_cast<float>(i) / 200.0f);
            const VoicingStyle now = energyVoicing(e);
            if (now == style && i <= 200)
                continue;
            const float y0 = gr.toY(bandFrom), y1 = gr.toY(i <= 200 ? e : 1.0f);
            if (bandFrom > 0.0f)
                hline(c, gr.plotX(), y0, gr.plotW(), std::max(1.0f, ctx.px(0.8f)), th.inkA(0.08f));
            caps(c, ctx, voicingName(style), 0.0f, y1, y0 - y1, 0.45f, 8.0f, visage::Font::kLeft, gr.plotX());
            bandFrom = e;
            style = now;
        }
        caps(c, ctx, "Darker", gr.plotX(), 0.0f, ctx.px(14.0f), 0.32f, 8.0f);
        caps(c, ctx, "Brighter", gr.plotX(), 0.0f, ctx.px(14.0f), 0.32f, 8.0f, visage::Font::kRight, gr.plotW());
        // The energy line through the field: sparser below the middle, busier above.
        hline(c, gr.plotX(), gr.toY(0.55f), gr.plotW(), std::max(1.0f, ctx.px(1.0f)), th.accentA(0.18f));
    };
    g.describe = [keyMode](visage::Point u) {
        const int idx = moodModeIndex(keyMode(), std::clamp(u.x, 0.0f, 1.0f));
        const float e = std::clamp(u.y, 0.0f, 1.0f);
        std::string out =
            idx < 0 ? std::string("As the key") : std::string(kMoodModeNames[static_cast<std::size_t>(idx)]);
        std::string voicing = voicingName(energyVoicing(e));
        for (auto& ch : voicing)
            ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        out += ", " + voicing + " voicings, parts ";
        out += std::abs(e - 0.55f) <= 0.02f ? "as written" : (e > 0.55f ? "busier" : "sparser");
        return out;
    };
    p.valueAt(ParamId::swing, "SWING", 0, 0);
    p.valueAt(ParamId::strum, "STRUM", 1, 0);
    p.valueAt(ParamId::humanize, "HUMANIZE", 0, 1);
    p.valueAt(ParamId::tempo, "TEMPO", 1, 1);
    // A new idea for every unlocked part at once, at a chosen boldness.
    auto& ideas = p.own<ButtonRow>(ctx);
    for (int m = 0; m < 3; ++m) {
        const auto mutation = static_cast<Mutation>(m);
        ideas.add(m == 0   ? "Nudge"
                  : m == 1 ? "Twist"
                           : "Rewrite",
                  [&ctx, mutation] {
                      const ItemRef item = ctx.item;
                      ctx.edit([item, mutation](Document& d) { d.globalMutate(item, mutation); });
                  });
    }
    p.place(ideas, kRightX, kValueTop + 2.0f * kValuePitch + 22.0f, kRightW, 26.0f);
    p.onDraw = [&p, &ctx](visage::Canvas& c) {
        caps(c, ctx, "A new idea, every part", p.px(kRightX), p.px(kValueTop + 2.0f * kValuePitch + 4.0f), p.px(14.0f),
             0.45f, 8.5f);
    };
    return page;
}

// ---------------------------------------------------------------------------------------------------------
// A part: its style and register on the left; its notes as played in the centre, where its velocity and length
// are handles on its first note; its values and its other takes on the right.

// The other takes of a part, kept until the song changes.
class Takes final : public visage::Frame, public Live {
  public:
    Takes(Context& ctx, Role role) : ctx_(ctx), role_(role) { ctx_.live.push_back(this); }
    ~Takes() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (!isDrawing())
            return;
        // Takes are written notes: they change with the written song, not with how it plays.
        const std::uint64_t k = ctx_.doc().patternRevision() * 31u + static_cast<std::uint64_t>(ctx_.item.index) * 7u +
                                (ctx_.item.isBridge() ? 3u : 0u);
        if (k != built_) {
            built_ = k;
            takes_.clear();
            for (int t = 1; t <= 4; ++t)
                takes_.push_back(ctx_.doc().previewTake(ctx_.item, role_, t));
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& th = ctx_.theme;
        const float gap = ctx_.px(8.0f);
        const float w = (width() - gap * 3.0f) / 4.0f, h = height();
        for (std::size_t t = 0; t < takes_.size(); ++t) {
            const float x = static_cast<float>(t) * (w + gap);
            const bool hot = hover_ == static_cast<int>(t);
            canvas.setColor(th.inkA(hot ? 0.09f : 0.04f));
            canvas.roundedRectangle(x, 0.0f, w, h, ctx_.px(4.0f));
            int lo = 127, hi = 0;
            for (const auto& n : takes_[t].notes)
                if (n.role == role_) {
                    lo = std::min(lo, n.pitch);
                    hi = std::max(hi, n.pitch);
                }
            if (lo > hi)
                continue;
            const float total = static_cast<float>(std::max(1, takes_[t].totalSteps()));
            const float rows = static_cast<float>(std::max(8, hi - lo + 2));
            canvas.setColor(hot ? th.accentA(0.9f) : th.inkA(0.6f));
            for (const auto& n : takes_[t].notes) {
                if (n.role != role_)
                    continue;
                const float nx = x + ctx_.px(3.0f) + n.start / total * (w - ctx_.px(6.0f));
                const float nw = std::max(ctx_.px(1.5f), n.dur / total * (w - ctx_.px(6.0f)) - ctx_.px(0.5f));
                const float ny = ctx_.px(3.0f) + (static_cast<float>(hi + 1 - n.pitch) / rows) * (h - ctx_.px(6.0f));
                canvas.rectangle(nx, ny, nw, std::max(ctx_.px(1.5f), (h - ctx_.px(6.0f)) / rows));
            }
        }
        if (!said_.empty()) // over the page, above the tiles: the frame lets it draw past its top
            hba::kit::drawDescription(canvas, ctx_, said_, saidAt_.x, std::max(saidAt_.y, ctx_.px(30.0f)), width());
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int t = at(e.position.x);
        if (t < 0)
            return;
        const Role role = role_;
        ctx_.edit([role, t](Document& d) { d.applyTake(role, t + 1); });
    }
    void mouseMove(const visage::MouseEvent& e) override {
        const int t = at(e.position.x);
        if (t != hover_) {
            hover_ = t;
            setCursorStyle(t >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
        said_ = t >= 0 ? "Take " + std::to_string(t + 1) + ": the same style, another rhythm and line. Click to use it"
                       : std::string();
        saidAt_ = e.position;
        redraw();
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        said_.clear();
        redraw();
    }

  private:
    std::string said_;
    visage::Point saidAt_{};
    int at(float x) const {
        const float gap = ctx_.px(8.0f), w = (width() - gap * 3.0f) / 4.0f;
        const int t = static_cast<int>(x / (w + gap));
        return t >= 0 && t < static_cast<int>(takes_.size()) && x - static_cast<float>(t) * (w + gap) <= w ? t : -1;
    }

    Context& ctx_;
    Role role_;
    std::vector<Pattern> takes_;
    std::uint64_t built_ = ~0ull;
    int hover_ = -1;
};

std::string roleLine(Role role) {
    switch (role) {
    case Role::chords:
        return "The chords as a part: their rhythm (the style), how busy and how high, and how each note is played.";
    case Role::bass:
        return "The bass under the chords: its pattern, how busy and how low, and how each note is played.";
    case Role::melody:
        return "The tune on top, grown from a motif. Click one of its notes above to pin it; new takes grow round it.";
    case Role::arp:
        return "A counter-line or arpeggio between the chords and the tune: its pattern, rate and register.";
    default:
        return {};
    }
}

std::unique_ptr<Page> makePart(Context& ctx, Role role) {
    auto page = std::make_unique<Page>(ctx, partEyebrow(role), [role] { return partName(role); });
    Page& p = *page;
    p.setRole(roleLine(role));
    const int r = static_cast<int>(role);
    p.chooser(partParam(r, PartField::style), "STYLE");
    p.tokens(partParam(r, PartField::reg), "REGISTER", 11.0f, 12.0f);
    auto& rate = p.tokens(partParam(r, PartField::rate), "RATE", 11.0f, 12.0f);
    rate.setRelevant([&ctx, role] { return rateApplies(role, ctx.song().part(role).style); });

    // The part's notes as played, with each note's velocity as a stem under it.
    auto& g = p.display();
    g.setInsets(10.0f, 14.0f, 10.0f, 6.0f);
    constexpr float kStemTop = 0.24f; // the stems take the bottom of the plot, the roll the rest
    const int velocity = static_cast<int>(partParam(r, PartField::velocity));
    const int length = static_cast<int>(partParam(r, PartField::length));
    // The first note the part plays in the item: velocity and length are handles on it.
    struct Ref {
        bool ok = false;
        float on = 0.0f, writtenDur = 1.0f, playedDur = 1.0f;
        int writtenVel = 100, vel = 100, pitch = 60;
        int total = 64;
    };
    const auto ref = [&ctx, role]() {
        Ref out;
        const auto& notes = scoreOf(ctx).notes(ctx, ctx.item);
        out.total = std::max(1, shownPattern(ctx, ctx.item).totalSteps());
        for (const auto& n : notes) {
            if (n.role != role)
                continue;
            out = {true,    n.on,     n.writtenOff - n.writtenOn, n.off - n.on, n.writtenVelocity, n.velocity,
                   n.pitch, out.total};
            break;
        }
        return out;
    };
    hba::kit::Graph::Handle lenHandle = hba::kit::handle(ctx.model, "Length", length, -1);
    lenHandle.place = [ref](bool) {
        const Ref rf = ref();
        if (!rf.ok)
            return visage::Point(0.5f, 0.6f);
        return visage::Point(std::clamp((rf.on + rf.playedDur) / static_cast<float>(rf.total), 0.0f, 1.0f), 0.62f);
    };
    lenHandle.pick = [&ctx, ref, length](visage::Point u) {
        const Ref rf = ref();
        if (!rf.ok || rf.writtenDur <= 0.0f)
            return;
        const float scale = (u.x * static_cast<float>(rf.total) - rf.on) / rf.writtenDur;
        ctx.model.set(length, scale);
    };
    g.addHandle(std::move(lenHandle));
    hba::kit::Graph::Handle velHandle = hba::kit::handle(ctx.model, "Velocity", -1, velocity);
    velHandle.place = [ref](bool) {
        const Ref rf = ref();
        if (!rf.ok)
            return visage::Point(0.05f, kStemTop * 0.5f);
        const float x = std::clamp(rf.on / static_cast<float>(rf.total), 0.0f, 1.0f);
        return visage::Point(x, kStemTop * static_cast<float>(rf.vel) / 127.0f);
    };
    velHandle.pick = [&ctx, ref, velocity](visage::Point u) {
        const Ref rf = ref();
        if (!rf.ok || rf.writtenVel <= 0)
            return;
        ctx.model.set(velocity, std::clamp(u.y / kStemTop, 0.0f, 1.0f) * 127.0f / static_cast<float>(rf.writtenVel));
    };
    g.addHandle(std::move(velHandle));
    g.watch = [&ctx] { return static_cast<float>(scoreOf(ctx).key(ctx, ctx.item) % 100003); };
    g.onPaint = [&ctx, role](visage::Canvas& c, Graph& gr) {
        const auto& th = ctx.theme;
        const auto& notes = scoreOf(ctx).notes(ctx, ctx.item);
        const int total = std::max(1, shownPattern(ctx, ctx.item).totalSteps());
        const auto [lo0, hi0] = scoreOf(ctx).range(ctx, ctx.item, role);
        const int lo = lo0 - 2, hi = std::max(hi0 + 2, lo + 14);
        const float rollY0 = kStemTop + 0.06f;
        const float rows = static_cast<float>(hi - lo + 1);
        const auto ux = [&](float step) { return gr.toX(step / static_cast<float>(total)); };
        const auto uy = [&](int pitch) {
            return gr.toY(rollY0 + (1.0f - rollY0) * (static_cast<float>(pitch - lo) + 0.5f) / rows);
        };
        // Bars, beats, and the octaves' Cs.
        for (int st = 0; st <= total; st += 4)
            vline(c, ux(static_cast<float>(st)), gr.plotY(), gr.plotH(), std::max(1.0f, ctx.px(0.8f)),
                  th.inkA(st % 16 == 0 ? 0.08f : 0.03f));
        for (int pc = lo; pc <= hi; ++pc)
            if (mod12(pc) == 0) {
                hline(c, gr.plotX(), uy(pc), gr.plotW(), std::max(1.0f, ctx.px(0.6f)), th.inkA(0.05f));
                caps(c, ctx, "C" + std::to_string(pc / 12 - 1), gr.plotX() + ctx.px(2.0f), uy(pc) - ctx.px(11.0f),
                     ctx.px(10.0f), 0.3f, 7.5f);
            }
        hline(c, gr.plotX(), gr.toY(kStemTop), gr.plotW(), std::max(1.0f, ctx.px(0.8f)), th.inkA(0.1f));
        caps(c, ctx, "Velocity", gr.plotX(), gr.toY(kStemTop) + ctx.px(2.0f), ctx.px(10.0f), 0.3f, 7.5f,
             visage::Font::kRight, gr.plotW() - ctx.px(2.0f));
        const float rowH = std::max(ctx.px(2.5f), gr.plotH() * (1.0f - rollY0) / rows - ctx.px(1.0f));
        for (const auto& n : notes) {
            if (n.role != role)
                continue;
            if (n.moved()) {
                c.setColor(th.inkA(0.14f));
                c.roundedRectangleBorder(ux(n.writtenOn), uy(n.writtenPitch) - rowH * 0.5f,
                                         std::max(ctx.px(2.0f), ux(n.writtenOff) - ux(n.writtenOn) - ctx.px(1.0f)),
                                         rowH, ctx.px(1.5f), std::max(1.0f, ctx.px(0.7f)));
            }
            const float x0 = ux(n.on), w = std::max(ctx.px(2.0f), ux(n.off) - x0 - ctx.px(1.0f));
            if (n.velocity <= 0) {
                c.setColor(th.inkA(0.18f));
                c.roundedRectangleBorder(x0, uy(n.pitch) - rowH * 0.5f, w, rowH, ctx.px(1.5f),
                                         std::max(1.0f, ctx.px(0.7f)));
                continue;
            }
            const float v = static_cast<float>(n.velocity) / 127.0f;
            c.setColor(th.accentA(0.35f + 0.65f * v));
            c.roundedRectangle(x0, uy(n.pitch) - rowH * 0.5f, w, rowH, ctx.px(1.5f));
            if (n.pinned) {
                c.setColor(th.ink);
                c.roundedRectangleBorder(x0 - ctx.px(1.5f), uy(n.pitch) - rowH * 0.5f - ctx.px(1.5f), w + ctx.px(3.0f),
                                         rowH + ctx.px(3.0f), ctx.px(2.5f), std::max(1.0f, ctx.px(1.0f)));
            }
            // Its stem: how hard it is sent, as MIDI velocity.
            const float sy = gr.toY(kStemTop * v);
            c.setColor(th.inkA(0.5f));
            c.rectangle(x0, sy, std::max(1.0f, ctx.px(1.2f)), gr.toY(0.0f) - sy);
            c.circle(x0 - ctx.px(1.5f), sy - ctx.px(1.5f), ctx.px(3.0f));
        }
        const auto& t = ctx.model.telemetry();
        if (t.playing && t.performance.item == ctx.item) {
            const float x = ux(t.stepInItem);
            c.setColor(th.accentA(0.9f));
            c.rectangle(x - ctx.px(0.6f), gr.plotY(), ctx.px(1.2f), gr.plotH());
        }
    };
    g.describe = [&ctx, role](visage::Point u) -> std::string {
        const int total = std::max(1, shownPattern(ctx, ctx.item).totalSteps());
        const float step = u.x * static_cast<float>(total);
        for (const auto& n : scoreOf(ctx).notes(ctx, ctx.item))
            if (n.role == role && step >= n.on && step <= std::max(n.off, n.on + 0.5f)) {
                char out[96];
                std::snprintf(out, sizeof out, "Velocity %d (written %d)  \xc2\xb7  %.2f beats (written %.2f)",
                              n.velocity, n.writtenVelocity, static_cast<double>(n.off - n.on) / 4.0,
                              static_cast<double>(n.writtenOff - n.writtenOn) / 4.0);
                return out;
            }
        return u.y < kStemTop ? std::string("Each stem: how hard the note is sent") : std::string();
    };
    p.valueAt(partParam(r, PartField::velocity), "VELOCITY", 0, 0);
    p.valueAt(partParam(r, PartField::length), "LENGTH", 1, 0);
    p.valueAt(partParam(r, PartField::octave), "OCTAVE", 0, 1);
    p.valueAt(partParam(r, PartField::density), "DENSITY", 1, 1);
    if (role == Role::chords)
        p.valueAt(ParamId::strum, "STRUM", 0, 2);
    // Mute, solo and keep (a kept part is left alone when every part gets a new idea).
    auto& flags = p.own<ButtonRow>(ctx);
    auto& mute = flags.add("Mute", [&ctx, role] { ctx.edit([role](Document& d) { d.toggleMute(role); }); });
    auto& solo = flags.add("Solo", [&ctx, role] { ctx.edit([role](Document& d) { d.toggleSolo(role); }); });
    auto& keep = flags.add("Keep", [&ctx, role] { ctx.edit([role](Document& d) { d.togglePartLock(role); }); });
    // The part's own trick: the arp yields to the tune (hocket), the tune moves against the bass (contrary), and
    // the melody can be drawn as a contour on the stage.
    hba::kit::TextButton* trick = nullptr;
    if (role == Role::arp)
        trick = &flags.add("Hocket", [&ctx] { ctx.edit([](Document& d) { d.toggleHocketArp(); }); });
    else if (role == Role::melody)
        trick = &flags.add("Contrary", [&ctx] { ctx.edit([](Document& d) { d.toggleContraryMotion(); }); });
    hba::kit::TextButton* draw = nullptr;
    if (role == Role::melody)
        draw = &flags.add("Draw", [&ctx] {
            ctx.pencil = !ctx.pencil;
            ctx.changed();
        });
    // Its MIDI channel (a leader's; a follower plays its part on channel 1).
    auto& channel = flags.add("Ch", [] {});
    channel.setOnClick([&ctx, role, &channel] {
        visage::PopupMenu m;
        const int now = ctx.song().part(role).midiChannel;
        m.addOption(100, "Default (channel " + std::to_string(static_cast<int>(role) + 1) + ")").select(now == 0);
        for (int ch = 1; ch <= 16; ++ch)
            m.addOption(ch, "Channel " + std::to_string(ch)).select(now == ch);
        m.onSelection() = [&ctx, role](int option) {
            const int ch = option == 100 ? 0 : option;
            ctx.edit([role, ch](Document& d) { d.setMidiChannel(role, ch); });
        };
        m.show(&channel, visage::Point(0.0f, channel.height()));
    });
    const float flagsX = role == Role::chords ? kRightX + 150.0f : kRightX;
    p.place(flags, flagsX, kValueTop + 2.0f * kValuePitch + 12.0f, kRightX + kRightW - flagsX, 22.0f);
    // New takes: three boldnesses of a fresh take, and four ready-made ones to click.
    auto& moves = p.own<ButtonRow>(ctx);
    for (int m = 0; m < 3; ++m) {
        const auto mutation = static_cast<Mutation>(m);
        moves.add(m == 0   ? "Nudge"
                  : m == 1 ? "Twist"
                           : "Rewrite",
                  [&ctx, role, mutation] {
                      const ItemRef item = ctx.item;
                      ctx.edit([role, mutation, item](Document& d) { d.mutate(role, mutation, item); });
                  });
    }
    p.place(moves, kRightX + 80.0f, kValueTop + 3.0f * kValuePitch - 12.0f, kRightW - 80.0f, 22.0f);
    auto& takes = p.own<Takes>(ctx, role);
    p.place(takes, kRightX, kValueTop + 3.0f * kValuePitch + 16.0f, kRightW, 44.0f);
    p.onTick = [&ctx, role, &mute, &solo, &keep, trick, draw, &channel] {
        const auto& song = ctx.song();
        const auto& part = song.part(role);
        mute.setActive(part.mute);
        solo.setActive(part.solo);
        keep.setActive(part.locked);
        if (trick != nullptr)
            trick->setActive(role == Role::arp ? song.hocketArp : song.contraryMotion);
        if (draw != nullptr)
            draw->setActive(ctx.pencil);
        channel.setLabel("Ch " + std::to_string(song.channelFor(role)));
        return false;
    };
    p.onDraw = [&p, &ctx](visage::Canvas& c) {
        caps(c, ctx, "New take", p.px(kRightX), p.px(kValueTop + 3.0f * kValuePitch - 8.0f), p.px(14.0f), 0.45f, 8.5f);
    };
    return page;
}

// ---------------------------------------------------------------------------------------------------------
// The groove: a cell on any sixteenth, and the swing every part plays with.

class GrooveGrid final : public visage::Frame, public Live {
  public:
    explicit GrooveGrid(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~GrooveGrid() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (!isDrawing())
            return;
        const auto& t = ctx_.model.telemetry();
        const float k = static_cast<float>(ctx_.doc().revision() % 100003) +
                        static_cast<float>(ctx_.revision % 997) * 0.3f +
                        (t.playing && t.performance.item == ctx_.item ? t.stepInItem : -1.0f) * 0.01f +
                        ctx_.model.played(static_cast<int>(ParamId::swing)) + static_cast<float>(hover_) * 0.07f;
        if (k != drawn_) {
            drawn_ = k;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& th = ctx_.theme;
        const Pattern& pattern = shownPattern(ctx_, ctx_.item);
        const int total = std::max(1, pattern.totalSteps());
        const int bars = std::max(1, total / 16);
        const float pitch = std::min(ctx_.px(46.0f), height() / static_cast<float>(bars));
        const float rowH = pitch - ctx_.px(6.0f);
        const float labelW = ctx_.px(20.0f);
        const float cell = (width() - labelW) / 16.0f;
        const float swing = ctx_.model.played(static_cast<int>(ParamId::swing));
        const auto& t = ctx_.model.telemetry();
        for (int b = 0; b < bars; ++b) {
            const float y = static_cast<float>(b) * pitch;
            for (int s = 0; s < 16; ++s) {
                const int step = b * 16 + s;
                const float x = labelW + static_cast<float>(s) * cell;
                const auto it = pattern.cells.find(step);
                const Stutter st = it == pattern.cells.end() ? Stutter::none : it->second;
                const bool now = t.playing && t.performance.item == ctx_.item && static_cast<int>(t.stepInItem) == step;
                const bool hot = hover_ == step;
                canvas.setColor(st == Stutter::none ? th.inkA(hot ? 0.08f : (s % 4 == 0 ? 0.055f : 0.03f))
                                                    : th.accentA(st == Stutter::gate ? 0.18f : 0.32f));
                canvas.roundedRectangle(x + ctx_.px(1.5f), y, cell - ctx_.px(3.0f), rowH, ctx_.px(3.0f));
                if (now) {
                    canvas.setColor(th.inkA(0.5f));
                    canvas.roundedRectangleBorder(x + ctx_.px(1.5f), y, cell - ctx_.px(3.0f), rowH, ctx_.px(3.0f),
                                                  std::max(1.0f, ctx_.px(1.0f)));
                }
                if (st != Stutter::none)
                    caps(canvas, ctx_, std::string(grooveLabel(st)), x, y, rowH, 0.9f, 7.5f, visage::Font::kCenter,
                         cell);
            }
            // Where the swing puts each sixteenth: a tick at its played place (lg::playNote reads a written time
            // through laneSwingUnwarp) under the cell it is written on.
            for (int s = 0; s < 16; ++s) {
                const double played = hba::dsp::laneSwingUnwarp(static_cast<double>(s) * 0.25, swing) * 4.0;
                const float x = labelW + static_cast<float>(played) * cell + cell * 0.5f;
                canvas.setColor(s % 2 == 1 && swing > 0.5f ? th.accentA(0.85f) : th.inkA(0.3f));
                canvas.rectangle(x - ctx_.px(0.6f), y + rowH - ctx_.px(5.0f), ctx_.px(1.2f), ctx_.px(5.0f));
            }
            caps(canvas, ctx_, std::to_string(b + 1), 0.0f, y, rowH, 0.4f, 8.5f, visage::Font::kLeft, labelW);
        }
        if (!said_.empty())
            hba::kit::drawDescription(canvas, ctx_, said_, saidAt_.x, saidAt_.y, width());
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int step = stepAt(e.position);
        if (step < 0)
            return;
        const ItemRef item = ctx_.item;
        if (e.shouldTriggerPopup()) {
            visage::PopupMenu m;
            const std::array<Stutter, 6> kinds{Stutter::none, Stutter::accent, Stutter::gate,
                                               Stutter::fill, Stutter::r32,    Stutter::r64};
            for (std::size_t i = 0; i < kinds.size(); ++i)
                m.addOption(static_cast<int>(i) + 1,
                            i == 0 ? std::string("Clear") : std::string(grooveLabel(kinds[i])));
            m.onSelection() = [this, item, step, kinds](int option) {
                const Stutter s = kinds[static_cast<std::size_t>(std::clamp(option - 1, 0, 5))];
                ctx_.edit([item, step, s](Document& d) { d.setGrooveCell(item, step, s); });
            };
            m.show(this, e.position);
            return;
        }
        ctx_.edit([item, step](Document& d) { d.cycleStutter(item, step); });
    }
    void mouseMove(const visage::MouseEvent& e) override {
        const int step = stepAt(e.position);
        std::string said;
        if (step >= 0) {
            const auto& cells = shownPattern(ctx_, ctx_.item).cells;
            const auto it = cells.find(step);
            const Stutter st = it == cells.end() ? Stutter::none : it->second;
            said = "Bar " + std::to_string(step / 16 + 1) + ", sixteenth " + std::to_string(step % 16 + 1) + ": " +
                   (st == Stutter::none ? std::string("as played") : std::string(grooveLabel(st))) +
                   "  \xc2\xb7  click to change, right-click to pick";
        }
        if (step != hover_ || said != said_) {
            hover_ = step;
            said_ = std::move(said);
            saidAt_ = e.position;
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        said_.clear();
        redraw();
    }

  private:
    std::string said_;
    visage::Point saidAt_{};
    int stepAt(visage::Point p) const {
        const int total = std::max(1, shownPattern(ctx_, ctx_.item).totalSteps());
        const int bars = std::max(1, total / 16);
        const float pitch = std::min(ctx_.px(46.0f), height() / static_cast<float>(bars));
        const float labelW = ctx_.px(20.0f);
        const int b = static_cast<int>(p.y / pitch),
                  s = static_cast<int>((p.x - labelW) / ((width() - labelW) / 16.0f));
        if (p.x < labelW)
            return -1;
        return b >= 0 && b < bars && s >= 0 && s < 16 ? b * 16 + s : -1;
    }

    Context& ctx_;
    int hover_ = -1;
    float drawn_ = -1.0f;
};

std::unique_ptr<Page> makeGroove(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "GROOVE", [] { return std::string("Groove"); });
    Page& p = *page;
    p.setRole("Accents, rests, fills and rolls on any sixteenth, and the swing every part plays with.");
    auto& parts = p.own<ButtonRow>(ctx);
    std::array<hba::kit::TextButton*, 4> partButtons{};
    for (int r = 0; r < kRoleCount; ++r) {
        const auto role = static_cast<Role>(r);
        partButtons[static_cast<std::size_t>(r)] =
            &parts.add(partName(role), [&ctx, role] { ctx.edit([role](Document& d) { d.toggleGrooveRole(role); }); });
    }
    p.leftFrame(parts, 24.0f, "ACTS ON");
    p.choices([] { return std::vector<std::string>{"Pocket", "Breaks", "Drop", "Fill", "Clear"}; }, [] { return -1; },
              [&ctx](int i) {
                  const ItemRef item = ctx.item;
                  if (i == 4)
                      ctx.edit([item](Document& d) { d.clearGroove(item); });
                  else
                      ctx.edit([item, i](Document& d) { d.applyGroovePreset(item, i); });
              },
              "PATTERNS", 11.0f, 12.0f);
    p.choices([] { return std::vector<std::string>{"Off", "Duck", "Lock"}; },
              [&ctx] { return static_cast<int>(ctx.song().kickMode); },
              [&ctx](int i) { ctx.edit([i](Document& d) { d.setKickMode(static_cast<KickMode>(i)); }); }, "KICK", 11.0f,
              12.0f);
    auto& grid = p.own<GrooveGrid>(ctx);
    p.place(grid, kCentreX, 22.0f, kCentreW, 240.0f);
    p.valueAt(ParamId::swing, "SWING", 0, 0);
    p.valueAt(ParamId::humanize, "HUMANIZE", 1, 0);
    p.onTick = [&ctx, partButtons] {
        for (int r = 0; r < kRoleCount; ++r)
            partButtons[static_cast<std::size_t>(r)]->setActive(ctx.song().grooveAffects(static_cast<Role>(r)));
        return false;
    };
    p.onDraw = [&p, &ctx](visage::Canvas& c) {
        const std::string kick =
            ctx.model.sidechainActive() ? "Kick: listening to the sidechain" : "Kick: from the song (no sidechain)";
        text(c, ctx, kick, p.px(kRightX), p.px(kValueTop + kValuePitch + 8.0f), p.px(kRightW), p.px(16.0f), 10.5f,
             0.45f);
        text(c, ctx, "Ticks under each row: where the swing puts each sixteenth.", p.px(kRightX),
             p.px(kValueTop + kValuePitch + 28.0f), p.px(kRightW), p.px(16.0f), 10.5f, 0.45f);
    };
    return page;
}

// ---------------------------------------------------------------------------------------------------------
// Motion: the two modulators, the matrix, the responses.

std::unique_ptr<Page> makeMotion(Context& ctx, int m) {
    const auto field = [m](MotionField f) { return motionParam(m, f); };
    const std::string name = "Motion " + std::to_string(m + 1);
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  " + std::string(m == 0 ? "1" : "2"), [&ctx, field] {
        return hba::kit::choiceName(ctx, static_cast<int>(field(MotionField::shape)));
    });
    Page& p = *page;
    p.setRole("A shape that moves over bars: route it to a part's velocity, length or octave for builds and swells.");
    p.tokens(field(MotionField::shape), nullptr, 11.0f, 11.0f);
    p.tokens(field(MotionField::mode), "CLOCK", 11.0f, 11.0f);
    hba::kit::MotionValues values;
    values.length = static_cast<int>(field(MotionField::length));
    values.feel = static_cast<int>(field(MotionField::feel));
    values.speed = static_cast<int>(field(MotionField::speed));
    values.phase = static_cast<int>(field(MotionField::phase));
    values.swing = static_cast<int>(field(MotionField::swing));
    values.depth = static_cast<int>(field(MotionField::depth));
    hba::kit::addMotionValues(p, m, values);
    hba::kit::addMotion(p, m); // last: its browser draws over the page
    return page;
}

// ---------------------------------------------------------------------------------------------------------

class Deck final : public Panel {
  public:
    explicit Deck(Context& ctx) : Panel(ctx) {
        pages_.push_back(performPage(ctx));
        pages_.push_back(sectionPage(ctx));
        pages_.push_back(bridgePage(ctx));
        pages_.push_back(harmonyPage(ctx));
        for (int r = 0; r < kRoleCount; ++r)
            pages_.push_back(partPage(ctx, static_cast<Role>(r)));
        pages_.push_back(groovePage(ctx));
        for (int m = 0; m < kMotionCount; ++m)
            pages_.push_back(motionPage(ctx, m));
        pages_.push_back(matrixPage(ctx));
        pages_.push_back(responsesPage(ctx));
        pages_.push_back(makeLibrary(ctx));
        for (auto& page : pages_) {
            addChild(page.get());
            page->setVisible(false);
        }
        current_ = wanted();
        pages_[current_]->setVisible(true);
        reveal_.snap(1.0f);
    }

    void resized() override { place(); }

    void tick() override {
        const std::size_t want = wanted();
        if (want != current_) {
            pages_[current_]->setVisible(false);
            pages_[current_]->setAlphaTransparency(1.0f);
            current_ = want;
            pages_[current_]->setVisible(true);
            reveal_.snap(0.0f);
            reveal_.target = 1.0f;
            place();
        }
        if (reveal_.step(context_.dt, 0.07f)) {
            place();
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(context_.theme.bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        hline(canvas, 0.0f, 0.5f, width(), 1.0f, context_.theme.inkA(0.07f));
    }

  private:
    std::size_t wanted() const {
        constexpr std::size_t kMotionFirst = 4 + kRoleCount + 1;
        switch (context_.focus) {
        case Focus::perform:
            return 0;
        case Focus::section:
            return context_.item.isBridge() ? 2 : 1;
        case Focus::bridge:
            return context_.item.isBridge() ? 2 : 1;
        case Focus::harmony:
            return 3;
        case Focus::groove:
            return 4 + kRoleCount;
        case Focus::motion:
            return kMotionFirst + static_cast<std::size_t>(std::clamp(context_.motionTab, 0, kResponsesTab));
        case Focus::library:
            return pages_.size() - 1;
        default:
            return 4 + static_cast<std::size_t>(focusRole(context_.focus));
        }
    }

    // The incoming page rises a few pixels as it fades in.
    void place() {
        const float t = hba::kit::smoothstep(reveal_.value);
        auto& page = *pages_[current_];
        page.setBounds(0.0f, (1.0f - t) * px(10.0f), width(), height());
        page.setAlphaTransparency(reveal_.value >= 1.0f ? 1.0f : t);
    }

    std::vector<std::unique_ptr<visage::Frame>> pages_;
    std::size_t current_ = 0;
    Smooth reveal_;
};

} // namespace

std::unique_ptr<Page> performPage(Context& ctx) { return makePerform(ctx); }
std::unique_ptr<Page> partPage(Context& ctx, Role role) { return makePart(ctx, role); }
std::unique_ptr<Page> groovePage(Context& ctx) { return makeGroove(ctx); }
std::unique_ptr<Page> motionPage(Context& ctx, int motion) { return makeMotion(ctx, motion); }

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    p.setRole("Every route from a source (a macro, a Motion shape, the phrase) to what a part plays, read at each "
              "note.");
    hba::kit::addMatrix(p, 150.0f);
    return page;
}

std::unique_ptr<Page> responsesPage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  RESPONSES", [&ctx] { return hba::kit::mappingTitle(ctx); });
    Page& p = *page;
    auto* editor = p.adopt(hba::kit::makeMappingEditor(ctx));
    p.onLayout = [&p, editor] { editor->setBounds(0.0f, 0.0f, p.width(), p.height()); };
    return page;
}

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }

} // namespace lg::ui
