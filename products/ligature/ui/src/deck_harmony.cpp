// SPDX-License-Identifier: AGPL-3.0-or-later
// The selected chord: how it is voiced on the left, every chord that could take its place in the centre (the key's
// own chords nearest, borrowed and secondary ones next, outside moves on the rim; click one and it plays and takes
// over), and its notes on a keyboard on the right, with the notes it keeps from the chord before.
#include "deck.h"
#include "score.h"

#include <hba/kit/graph.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace lg::ui {

using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kRightW;
using hba::kit::kRightX;

namespace {

const Span* selectedSpan(Context& ctx) {
    const auto& pattern = shownPattern(ctx, ctx.item);
    if (ctx.chord < 0 || ctx.chord >= static_cast<int>(pattern.spans.size()))
        return nullptr;
    return &pattern.spans[static_cast<std::size_t>(ctx.chord)];
}

std::string joinNames(const std::vector<int>& pcs) {
    std::string out;
    for (int pc : pcs)
        out += (out.empty() ? "" : " ") + pcName(pc);
    return out;
}

// ---------------------------------------------------------------------------------------------------------

class Neighbourhood final : public visage::Frame, public Live {
  public:
    explicit Neighbourhood(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~Neighbourhood() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (!isDrawing())
            return;
        const std::uint64_t k =
            ctx_.doc().revision() * 131u + ctx_.revision * 7u + static_cast<std::uint64_t>(hover_ + 1);
        if (k != built_) {
            if (ctx_.doc().revision() != entriesRevision_ || ctx_.item != entriesItem_ || ctx_.chord != entriesChord_) {
                entries_ = ctx_.doc().palette(ctx_.item, ctx_.chord);
                entriesRevision_ = ctx_.doc().revision();
                entriesItem_ = ctx_.item;
                entriesChord_ = ctx_.chord;
            }
            built_ = k;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& th = ctx_.theme;
        const Span* span = selectedSpan(ctx_);
        if (span == nullptr)
            return;
        const float cx = width() * 0.5f, cy = height() * 0.5f - ctx_.px(8.0f);
        for (int ring = 0; ring < 3; ++ring) {
            const float r = radius(ring);
            canvas.setColor(th.inkA(0.045f));
            canvas.ring(cx - r, cy - r, 2.0f * r, std::max(1.0f, ctx_.px(1.0f)));
        }
        const auto chips = layout();
        if (hover_ >= 0 && hover_ < static_cast<int>(chips.size())) {
            const auto& c = chips[static_cast<std::size_t>(hover_)];
            canvas.setColor(th.accentA(0.4f));
            canvas.segment(cx, cy, c.x, c.y, std::max(1.0f, ctx_.px(1.0f)), true);
        }
        for (std::size_t i = 0; i < chips.size(); ++i) {
            const auto& e = entries_[i];
            const auto& c = chips[i];
            const bool hot = hover_ == static_cast<int>(i);
            const std::string name = chordName(e.chord);
            const float w = textWidth(ctx_, name, 10.5f, Weight::medium) + ctx_.px(16.0f), h = ctx_.px(19.0f);
            const float x = c.x - w * 0.5f, y = c.y - h * 0.5f;
            if (e.ring == Ring::inKey) {
                canvas.setColor(th.inkA(hot ? 0.2f : 0.1f));
                canvas.roundedRectangle(x, y, w, h, h * 0.5f);
            } else {
                canvas.setColor(hot ? th.inkA(0.12f) : th.bgA(0.9f));
                canvas.roundedRectangle(x, y, w, h, h * 0.5f);
                canvas.setColor(e.ring == Ring::outside ? th.accentA(hot ? 0.9f : 0.45f) : th.inkA(hot ? 0.5f : 0.22f));
                canvas.roundedRectangleBorder(x, y, w, h, h * 0.5f, std::max(1.0f, ctx_.px(1.0f)));
            }
            text(canvas, ctx_, name, x, y, w, h, 10.5f, hot ? 1.0f : 0.82f, Weight::medium, visage::Font::kCenter);
        }
        // The chord itself, in the middle.
        const std::string name = chordName(span->chord);
        const float d = ctx_.px(62.0f);
        canvas.setColor(th.accentA(0.16f));
        canvas.circle(cx - d * 0.5f, cy - d * 0.5f, d);
        canvas.setColor(th.accentA(0.95f));
        canvas.ring(cx - d * 0.5f, cy - d * 0.5f, d, std::max(1.0f, ctx_.px(1.5f)));
        text(canvas, ctx_, name, cx - d, cy - ctx_.px(11.0f), 2.0f * d, ctx_.px(18.0f), 13.0f, 1.0f, Weight::semibold,
             visage::Font::kCenter);
        caps(canvas, ctx_, span->analysis.numeral, cx - d, cy + ctx_.px(6.0f), ctx_.px(12.0f), 0.6f, 8.5f,
             visage::Font::kCenter, 2.0f * d);
        // The legend.
        const float ly = height() - ctx_.px(14.0f);
        float lx = 0.0f;
        const std::array<std::pair<const char*, Ring>, 3> legend{
            {{"In the key", Ring::inKey}, {"Borrowed", Ring::borrowed}, {"Outside", Ring::outside}}};
        for (const auto& [label, ring] : legend) {
            const float dd = ctx_.px(8.0f);
            if (ring == Ring::inKey) {
                canvas.setColor(th.inkA(0.3f));
                canvas.circle(lx, ly - dd * 0.5f, dd);
            } else {
                canvas.setColor(ring == Ring::outside ? th.accentA(0.7f) : th.inkA(0.4f));
                canvas.ring(lx, ly - dd * 0.5f, dd, std::max(1.0f, ctx_.px(1.0f)));
            }
            lx += dd + ctx_.px(5.0f);
            lx += caps(canvas, ctx_, label, lx, ly - ctx_.px(7.0f), ctx_.px(14.0f), 0.45f, 8.0f) + ctx_.px(16.0f);
        }
        if (!said_.empty())
            hba::kit::drawDescription(canvas, ctx_, said_, saidAt_.x, saidAt_.y, width());
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int i = hit(e.position);
        if (i < 0)
            return;
        const ItemRef item = ctx_.item;
        const int index = ctx_.chord;
        const Chord chord = entries_[static_cast<std::size_t>(i)].chord;
        ctx_.edit([item, index, chord](Document& d) { d.replaceItemChord(item, index, chord); });
        ctx_.model.auditionChord(item, index);
    }
    void mouseMove(const visage::MouseEvent& e) override {
        const int i = hit(e.position);
        std::string said = i >= 0 ? describe(i) : std::string();
        if (i != hover_ || said != said_) {
            hover_ = i;
            said_ = std::move(said);
            saidAt_ = e.position;
            setCursorStyle(i >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        said_.clear();
        redraw();
    }

  private:
    float radius(int ring) const {
        const float r = std::min(width() * 0.5f, height() * 0.5f - ctx_.px(10.0f));
        return ring == 0 ? r * 0.44f : ring == 1 ? r * 0.7f : r * 0.95f;
    }
    std::vector<visage::Point> layout() const {
        const float cx = width() * 0.5f, cy = height() * 0.5f - ctx_.px(8.0f);
        std::array<int, 3> count{}, seen{};
        for (const auto& e : entries_)
            ++count[static_cast<std::size_t>(e.ring)];
        std::vector<visage::Point> out;
        for (const auto& e : entries_) {
            const auto ring = static_cast<std::size_t>(e.ring);
            const float n = static_cast<float>(std::max(1, count[ring]));
            const float offset = ring == 1 ? 0.5f : 0.0f; // stagger the middle ring between the others
            const float a = (static_cast<float>(seen[ring]++) + offset) / n * 2.0f * std::numbers::pi_v<float> -
                            std::numbers::pi_v<float> * 0.5f;
            const float r = radius(static_cast<int>(ring));
            // The outer ring is wider than tall: the page is.
            out.push_back(
                {cx + std::cos(a) * r * (ring == 2 ? 1.75f : (ring == 1 ? 1.45f : 1.25f)), cy + std::sin(a) * r});
        }
        return out;
    }
    int hit(visage::Point p) const {
        const auto chips = layout();
        for (std::size_t i = 0; i < chips.size(); ++i) {
            const float w = textWidth(ctx_, chordName(entries_[i].chord), 10.5f, Weight::medium) * 0.5f + ctx_.px(9.0f);
            if (std::abs(p.x - chips[i].x) <= w && std::abs(p.y - chips[i].y) <= ctx_.px(10.0f))
                return static_cast<int>(i);
        }
        return -1;
    }
    std::string describe(int i) const {
        const auto& e = entries_[static_cast<std::size_t>(i)];
        const auto& pattern = shownPattern(ctx_, ctx_.item);
        const Analysis a = analyze(e.chord, pattern.key);
        std::string out =
            chordName(e.chord) + "  " + a.numeral + "  \xc2\xb7  " + std::string(functionWord(a.function));
        out += "  \xc2\xb7  keeps " + std::to_string(e.sharedBefore) + " notes from the chord before, " +
               std::to_string(e.sharedAfter) + " into the next";
        return out;
    }

    Context& ctx_;
    std::vector<PaletteEntry> entries_;
    std::uint64_t built_ = ~0ull, entriesRevision_ = ~0ull;
    ItemRef entriesItem_{};
    int entriesChord_ = -1;
    int hover_ = -1;
    std::string said_;
    visage::Point saidAt_{};
};

// The chord's notes as the chords part plays them (its first hit), on a keyboard, with the chord before as dots.
class Voicing final : public visage::Frame, public Live {
  public:
    explicit Voicing(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~Voicing() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (!isDrawing())
            return;
        const float k = static_cast<float>(scoreOf(ctx_).key(ctx_, ctx_.item) % 100003) +
                        static_cast<float>(ctx_.chord) * 0.37f + static_cast<float>(ctx_.revision % 997) * 0.01f;
        if (k != drawn_) {
            drawn_ = k;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& th = ctx_.theme;
        const auto now = notesOf(ctx_.chord);
        const auto& pattern = shownPattern(ctx_, ctx_.item);
        const int n = static_cast<int>(pattern.spans.size());
        const auto before = n > 1 ? notesOf((ctx_.chord - 1 + n) % n) : std::vector<int>{};
        int lo = 48, hi = 84;
        for (int p : now) {
            lo = std::min(lo, p - (p % 12));
            hi = std::max(hi, p - (p % 12) + 11);
        }
        // White keys across, black keys over them.
        const auto isBlack = [](int p) {
            const int pc = mod12(p);
            return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
        };
        int whites = 0;
        for (int p = lo; p <= hi; ++p)
            whites += isBlack(p) ? 0 : 1;
        const float kw = width() / static_cast<float>(std::max(1, whites)), kh = ctx_.px(50.0f);
        const auto contains = [](const std::vector<int>& v, int p) {
            return std::find(v.begin(), v.end(), p) != v.end();
        };
        std::vector<std::pair<int, float>> blackX;
        float x = 0.0f;
        for (int p = lo; p <= hi; ++p) {
            if (isBlack(p)) {
                blackX.push_back({p, x});
                continue;
            }
            const bool on = contains(now, p);
            canvas.setColor(on ? th.accentA(0.9f) : th.inkA(0.82f));
            canvas.roundedRectangle(x + ctx_.px(0.5f), 0.0f, kw - ctx_.px(1.0f), kh, ctx_.px(2.0f));
            if (contains(before, p)) {
                canvas.setColor(on ? th.bg : th.accentA(0.85f));
                canvas.circle(x + kw * 0.5f - ctx_.px(2.5f), kh - ctx_.px(10.0f), ctx_.px(5.0f));
            }
            if (mod12(p) == 0)
                text(canvas, ctx_, "C" + std::to_string(p / 12 - 1), x, kh - ctx_.px(22.0f), kw, ctx_.px(10.0f), 7.0f,
                     0.6f, Weight::medium, visage::Font::kCenter, th.bg);
            x += kw;
        }
        for (const auto& [p, bx] : blackX) {
            const bool on = contains(now, p);
            const float w = kw * 0.62f;
            canvas.setColor(on ? th.accent : th.bg);
            canvas.roundedRectangle(bx - w * 0.5f, 0.0f, w, kh * 0.6f, ctx_.px(1.5f));
            if (contains(before, p)) {
                canvas.setColor(on ? th.bg : th.accentA(0.85f));
                canvas.circle(bx - ctx_.px(2.5f), kh * 0.6f - ctx_.px(9.0f), ctx_.px(5.0f));
            }
        }
        // What it keeps, and what it does.
        const Span* span = selectedSpan(ctx_);
        if (span == nullptr)
            return;
        float y = kh + ctx_.px(12.0f);
        if (const Span* prev = previousSpan(ctx_.doc(), pattern, ctx_.chord)) {
            const auto kept = sharedPcs(prev->chord, span->chord);
            const std::string keeps = kept.empty() ? "Shares no notes with " + chordName(prev->chord)
                                                   : "Keeps " + joinNames(kept) + " from " + chordName(prev->chord);
            text(canvas, ctx_, keeps, 0.0f, y, width(), ctx_.px(16.0f), 11.0f, 0.78f);
            y += ctx_.px(18.0f);
        }
        text(canvas, ctx_, functionSentence(span->analysis.function), 0.0f, y, width(), ctx_.px(16.0f), 11.0f, 0.55f);
    }

  private:
    // The pitches the chords part sends at chord `span`'s first hit.
    std::vector<int> notesOf(int span) {
        std::vector<int> out;
        float first = 1.0e9f;
        const auto& notes = scoreOf(ctx_).notes(ctx_, ctx_.item);
        for (const auto& n : notes)
            if (n.role == Role::chords && n.span == span && n.velocity > 0)
                first = std::min(first, n.writtenOn);
        for (const auto& n : notes)
            if (n.role == Role::chords && n.span == span && n.velocity > 0 && std::abs(n.writtenOn - first) < 1.0e-3f)
                out.push_back(n.pitch);
        return out;
    }

    Context& ctx_;
    float drawn_ = -1.0f;
};

} // namespace

std::unique_ptr<Page> harmonyPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "HARMONY", [&ctx] {
        const Span* span = selectedSpan(ctx);
        return span == nullptr ? std::string() : chordName(span->chord);
    });
    Page& p = *page;
    p.setRole("Every chord that could take this one's place: the key's own, borrowed or outside. Click to hear one.");
    p.choices([] { return std::vector<std::string>{"Close", "Drop 2", "Spread", "Shell", "Quartal", "Open"}; },
              [&ctx] {
                  const Span* s = selectedSpan(ctx);
                  return s == nullptr ? -1 : static_cast<int>(s->chord.style);
              },
              [&ctx](int i) {
                  const ItemRef item = ctx.item;
                  const int index = ctx.chord;
                  ctx.edit([item, index, i](Document& d) {
                      d.setItemVoicingStyle(item, index, static_cast<VoicingStyle>(i));
                  });
                  ctx.model.auditionChord(item, index);
              },
              "VOICING", 11.0f, 10.0f);
    p.choices([] { return std::vector<std::string>{"Triad", "7", "9", "11+"}; },
              [&ctx] {
                  const Span* s = selectedSpan(ctx);
                  return s == nullptr || !hasLadder(s->chord.family) ? -1 : levelOf(s->chord);
              },
              [&ctx](int level) {
                  const ItemRef item = ctx.item;
                  const int index = ctx.chord;
                  ctx.edit([item, index, level](Document& d) { d.setItemLevel(item, index, level); });
                  ctx.model.auditionChord(item, index);
              },
              "COLOUR", 11.0f, 12.0f);
    auto& inversion = p.own<hba::kit::ChoiceRow>(
        ctx, [] { return std::vector<std::string>{"-2", "-1", "0", "+1", "+2"}; },
        [&ctx] {
            const Span* s = selectedSpan(ctx);
            return s == nullptr ? -1 : std::clamp(s->chord.inversion, -2, 2) + 2;
        },
        [&ctx](int i) {
            const Span* s = selectedSpan(ctx);
            if (s == nullptr)
                return;
            const int delta = (i - 2) - s->chord.inversion;
            const ItemRef item = ctx.item;
            const int index = ctx.chord;
            ctx.edit([item, index, delta](Document& d) { d.stepItemInversion(item, index, delta); });
            ctx.model.auditionChord(item, index);
        },
        11.0f, 12.0f);
    auto& lead = p.own<hba::kit::Toggle>(ctx, ParamId::voiceLead, "Lead the voices");
    auto& acts = p.own<ButtonRow>(ctx);
    auto& keep = acts.add("Keep", [&ctx] {
        const ItemRef item = ctx.item;
        const int index = ctx.chord;
        ctx.edit([item, index](Document& d) { d.toggleItemChordLock(item, index); });
    });
    acts.add("New chord", [&ctx] {
        const ItemRef item = ctx.item;
        const int index = ctx.chord;
        ctx.edit([item, index](Document& d) { d.mutateItemChord(item, index); });
        ctx.model.auditionChord(item, index);
    });
    auto& played = acts.add("Played", [&ctx] {
        const auto chord = ctx.model.playedChord();
        if (!chord)
            return;
        const ItemRef item = ctx.item;
        const int index = ctx.chord;
        const Chord c = *chord;
        ctx.edit([item, index, c](Document& d) { d.replaceItemChord(item, index, c); });
    });
    auto& rings = p.own<Neighbourhood>(ctx);
    p.place(rings, kCentreX - 30.0f, 6.0f, kCentreW + 40.0f, 268.0f);
    auto& keys = p.own<Voicing>(ctx);
    p.place(keys, kRightX, 30.0f, kRightW, 124.0f);
    p.place(inversion, kRightX + 74.0f, 160.0f, kRightW - 74.0f, 24.0f);
    p.place(lead, kRightX, 192.0f, kRightW, 20.0f);
    p.place(acts, kRightX, 222.0f, kRightW, 24.0f);
    p.onTick = [&ctx, &keep, &played] {
        const Span* s = selectedSpan(ctx);
        keep.setActive(s != nullptr && s->chord.locked);
        played.setEnabled(ctx.model.playedChord().has_value());
        return false;
    };
    p.onDraw = [&p, &ctx](visage::Canvas& c) {
        const Span* s = selectedSpan(ctx);
        const auto& pattern = shownPattern(ctx, ctx.item);
        if (s == nullptr)
            return;
        caps(c, ctx, numeralText(pattern, *s) + "  \xc2\xb7  " + std::string(functionWord(s->analysis.function)),
             p.px(kRightX), p.px(10.0f), p.px(14.0f), 0.6f, 8.5f);
        caps(c, ctx, "Inversion", p.px(kRightX), p.px(165.0f), p.px(14.0f), 0.42f, 8.5f);
    };
    return page;
}

} // namespace lg::ui
