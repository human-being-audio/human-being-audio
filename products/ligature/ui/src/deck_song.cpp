// SPDX-License-Identifier: AGPL-3.0-or-later
// The song's own pages: a section (its key on the circle of fifths beside every other section's, its length, the
// progression library) and a bridge (its route between the two keys, its length, and what each part does in each
// quarter of it).
#include "deck.h"
#include "score.h"

#include <hba/kit/graph.h>

#include <visage/ui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>
#include <vector>

namespace lg::ui {

using hba::kit::kCentreW;
using hba::kit::kCentreX;
using hba::kit::kLeftW;
using hba::kit::kLeftX;
using hba::kit::kRightW;
using hba::kit::kRightX;

namespace {

constexpr std::array<int, 5> kLengths{1, 2, 4, 8, 16};

int lengthIndex(int bars) {
    for (std::size_t i = 0; i < kLengths.size(); ++i)
        if (kLengths[i] == bars)
            return static_cast<int>(i);
    return -1;
}

std::vector<std::string> lengthNames() { return {"1", "2", "4", "8", "16"}; }

// Sharps and flats in a key signature: "2 flats".
std::string signature(Key k) {
    const int major = k.mode == Mode::major ? k.tonic : mod12(k.tonic + 3);
    // Steps clockwise from C on the circle of fifths: 0..11, taking the side with fewer accidentals.
    int steps = mod12(major * 7);
    if (steps > 6)
        steps -= 12;
    if (steps == 0)
        return "no sharps or flats";
    const int n = std::abs(steps);
    return std::to_string(n) + (steps > 0 ? (n == 1 ? " sharp" : " sharps") : (n == 1 ? " flat" : " flats"));
}

// ---------------------------------------------------------------------------------------------------------
// The circle of fifths: majors round the outside, their relative minors inside, every section's key on it, the
// bridges between them. Click a key to move the section in focus there (its chords move with it).

class KeyCircle final : public visage::Frame, public Live {
  public:
    explicit KeyCircle(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~KeyCircle() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (!isDrawing())
            return;
        const float k = static_cast<float>(ctx_.doc().revision() % 100003) +
                        static_cast<float>(ctx_.revision % 997) * 0.3f + static_cast<float>(hover_) * 0.11f;
        if (k != drawn_) {
            drawn_ = k;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& th = ctx_.theme;
        const Song& s = ctx_.song();
        const float cx = width() * 0.5f, cy = height() * 0.5f, r = std::min(width(), height()) * 0.5f - ctx_.px(18.0f);
        canvas.setColor(th.inkA(0.06f));
        canvas.ring(cx - r, cy - r, 2.0f * r, std::max(1.0f, ctx_.px(1.0f)));
        canvas.ring(cx - r * 0.62f, cy - r * 0.62f, 2.0f * r * 0.62f, std::max(1.0f, ctx_.px(1.0f)));
        // The bridges, as chords across the circle from one section's key to the next.
        for (std::size_t b = 0; b < s.bridges.size(); ++b) {
            const auto& br = s.bridges[b];
            const auto pa = place(s.sections[static_cast<std::size_t>(br.from)].key, cx, cy, r);
            const auto pb = place(s.sections[static_cast<std::size_t>(br.to)].key, cx, cy, r);
            const bool lit = ctx_.item == ItemRef::bridge(static_cast<int>(b)) ||
                             (!ctx_.item.isBridge() && br.from == ctx_.item.index);
            canvas.setColor(lit ? th.accentA(0.7f) : th.inkA(0.16f));
            const visage::Point mid{(pa.x + pb.x) * 0.5f * 0.6f + cx * 0.4f, (pa.y + pb.y) * 0.5f * 0.6f + cy * 0.4f};
            canvas.quadratic(pa.x, pa.y, mid.x, mid.y, pb.x, pb.y, std::max(1.0f, ctx_.px(lit ? 1.6f : 1.0f)));
        }
        // Every key, quietly, and the ones the song uses in their tint.
        for (int i = 0; i < 12; ++i) {
            for (const Mode mode : {Mode::major, Mode::minor}) {
                const Key k{mode == Mode::major ? mod12(i * 7) : mod12(i * 7 + 9), mode};
                const auto p = place(k, cx, cy, r);
                const bool hot = hover_ == i * 2 + (mode == Mode::minor ? 1 : 0);
                const std::string name = keyShort(k);
                text(canvas, ctx_, name, p.x - ctx_.px(20.0f), p.y - ctx_.px(9.0f), ctx_.px(40.0f), ctx_.px(18.0f),
                     mode == Mode::major ? 11.0f : 9.5f, hot ? 0.95f : 0.38f, Weight::medium, visage::Font::kCenter);
            }
        }
        for (std::size_t i = 0; i < s.sections.size(); ++i) {
            const auto& sec = s.sections[i];
            const auto p = place(sec.key, cx, cy, r);
            const bool focused = !ctx_.item.isBridge() && ctx_.item.index == static_cast<int>(i);
            const float d = ctx_.px(focused ? 30.0f : 26.0f);
            canvas.setColor(colour::keyBright(sec.key, focused ? 0.95f : 0.7f));
            canvas.circle(p.x - d * 0.5f, p.y - d * 0.5f, d);
            if (focused) {
                canvas.setColor(th.accentA(0.95f));
                canvas.ring(p.x - d * 0.5f - ctx_.px(3.0f), p.y - d * 0.5f - ctx_.px(3.0f), d + ctx_.px(6.0f),
                            std::max(1.0f, ctx_.px(1.5f)));
            }
            text(canvas, ctx_, sectionLetter(static_cast<int>(i)), p.x - d * 0.5f, p.y - d * 0.5f, d, d * 0.62f, 11.0f,
                 1.0f, Weight::semibold, visage::Font::kCenter, th.bg);
            text(canvas, ctx_, keyShort(sec.key), p.x - d * 0.5f, p.y - d * 0.5f + d * 0.48f, d, d * 0.4f, 7.5f, 0.9f,
                 Weight::medium, visage::Font::kCenter, th.bg);
        }
        if (!said_.empty())
            hba::kit::drawDescription(canvas, ctx_, said_, saidAt_.x, saidAt_.y, width());
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int h = hit(e.position);
        const int section = focusedSection(ctx_);
        if (h < 0 || section < 0)
            return;
        const Key k = keyOf(h);
        ctx_.edit([section, k](Document& d) { d.setSectionKey(section, k); });
        ctx_.model.auditionChord(ctx_.item, 0);
    }
    void mouseMove(const visage::MouseEvent& e) override {
        const int h = hit(e.position);
        std::string said = h >= 0 ? describe(keyOf(h)) : std::string();
        if (h != hover_ || said != said_ || (!said.empty() && e.position.x != saidAt_.x)) {
            hover_ = h;
            said_ = std::move(said);
            saidAt_ = e.position;
            setCursorStyle(h >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        said_.clear();
        redraw();
    }

  private:
    // Majors round the outside, C at the top and sharps clockwise; each relative minor inside its major.
    visage::Point place(Key k, float cx, float cy, float r) const {
        const int major = k.mode == Mode::major ? k.tonic : mod12(k.tonic + 3);
        const int pos = mod12(major * 7);
        const float a =
            static_cast<float>(pos) / 12.0f * 2.0f * std::numbers::pi_v<float> - std::numbers::pi_v<float> * 0.5f;
        const float rr = k.mode == Mode::major ? r * 0.86f : r * 0.46f;
        return {cx + std::cos(a) * rr, cy + std::sin(a) * rr};
    }
    Key keyOf(int h) const {
        const int i = h / 2;
        return (h % 2) == 0 ? Key{mod12(i * 7), Mode::major} : Key{mod12(i * 7 + 9), Mode::minor};
    }
    int hit(visage::Point p) const {
        const float cx = width() * 0.5f, cy = height() * 0.5f, r = std::min(width(), height()) * 0.5f - ctx_.px(18.0f);
        int best = -1;
        float bestD = ctx_.px(18.0f);
        for (int h = 0; h < 24; ++h) {
            const auto q = place(keyOf(h), cx, cy, r);
            const float d = std::hypot(q.x - p.x, q.y - p.y);
            if (d < bestD) {
                bestD = d;
                best = h;
            }
        }
        return best;
    }
    std::string describe(Key k) const {
        const Key relative =
            k.mode == Mode::major ? Key{mod12(k.tonic + 9), Mode::minor} : Key{mod12(k.tonic + 3), Mode::major};
        std::string out = keyName(k) + "  \xc2\xb7  " + signature(k) + "  \xc2\xb7  relative of " + keyName(relative);
        const int section = focusedSection(ctx_);
        if (section >= 0) {
            const Key here = ctx_.song().sections[static_cast<std::size_t>(section)].key;
            if (here == k)
                return out + "  \xc2\xb7  the key " + sectionLetter(section) + " is in";
            out += "  \xc2\xb7  click to move " + sectionLetter(section) + " here";
        }
        return out;
    }

    Context& ctx_;
    int hover_ = -1;
    std::string said_;
    visage::Point saidAt_{};
    float drawn_ = -1.0f;
};

// The progression library for the section's mode: click one to write the section's chords from it.
class Progressions final : public visage::Frame, public Live {
  public:
    explicit Progressions(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~Progressions() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (!isDrawing())
            return;
        const int section = focusedSection(ctx_);
        const Mode mode = section >= 0 ? ctx_.song().sections[static_cast<std::size_t>(section)].key.mode : Mode::minor;
        const float k = static_cast<float>(mode == Mode::major) + scroll_ * 0.01f + static_cast<float>(hover_) * 0.3f;
        if (k != drawn_) {
            drawn_ = k;
            list_ = progressionsFor(mode);
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const auto& th = ctx_.theme;
        const float row = ctx_.px(19.0f);
        const int first = static_cast<int>(scroll_);
        for (int i = first; i < static_cast<int>(list_.size()); ++i) {
            const float y = static_cast<float>(i - first) * row;
            if (y + row > height() + 0.5f)
                break;
            const auto* p = list_[static_cast<std::size_t>(i)];
            if (hover_ == i) {
                canvas.setColor(th.inkA(0.07f));
                canvas.roundedRectangle(0.0f, y, width(), row - ctx_.px(1.0f), ctx_.px(3.0f));
            }
            text(canvas, ctx_, std::string(p->name), ctx_.px(6.0f), y, width() * 0.62f, row, 11.0f,
                 hover_ == i ? 0.95f : 0.78f);
            caps(canvas, ctx_, std::string(p->pack), width() * 0.62f, y, row, 0.38f, 7.5f, visage::Font::kRight,
                 width() * 0.38f - ctx_.px(6.0f));
        }
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const float rows = height() / ctx_.px(19.0f);
        scroll_ = std::clamp(scroll_ - e.wheel_delta_y * 2.0f, 0.0f,
                             std::max(0.0f, static_cast<float>(list_.size()) - std::floor(rows)));
        scroll_ = std::floor(scroll_);
        return true;
    }
    void mouseDown(const visage::MouseEvent& e) override {
        const int i = at(e.position.y);
        const int section = focusedSection(ctx_);
        if (i < 0 || section < 0)
            return;
        const Progression prog = *list_[static_cast<std::size_t>(i)];
        ctx_.edit([section, prog](Document& d) { d.loadProgression(section, prog); });
        ctx_.model.auditionChord(ctx_.item, 0);
    }
    void mouseMove(const visage::MouseEvent& e) override {
        const int i = at(e.position.y);
        if (i != hover_) {
            hover_ = i;
            setCursorStyle(i >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
    }
    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        redraw();
    }

  private:
    int at(float y) const {
        const int i = static_cast<int>(scroll_) + static_cast<int>(y / ctx_.px(19.0f));
        return i >= 0 && i < static_cast<int>(list_.size()) ? i : -1;
    }

    Context& ctx_;
    std::vector<const Progression*> list_;
    float scroll_ = 0.0f;
    int hover_ = -1;
    float drawn_ = -1.0f;
};

// ---------------------------------------------------------------------------------------------------------
// A bridge's choreography: what each part does in each quarter (play, build, fill, drop), under its chords.

class Choreography final : public visage::Frame, public Live {
  public:
    explicit Choreography(Context& ctx) : ctx_(ctx) { ctx_.live.push_back(this); }
    ~Choreography() override { std::erase(ctx_.live, static_cast<Live*>(this)); }

    void tick() override {
        if (!isDrawing())
            return;
        const auto& t = ctx_.model.telemetry();
        const float k = static_cast<float>(scoreOf(ctx_).key(ctx_, ctx_.item) % 100003) +
                        static_cast<float>(ctx_.revision % 997) * 0.3f + static_cast<float>(hover_) * 0.11f +
                        (t.playing && t.performance.item == ctx_.item ? t.stepInItem * 0.01f : 0.0f);
        if (k != drawn_) {
            drawn_ = k;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        const int b = focusedBridge(ctx_);
        if (b < 0)
            return;
        const auto& th = ctx_.theme;
        const Song& s = ctx_.song();
        const Pattern& pattern = shownPattern(ctx_, ctx_.item);
        const BridgeChoreo choreo = effectiveBridgeChoreo(s, b);
        const auto& notes = scoreOf(ctx_).notes(ctx_, ctx_.item);
        const float labelW = ctx_.px(58.0f), x0 = labelW, w = width() - labelW;
        const float chordH = ctx_.px(46.0f), top = chordH + ctx_.px(10.0f);
        const float rowH = (height() - top) / 4.0f;
        const float total = static_cast<float>(std::max(1, pattern.totalSteps()));
        // The chords across, tinted from the departure key to the arrival.
        const float ha = keyHue(pattern.key), hb = keyHue(pattern.toKey);
        for (const auto& sp : pattern.spans) {
            const float cx = x0 + sp.start / total * w, cw = sp.dur / total * w - ctx_.px(3.0f);
            const float hue = colour::hueBetween(ha, hb, (sp.start + sp.dur * 0.5f) / total);
            canvas.setColor(hba::ui::colour::withAlpha(hba::kit::oklchArgb(hue, 0.62f, 0.07f), 0.22f));
            canvas.roundedRectangle(cx, 0.0f, std::max(ctx_.px(4.0f), cw), chordH, ctx_.px(5.0f));
            text(canvas, ctx_, chordName(sp.chord), cx + ctx_.px(6.0f), ctx_.px(3.0f), cw - ctx_.px(8.0f),
                 ctx_.px(16.0f), 12.0f, 0.95f, Weight::semibold);
            text(canvas, ctx_, numeralText(pattern, sp), cx + ctx_.px(6.0f), ctx_.px(19.0f), cw - ctx_.px(8.0f),
                 ctx_.px(13.0f), 9.5f, 0.6f);
            if (sp.pivot)
                caps(canvas, ctx_, "pivot", cx + ctx_.px(6.0f), ctx_.px(32.0f), ctx_.px(11.0f), 0.95f, 7.5f,
                     visage::Font::kLeft, 0.0f, th.accent);
        }
        // Each part, each quarter.
        const std::array<Role, 4> order{Role::melody, Role::chords, Role::arp, Role::bass};
        for (std::size_t row = 0; row < order.size(); ++row) {
            const Role role = order[row];
            const float y = top + static_cast<float>(row) * rowH;
            text(canvas, ctx_, partName(role), 0.0f, y, labelW, rowH, 11.0f, 0.8f, Weight::medium);
            for (int q = 0; q < 4; ++q) {
                const auto mode = choreo[static_cast<std::size_t>(role)][static_cast<std::size_t>(q)];
                const float cx = x0 + static_cast<float>(q) * w / 4.0f, cw = w / 4.0f - ctx_.px(4.0f);
                const bool hot = hover_ == static_cast<int>(row) * 4 + q;
                const float level = mode == BridgeRoleMode::play    ? 0.5f
                                    : mode == BridgeRoleMode::build ? 0.75f
                                    : mode == BridgeRoleMode::fill  ? 0.95f
                                                                    : 0.0f;
                canvas.setColor(mode == BridgeRoleMode::drop ? th.inkA(hot ? 0.06f : 0.025f)
                                                             : th.accentA(level * (hot ? 0.24f : 0.14f)));
                canvas.roundedRectangle(cx, y + ctx_.px(2.0f), cw, rowH - ctx_.px(4.0f), ctx_.px(4.0f));
                // The notes this part plays in this quarter, as they are sent (the score), so the move shows.
                const float q0 = total * static_cast<float>(q) / 4.0f, q1 = total * static_cast<float>(q + 1) / 4.0f;
                const auto [lo, hi] = scoreOf(ctx_).range(ctx_, ctx_.item, role);
                const float rows = static_cast<float>(std::max(6, hi - lo + 2));
                const float ny0 = y + ctx_.px(16.0f), nh = rowH - ctx_.px(22.0f);
                for (const auto& n : notes) {
                    if (n.role != role || n.velocity <= 0 || n.on < q0 || n.on >= q1)
                        continue;
                    const float span = cw - ctx_.px(8.0f);
                    const float nx = cx + ctx_.px(4.0f) + (n.on - q0) / (q1 - q0) * span;
                    const float nw = std::max(ctx_.px(1.5f), (std::min(n.off, q1) - n.on) / (q1 - q0) * span);
                    const float ny = ny0 + (static_cast<float>(hi + 1 - n.pitch) / rows) * nh;
                    canvas.setColor(th.inkA(0.25f + 0.6f * static_cast<float>(n.velocity) / 127.0f));
                    canvas.rectangle(nx, ny, nw, std::max(ctx_.px(1.5f), nh / rows));
                }
                caps(canvas, ctx_, std::string(bridgeRoleModeString(mode)), cx + ctx_.px(6.0f), y + ctx_.px(3.0f),
                     ctx_.px(12.0f), mode == BridgeRoleMode::drop ? 0.35f : 0.85f, 7.5f, visage::Font::kLeft, 0.0f,
                     mode == BridgeRoleMode::play ? hba::kit::kInk : th.accent);
            }
        }
        const auto& t = ctx_.model.telemetry();
        if (t.playing && t.performance.item == ctx_.item) {
            const float x = x0 + t.stepInItem / static_cast<float>(std::max(1, t.playingBars * kStepsPerBar)) * w;
            canvas.setColor(th.accentA(0.9f));
            canvas.rectangle(x - ctx_.px(0.6f), 0.0f, ctx_.px(1.2f), height());
        }
        if (!said_.empty())
            hba::kit::drawDescription(canvas, ctx_, said_, saidAt_.x, saidAt_.y, width());
    }

    void mouseDown(const visage::MouseEvent& e) override {
        const int b = focusedBridge(ctx_);
        const int cell = hit(e.position);
        if (b < 0 || cell < 0)
            return;
        const std::array<Role, 4> order{Role::melody, Role::chords, Role::arp, Role::bass};
        const Role role = order[static_cast<std::size_t>(cell / 4)];
        const int q = cell % 4;
        ctx_.edit([b, role, q](Document& d) { d.cycleBridgeChoreo(b, role, q); });
    }
    void mouseMove(const visage::MouseEvent& e) override {
        const int cell = hit(e.position);
        std::string said;
        if (cell >= 0) {
            const int b = focusedBridge(ctx_);
            const std::array<Role, 4> order{Role::melody, Role::chords, Role::arp, Role::bass};
            const Role role = order[static_cast<std::size_t>(cell / 4)];
            const auto mode = effectiveBridgeChoreo(
                ctx_.song(), b)[static_cast<std::size_t>(role)][static_cast<std::size_t>(cell % 4)];
            static constexpr std::array<const char*, 4> kWhat{"plays as written", "builds: busier and rising",
                                                              "fills: a run into what comes next", "drops out"};
            said = partName(role) + ", quarter " + std::to_string(cell % 4 + 1) + ": " +
                   kWhat[static_cast<std::size_t>(mode)] + "  \xc2\xb7  click to change";
        }
        if (cell != hover_ || said != said_) {
            hover_ = cell;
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
    int hit(visage::Point p) const {
        const float labelW = ctx_.px(58.0f), w = width() - labelW;
        const float top = ctx_.px(56.0f), rowH = (height() - top) / 4.0f;
        if (p.x < labelW || p.y < top)
            return -1;
        const int row = static_cast<int>((p.y - top) / rowH), q = static_cast<int>((p.x - labelW) / (w / 4.0f));
        return row >= 0 && row < 4 && q >= 0 && q < 4 ? row * 4 + q : -1;
    }

    Context& ctx_;
    int hover_ = -1;
    std::string said_;
    visage::Point saidAt_{};
    float drawn_ = -1.0f;
};

std::vector<std::string> wrapWords(const Context& ctx, const std::string& s, float size, float width) {
    std::vector<std::string> lines;
    std::string line;
    std::size_t at = 0;
    while (at <= s.size()) {
        const std::size_t space = std::min(s.find(' ', at), s.size());
        const std::string word = s.substr(at, space - at);
        const std::string trial = line.empty() ? word : line + " " + word;
        if (!line.empty() && textWidth(ctx, trial, size) > width) {
            lines.push_back(line);
            line = word;
        } else {
            line = trial;
        }
        at = space + 1;
    }
    if (!line.empty())
        lines.push_back(line);
    return lines;
}

} // namespace

std::unique_ptr<Page> sectionPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SECTION", [&ctx] {
        const int s = focusedSection(ctx);
        return s < 0 ? std::string() : sectionLetter(s) + "  " + ctx.song().sections[static_cast<std::size_t>(s)].name;
    });
    Page& p = *page;
    p.setRole("A section loops while you write on it: its key, its length and its chords.");
    const auto section = [&ctx]() -> const Section* {
        const int s = focusedSection(ctx);
        return s < 0 ? nullptr : &ctx.song().sections[static_cast<std::size_t>(s)];
    };
    p.choices(
        [] {
            std::vector<std::string> names;
            for (int pc = 0; pc < 12; ++pc)
                names.push_back(pcName(pc));
            return names;
        },
        [section] { return section() ? section()->key.tonic : -1; },
        [&ctx, section](int pc) {
            const int s = focusedSection(ctx);
            if (s < 0)
                return;
            const Key k{pc, section()->key.mode};
            ctx.edit([s, k](Document& d) { d.setSectionKey(s, k); });
        },
        "KEY", 10.5f, 6.0f);
    p.choices([] { return std::vector<std::string>{"Major", "Minor"}; },
              [section] { return section() ? (section()->key.mode == Mode::major ? 0 : 1) : -1; },
              [&ctx, section](int m) {
                  const int s = focusedSection(ctx);
                  if (s < 0)
                      return;
                  const Key k{section()->key.tonic, m == 0 ? Mode::major : Mode::minor};
                  ctx.edit([s, k](Document& d) { d.setSectionKey(s, k); });
              },
              nullptr, 11.0f, 12.0f);
    p.choices(
        lengthNames, [section] { return section() ? lengthIndex(section()->bars) : -1; },
        [&ctx](int i) {
            const int s = focusedSection(ctx);
            const int bars = kLengths[static_cast<std::size_t>(i)];
            if (s >= 0)
                ctx.edit([s, bars](Document& d) { d.setSectionBars(s, bars); });
        },
        "BARS", 11.0f, 12.0f);
    auto& more = p.own<ButtonRow>(ctx);
    auto& dna = more.add("Tune from A", [&ctx] {
        const int s = focusedSection(ctx);
        if (s > 0)
            ctx.edit([s](Document& d) { d.toggleDeriveFromA(s); });
    });
    auto& riff = more.add("Capture riff", [&ctx] {
        const int s = focusedSection(ctx);
        if (s >= 0)
            ctx.model.toggleRiffCapture(s);
    });
    p.leftFrame(more, 24.0f);

    auto& circle = p.own<KeyCircle>(ctx);
    p.place(circle, kCentreX, 8.0f, kCentreW, 266.0f);
    auto& list = p.own<Progressions>(ctx);
    p.place(list, kRightX, 30.0f, kRightW, 186.0f);
    auto& harmony = p.own<ButtonRow>(ctx);
    for (int m = 0; m < 3; ++m) {
        const auto mutation = static_cast<Mutation>(m);
        harmony.add(m == 0   ? "Nudge"
                    : m == 1 ? "Twist"
                             : "Rewrite",
                    [&ctx, mutation] {
                        const int s = focusedSection(ctx);
                        if (s >= 0)
                            ctx.edit([s, mutation](Document& d) { d.mutateHarmony(s, mutation); });
                    });
    }
    p.place(harmony, kRightX, 238.0f, kRightW, 24.0f);
    p.onTick = [&ctx, &dna, &riff] {
        const int s = focusedSection(ctx);
        dna.setEnabled(s > 0);
        dna.setActive(s > 0 && ctx.song().sections[static_cast<std::size_t>(s)].deriveFromA);
        riff.setActive(ctx.model.riffRecording());
        return false;
    };
    p.onDraw = [&p, &ctx](visage::Canvas& c) {
        caps(c, ctx, "Progressions", p.px(kRightX), p.px(10.0f), p.px(14.0f), 0.45f, 8.5f);
        caps(c, ctx, "New chords for this section", p.px(kRightX), p.px(222.0f), p.px(12.0f), 0.45f, 8.5f);
    };
    return page;
}

std::unique_ptr<Page> bridgePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "BRIDGE", [&ctx] {
        const int b = focusedBridge(ctx);
        return b < 0 ? std::string() : std::string(bridgeRoute(ctx.song(), b).name);
    });
    Page& p = *page;
    p.setRole("The bars between two sections: it can change key, and lands the next one on the phrase.");
    auto& route = p.own<hba::kit::TextButton>(ctx, "Route", [] {});
    route.setJustification(visage::Font::kLeft);
    p.leftFrame(route, 24.0f, "ROUTE");
    p.choices(
        lengthNames,
        [&ctx] {
            const int b = focusedBridge(ctx);
            return b < 0 ? -1 : lengthIndex(ctx.song().bridges[static_cast<std::size_t>(b)].bars);
        },
        [&ctx](int i) {
            const int b = focusedBridge(ctx);
            const int bars = kLengths[static_cast<std::size_t>(i)];
            if (b >= 0)
                ctx.edit([b, bars](Document& d) { d.setBridgeBars(b, bars); });
        },
        "BARS", 11.0f, 12.0f);
    auto& acts = p.own<ButtonRow>(ctx);
    auto& breath = acts.add("Breath", [&ctx] {
        const int b = focusedBridge(ctx);
        if (b >= 0) {
            const bool on = effectiveDropBreath(ctx.song(), b);
            ctx.edit([b, on](Document& d) { d.setBridgeDropBreath(b, !on); });
        }
    });
    acts.add("New chords", [&ctx] {
        const int b = focusedBridge(ctx);
        if (b >= 0)
            ctx.edit([b](Document& d) { d.mutateBridgeChords(b); });
    });
    acts.add("Reset", [&ctx] {
        const int b = focusedBridge(ctx);
        if (b >= 0)
            ctx.edit([b](Document& d) {
                d.resetBridgeChords(b);
                d.resetBridgeChoreo(b);
            });
    });
    p.leftFrame(acts, 24.0f);
    // The route's menu: every family that applies to the two keys, smooth to bold.
    auto openRoutes = [&ctx, &route] {
        const int b = focusedBridge(ctx);
        if (b < 0)
            return;
        const auto& s = ctx.song();
        const auto& br = s.bridges[static_cast<std::size_t>(b)];
        const auto routes = routesFor(s.sections[static_cast<std::size_t>(br.from)].key,
                                      s.sections[static_cast<std::size_t>(br.to)].key);
        visage::PopupMenu m;
        bool arrangement = routes.empty() ? false : routes.front().arrangement;
        m.addOption(-1, arrangement ? "Arrangement: stays in the new key" : "Modulation: changes key").enable(false);
        const RouteId current = bridgeRoute(s, b).id;
        for (std::size_t i = 0; i < routes.size(); ++i) {
            if (routes[i].arrangement != arrangement) {
                arrangement = routes[i].arrangement;
                m.addBreak();
                m.addOption(-1, arrangement ? "Arrangement: stays in the new key" : "Modulation: changes key")
                    .enable(false);
            }
            std::string dots;
            for (int d = 0; d < 5; ++d)
                dots += d < routes[i].boldness ? "\xe2\x97\x8f" : "\xe2\x97\x8b";
            m.addOption(static_cast<int>(routes[i].id), std::string(routes[i].name) + "   " + dots)
                .select(routes[i].id == current);
        }
        m.onSelection() = [&ctx, b](int option) {
            if (option < 0)
                return;
            const auto id = static_cast<RouteId>(option);
            ctx.edit([b, id](Document& d) { d.setRoute(b, id); });
        };
        m.show(&route, visage::Point(0.0f, route.height()));
    };
    route.setOnClick(openRoutes);

    auto& grid = p.own<Choreography>(ctx);
    p.place(grid, kCentreX, 12.0f, kCentreW, 258.0f);
    p.onTick = [&ctx, &route, &breath] {
        const int b = focusedBridge(ctx);
        if (b >= 0) {
            route.setLabel(std::string(bridgeRoute(ctx.song(), b).name) + "  \xe2\x96\xbe");
            breath.setActive(effectiveDropBreath(ctx.song(), b));
        }
        return false;
    };
    p.onDraw = [&p, &ctx](visage::Canvas& c) {
        const int b = focusedBridge(ctx);
        if (b < 0)
            return;
        const auto& s = ctx.song();
        const auto& br = s.bridges[static_cast<std::size_t>(b)];
        const Route r = bridgeRoute(s, b);
        const auto& from = s.sections[static_cast<std::size_t>(br.from)];
        const auto& to = s.sections[static_cast<std::size_t>(br.to)];
        float y = p.px(18.0f);
        caps(c, ctx, r.arrangement ? "Arrangement" : "Key change", p.px(kRightX), y, p.px(12.0f), 0.45f, 8.5f);
        y += p.px(18.0f);
        text(c, ctx, keyName(from.key) + "  " + std::string(kArrow) + "  " + keyName(to.key), p.px(kRightX), y,
             p.px(kRightW), p.px(18.0f), 13.0f, 0.92f, Weight::medium);
        y += p.px(26.0f);
        for (const auto& line : wrapWords(ctx, std::string(r.why), 11.0f, p.px(kRightW)))
            if (y < p.px(200.0f)) {
                text(c, ctx, line, p.px(kRightX), y, p.px(kRightW), p.px(16.0f), 11.0f, 0.6f);
                y += p.px(16.0f);
            }
        y = p.px(214.0f);
        caps(c, ctx, "Boldness", p.px(kRightX), y, p.px(12.0f), 0.45f, 8.5f);
        for (int d = 0; d < 5; ++d) {
            c.setColor(d < r.boldness ? ctx.theme.accentA(0.9f) : ctx.theme.inkA(0.15f));
            c.circle(p.px(kRightX + 70.0f + static_cast<float>(d) * 14.0f), y + p.px(2.0f), p.px(8.0f));
        }
        text(c, ctx, "Lands " + sectionLetter(br.to) + " on the Land grid; launch late and it squeezes to fit.",
             p.px(kRightX), y + p.px(20.0f), p.px(kRightW), p.px(16.0f), 10.5f, 0.42f);
    };
    return page;
}

} // namespace lg::ui
