// SPDX-License-Identifier: AGPL-3.0-or-later
// The focus deck: the controls of whatever is selected on the bench. Every page shares three
// zones - what it is (left), its scales (centre), what it is doing right now (right).
#include "panels.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <functional>

namespace vl::ui {

namespace {

constexpr float kLeftX = 60.0f, kLeftW = 284.0f;
constexpr float kCentreX = 372.0f, kCentreW = 488.0f;
constexpr float kRightX = 924.0f, kRightW = 296.0f;

// A choice with too many options for a token row: caption, current value, and a menu on click.
class Chooser final : public ParamFrame {
  public:
    Chooser(Context& context, ParamId id, std::string caption)
        : ParamFrame(context, id, colour::ink), caption_(std::move(caption)) {}

    void tick() override {
        hover_.target = active() ? 1.0f : 0.0f;
        if (hover_.step(context_.dt, 0.05f))
            redraw();
        ParamFrame::tick();
    }

  private:
    void paint(visage::Canvas& canvas) override {
        const auto& ctx = context_;
        const float h = height();
        const float cw = caps(canvas, ctx, caption_, 0.0f, (h - ctx.px(12.0f)) * 0.5f, ctx.px(12.0f), 0.5f);
        const float x = cw + ctx.px(12.0f);
        const std::string value = this->text();
        const float vw = textWidth(ctx, value, 12.5f, Weight::medium);
        vl::ui::text(canvas, ctx, value, x, 0.0f, vw + ctx.px(6.0f), h, 12.5f, 0.92f + 0.08f * hover_.value,
                     Weight::medium);
        const float cx = x + vw + ctx.px(11.0f), cy = h * 0.5f;
        canvas.setColor(colour::inkA(0.5f + 0.4f * hover_.value));
        canvas.segment(cx - ctx.px(3.5f), cy - ctx.px(2.0f), cx, cy + ctx.px(2.0f), ctx.px(1.2f), true);
        canvas.segment(cx, cy + ctx.px(2.0f), cx + ctx.px(3.5f), cy - ctx.px(2.0f), ctx.px(1.2f), true);
    }

    std::string caption_;
    Smooth hover_;
};

class Page : public Panel {
  public:
    Page(Context& ctx, std::string eyebrow, std::function<std::string()> title)
        : Panel(ctx), eyebrow_(std::move(eyebrow)), title_(std::move(title)) {}

    Tape& tape(ParamId id, const char* label = nullptr, bool right = false) {
        auto& t = add<Tape>(context_, id, label ? std::string(label) : std::string());
        (right ? tapesRight_ : tapes_).push_back(&t);
        twoColumn_ = twoColumn_ || right;
        return t;
    }

    TokenRow& tokens(ParamId id, const char* caption = nullptr, float size = 12.0f, float gap = 14.0f) {
        auto& row = add<TokenRow>(context_, id, size, gap, size + 12.0f);
        left_.push_back({&row, &row, caption ? std::string(caption) : std::string(), 0.0f});
        return row;
    }

    Chooser& chooser(ParamId id, const char* caption) {
        auto& c = add<Chooser>(context_, id, caption);
        left_.push_back({&c, nullptr, {}, 22.0f});
        return c;
    }

    Toggle& toggle(ParamId id, const char* label) {
        auto& t = add<Toggle>(context_, id, label);
        left_.push_back({&t, nullptr, {}, 20.0f});
        return t;
    }

    void setTabs(std::vector<std::string> items, std::function<int()> selected, std::function<void(int)> onSelect) {
        tabs_ = &add<TabRow>(context_, std::move(items), std::move(selected), std::move(onSelect), 9.8f, 16.0f);
    }

    void setNote(std::string note) { note_ = std::move(note); }

    // Hooks for the right-hand zone.
    std::function<void(visage::Canvas&)> onDraw;
    std::function<void()> onLayout;
    std::function<bool()> onTick; // return true to repaint

    float leftBottom() const { return leftBottom_; }
    float tapesBottom() const { return tapesBottom_; }

    void resized() override {
        if (tabs_)
            tabs_->setBounds(px(kLeftX), px(21.0f), px(kLeftW), px(20.0f));
        float y = px(title_ ? 98.0f : 52.0f);
        const float w = px(kLeftW);
        for (auto& item : left_) {
            if (!item.caption.empty())
                y += px(15.0f);
            const float h = item.row ? item.row->preferredHeight(w) : px(item.height);
            item.frame->setBounds(px(kLeftX), y, w, h);
            y += h + px(item.row ? 8.0f : 5.0f);
        }
        leftBottom_ = y;

        const auto place = [&](std::vector<Tape*>& list, float x, float width_) {
            const auto n = list.size();
            const float pitch = n <= 4 ? 64.0f : (n == 5 ? 52.0f : 44.0f);
            for (std::size_t i = 0; i < n; ++i)
                list[i]->setBounds(px(x), px(17.0f + pitch * static_cast<float>(i)), px(width_), px(46.0f));
            return 17.0f + pitch * static_cast<float>(n);
        };
        if (twoColumn_) {
            for (auto* list : {&tapes_, &tapesRight_})
                for (Tape* t : *list)
                    t->setLabelWidth(128.0f);
        }
        if (tapesRight_.empty()) {
            tapesBottom_ = px(place(tapes_, kCentreX, kCentreW));
        } else { // two equal columns of scales
            const float colW = (kRightX + kRightW - kCentreX - 44.0f) * 0.5f;
            tapesBottom_ = px(place(tapes_, kCentreX, colW));
            place(tapesRight_, kCentreX + colW + 44.0f, colW);
        }
        if (onLayout)
            onLayout();
    }

    void tick() override {
        bool dirty = false;
        if (title_) {
            auto t = title_();
            if (t != drawnTitle_) {
                drawnTitle_ = std::move(t);
                dirty = true;
            }
        }
        if (onTick && onTick())
            dirty = true;
        if (dirty)
            redraw();
    }

    void draw(visage::Canvas& canvas) override {
        if (!tabs_)
            caps(canvas, context_, eyebrow_, px(kLeftX), px(24.0f), px(12.0f), 0.5f);
        if (title_)
            text(canvas, context_, drawnTitle_.empty() ? title_() : drawnTitle_, px(kLeftX - 1.0f), px(44.0f),
                 px(kLeftW + 20.0f), px(40.0f), 31.0f, 1.0f, Weight::semibold);
        for (const auto& item : left_) {
            if (!item.caption.empty())
                caps(canvas, context_, item.caption, px(kLeftX), item.frame->y() - px(15.0f), px(12.0f), 0.42f, 8.5f);
        }
        float noteY = leftBottom_ + px(2.0f);
        for (std::size_t start = 0; start <= note_.size() && !note_.empty();) {
            const auto end = std::min(note_.find('\n', start), note_.size());
            text(canvas, context_, note_.substr(start, end - start), px(kLeftX), noteY, px(kLeftW + 20.0f), px(16.0f),
                 11.0f, 0.4f);
            noteY += px(16.0f);
            start = end + 1;
        }
        if (onDraw)
            onDraw(canvas);
    }

    using Panel::px;
    Context& ctx() { return context_; }
    template <class Child, class... Args> Child& own(Args&&... args) { return add<Child>(std::forward<Args>(args)...); }
    visage::Frame* adopt(std::unique_ptr<Panel> panel) {
        auto* raw = panel.get();
        addChild(raw);
        adopted_.push_back(std::move(panel));
        return raw;
    }

  private:
    struct LeftItem {
        visage::Frame* frame;
        TokenRow* row;
        std::string caption;
        float height;
    };
    std::string eyebrow_;
    std::function<std::string()> title_;
    std::string drawnTitle_, note_;
    std::vector<LeftItem> left_;
    std::vector<Tape*> tapes_, tapesRight_;
    std::vector<std::unique_ptr<Panel>> adopted_;
    TabRow* tabs_ = nullptr;
    float leftBottom_ = 0.0f, tapesBottom_ = 0.0f;
    bool twoColumn_ = false;
};

std::string choiceName(Context& ctx, ParamId id) {
    const auto& s = spec(id);
    const auto idx = static_cast<std::size_t>(
        std::clamp(static_cast<int>(std::lround(ctx.model.get(id))), 0, static_cast<int>(s.choices.size()) - 1));
    return std::string(s.choices[idx]);
}

// A small share gauge: label, value, hairline.
void gauge(visage::Canvas& canvas, const Context& ctx, float x, float y, float w, const char* label, int value,
           float fraction) {
    text(canvas, ctx, label, x, y, w, ctx.px(15.0f), 11.5f, 0.9f, Weight::medium);
    text(canvas, ctx, std::to_string(value), x, y, w, ctx.px(15.0f), 11.5f, 0.9f, Weight::regular,
         visage::Font::kRight);
    hline(canvas, x, y + ctx.px(22.0f), w, std::max(1.0f, ctx.px(1.0f)), colour::inkA(0.16f));
    canvas.setColor(colour::inkA(0.95f));
    canvas.rectangle(x, y + ctx.px(21.0f), w * std::clamp(fraction, 0.0f, 1.0f), ctx.px(2.0f));
}

void envelopeZone(Page& page, const char* caption, ParamId a, ParamId d, ParamId s, ParamId r,
                  std::function<float()> live, float top = 40.0f, float graphHeight = 108.0f) {
    Context& ctx = page.ctx();
    auto& graph = page.own<EnvGraph>(ctx, a, d, s, r, std::move(live));
    page.onLayout = [&page, &graph, top, graphHeight] {
        graph.setBounds(page.px(kRightX - 4.0f), page.px(top), page.px(kRightW + 8.0f), page.px(graphHeight));
    };
    const std::string cap = caption;
    page.onDraw = [&page, &ctx, cap, a, d, s, r, top, graphHeight](visage::Canvas& canvas) {
        caps(canvas, ctx, cap, page.px(kRightX), page.px(24.0f), page.px(12.0f), 0.5f);
        const std::array<std::pair<const char*, ParamId>, 4> cells{{{"A", a}, {"D", d}, {"S", s}, {"R", r}}};
        for (std::size_t i = 0; i < cells.size(); ++i) {
            const float x = page.px(kRightX + static_cast<float>(i) * 76.0f), y = page.px(top + graphHeight + 12.0f);
            caps(canvas, ctx, cells[i].first, x, y + page.px(1.5f), page.px(12.0f), 0.45f);
            text(canvas, ctx, formatValue(spec(cells[i].second), ctx.model.get(cells[i].second)), x + page.px(14.0f), y,
                 page.px(60.0f), page.px(15.0f), 11.0f, 0.85f);
        }
    };
    page.onTick = [&ctx, a, d, s, r, last = 0.0f]() mutable {
        const float sum =
            ctx.model.get(a) + ctx.model.get(d) * 1.3f + ctx.model.get(s) * 1.7f + ctx.model.get(r) * 2.1f;
        const bool changed = sum != last;
        last = sum;
        return changed;
    };
}

// ---------------------------------------------------------------------------------------------
// Pages

std::unique_ptr<Page> sourcePage(Context& ctx, int which) {
    auto titleId = which == 0 ? ParamId::osc1Mode : (which == 1 ? ParamId::osc2Mode : ParamId::subShape);
    auto page = std::make_unique<Page>(ctx, "SOURCE", [&ctx, titleId] { return choiceName(ctx, titleId); });
    page->setTabs(
        {"OSC 1", "OSC 2", "SUB  \xc2\xb7  NOISE"}, [&ctx] { return ctx.sourceTab; },
        [&ctx](int i) {
            ctx.sourceTab = i;
            if (ctx.onFocusChanged)
                ctx.onFocusChanged();
        });
    Page& p = *page;
    if (which == 0) {
        p.tokens(ParamId::osc1Mode);
        p.chooser(ParamId::osc1Wave, "TABLE");
        p.tape(ParamId::hyperDensity, "DENSITY");
        p.tape(ParamId::hyperDetune, "DETUNE").setLive([&ctx] { return ctx.model.visuals().effDetune; });
        p.tape(ParamId::hyperSpread, "SPREAD");
        p.tape(ParamId::wtMorph, "MORPH").setLive([&ctx] { return ctx.model.visuals().effMorph; });
        p.tape(ParamId::osc1Shape, "SHAPE / PULSE WIDTH");
        p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
            caps(canvas, ctx, "OSC 1 WAVE", p.px(kRightX), p.px(24.0f), p.px(12.0f), 0.5f);
            const auto& wave = ctx.model.visuals().oscWave;
            const float x = p.px(kRightX), y = p.px(46.0f), w = p.px(kRightW), h = p.px(112.0f);
            hline(canvas, x, y + h * 0.5f, w, std::max(1.0f, p.px(0.7f)), colour::inkA(0.14f));
            visage::Path path;
            for (std::size_t i = 0; i < wave.size(); ++i) {
                const float px_ = x + w * static_cast<float>(i) / static_cast<float>(wave.size() - 1);
                const float py_ = y + h * 0.5f - std::clamp(wave[i], -1.2f, 1.2f) * h * 0.4f;
                if (i == 0)
                    path.moveTo(px_, py_);
                else
                    path.lineTo(px_, py_);
            }
            canvas.setColor(colour::inkA(0.16f));
            canvas.stroke(path, 0.0f, 0.0f, p.width(), p.height(), p.px(5.0f));
            canvas.setColor(colour::ink);
            canvas.stroke(path, 0.0f, 0.0f, p.width(), p.height(), p.px(1.5f));

            hline(canvas, x, p.px(180.0f), w, std::max(1.0f, p.px(0.8f)), colour::inkA(0.1f));
            caps(canvas, ctx, "MIX", x, p.px(194.0f), p.px(12.0f), 0.5f);
            const float bal = ctx.model.get(ParamId::oscBalance);
            const float g1 = std::clamp(1.0f - std::max(0.0f, bal), 0.0f, 1.0f),
                        g2 = std::clamp(1.0f + std::min(0.0f, bal), 0.0f, 1.0f);
            const float total = std::max(0.001f, g1 + g2);
            const float cw = p.px(62.0f), pitch = p.px(78.0f);
            gauge(canvas, ctx, x, p.px(216.0f), cw, "Osc 1", static_cast<int>(std::lround(g1 / total * 100.0f)),
                  g1 / total);
            gauge(canvas, ctx, x + pitch, p.px(216.0f), cw, "Osc 2", static_cast<int>(std::lround(g2 / total * 100.0f)),
                  g2 / total);
            const float sub = ctx.model.get(ParamId::subLevel), noise = ctx.model.get(ParamId::noiseLevel);
            gauge(canvas, ctx, x + 2.0f * pitch, p.px(216.0f), cw, "Sub", static_cast<int>(std::lround(sub * 100.0f)),
                  sub);
            gauge(canvas, ctx, x + 3.0f * pitch, p.px(216.0f), cw, "Noise",
                  static_cast<int>(std::lround(noise * 100.0f)), noise);
        };
        p.onTick = [&ctx, last = 0.0f]() mutable {
            const auto& wave = ctx.model.visuals().oscWave;
            float sum = ctx.model.get(ParamId::oscBalance) + ctx.model.get(ParamId::subLevel) * 1.3f +
                        ctx.model.get(ParamId::noiseLevel) * 1.7f;
            for (std::size_t i = 0; i < wave.size(); i += 4)
                sum += wave[i] * static_cast<float>(i + 1);
            const bool changed = sum != last;
            last = sum;
            return changed;
        };
    } else if (which == 1) {
        p.tokens(ParamId::osc2Mode);
        p.chooser(ParamId::osc2Wave, "TABLE");
        p.tape(ParamId::oscBalance, "BALANCE  \xc2\xb7  OSC 1 / OSC 2");
        p.tape(ParamId::osc2Semi, "SEMITONES");
        p.tape(ParamId::osc2Fine, "FINE");
        p.tape(ParamId::syncAmount, "HARD SYNC", true);
        p.tape(ParamId::fmAmount, "PHASE FM", true);
        p.tape(ParamId::ringMod, "RING MOD", true);
    } else {
        p.tokens(ParamId::subShape, "SUB SHAPE");
        p.setNote("Direct shapes bypass the filters and stay mono.");
        p.tape(ParamId::subLevel, "SUB LEVEL");
        p.tape(ParamId::noiseLevel, "NOISE");
    }
    return page;
}

std::unique_ptr<Page> filterPage(Context& ctx, int which) {
    const bool first = which == 0;
    auto page =
        std::make_unique<Page>(ctx, first ? "FILTER 1  \xc2\xb7  FOCUS" : "FILTER 2  \xc2\xb7  FOCUS", [&ctx, first] {
            return choiceName(ctx, first ? ParamId::filt1Type : ParamId::filt2Type);
        });
    Page& p = *page;
    p.tokens(first ? ParamId::filt1Type : ParamId::filt2Type, nullptr, 11.5f, 12.0f);
    if (first) {
        p.toggle(ParamId::ladderPreSat, "Saturate after pole 1");
        p.toggle(ParamId::cutoffLink, "Link cutoff to Filter 2");
        p.tape(ParamId::cutoff1, "CUTOFF").setLive([&ctx] { return ctx.model.visuals().effCutoff1; });
        p.tape(ParamId::res1, "RESONANCE");
        p.tape(ParamId::filtEnvAmt, "ENVELOPE");
        p.tape(ParamId::keyTrack, "KEY TRACK");
    } else {
        p.toggle(ParamId::cutoffLink, "Follow Filter 1 cutoff");
        p.tape(ParamId::cutoff2, "CUTOFF").setLive([&ctx] { return ctx.model.visuals().effCutoff2; });
        p.tape(ParamId::res2, "RESONANCE");
        p.tape(ParamId::filtEnvAmt, "ENVELOPE  \xc2\xb7  SHARED");
        p.tape(ParamId::keyTrack, "KEY TRACK  \xc2\xb7  SHARED");
    }
    envelopeZone(p, "FILTER ENVELOPE", ParamId::filtAttack, ParamId::filtDecay, ParamId::filtSustain,
                 ParamId::filtRelease, [&ctx] { return ctx.model.visuals().envFiltValue; });
    return page;
}

std::unique_ptr<Page> saturatePage(Context& ctx) {
    auto page =
        std::make_unique<Page>(ctx, "SATURATE  \xc2\xb7  FOCUS", [&ctx] { return choiceName(ctx, ParamId::satType); });
    Page& p = *page;
    p.tokens(ParamId::satType, nullptr, 11.5f, 11.0f);
    p.toggle(ParamId::satPost, "Saturate after Filter 2");
    p.tape(ParamId::drive, "DRIVE").setLive([&ctx] { return ctx.model.visuals().effDrive; });
    p.tape(ParamId::filterBalance, "FILTER BALANCE").setLive([&ctx] { return ctx.model.visuals().effFilterBal; });
    auto& character = p.own<TokenRow>(ctx, ParamId::vintageAir, 12.0f, 14.0f, 24.0f);

    struct Shape {
        std::array<float, 256> cycle{};
        std::array<float, 6> harmonics{};
        float key = -1.0f;
    };
    auto shape = std::make_shared<Shape>();
    p.onLayout = [&p, &character] { character.setBounds(p.px(kCentreX), p.px(168.0f), p.px(kCentreW), p.px(60.0f)); };
    p.onTick = [&ctx, shape] {
        const int type = static_cast<int>(std::lround(ctx.model.get(ParamId::satType)));
        const float drive = ctx.model.get(ParamId::drive);
        const float key = static_cast<float>(type) * 10.0f + drive;
        if (key == shape->key)
            return false;
        shape->key = key;
        Engine::saturatorCycle(static_cast<SatType>(type), drive, shape->cycle.data(),
                               static_cast<int>(shape->cycle.size()));
        // Harmonic content of the shaped sine, relative to its fundamental.
        std::array<float, 8> mag{};
        const float n = static_cast<float>(shape->cycle.size());
        for (int k = 1; k <= 7; ++k) {
            float re = 0.0f, im = 0.0f;
            for (std::size_t i = 0; i < shape->cycle.size(); ++i) {
                const float ph = 6.2831853f * static_cast<float>(k) * static_cast<float>(i) / n;
                re += shape->cycle[i] * std::cos(ph);
                im -= shape->cycle[i] * std::sin(ph);
            }
            mag[static_cast<std::size_t>(k)] = std::sqrt(re * re + im * im) * 2.0f / n;
        }
        for (std::size_t h = 0; h < shape->harmonics.size(); ++h) {
            const float rel = mag[h + 2] / std::max(mag[1], 1.0e-5f);
            shape->harmonics[h] = std::clamp((20.0f * std::log10(std::max(rel, 1.0e-6f)) + 66.0f) / 66.0f, 0.0f, 1.0f);
        }
        return true;
    };
    p.onDraw = [&p, &ctx, shape](visage::Canvas& canvas) {
        caps(canvas, ctx, "CHARACTER", p.px(kCentreX), p.px(150.0f), p.px(12.0f), 0.5f);
        caps(canvas, ctx, "TRANSFER", p.px(kRightX), p.px(24.0f), p.px(12.0f), 0.5f);
        const float x = p.px(kRightX), y = p.px(46.0f), size = p.px(150.0f);
        const float line = std::max(1.0f, p.px(0.7f));
        hline(canvas, x, y + size * 0.5f, size, line, colour::inkA(0.14f));
        vline(canvas, x + size * 0.5f, y, size, line, colour::inkA(0.14f));
        for (int d = 0; d < 20; ++d) { // identity, dashed
            const float t0 = static_cast<float>(d) / 20.0f, t1 = t0 + 0.02f;
            canvas.setColor(colour::inkA(0.3f));
            canvas.segment(x + size * t0, y + size * (1.0f - t0), x + size * t1, y + size * (1.0f - t1), line, true);
        }
        // The rising half of the cycle traces the curve from -1 to +1.
        float peak = 1.0f;
        for (float v : shape->cycle)
            peak = std::max(peak, std::abs(v));
        visage::Path path;
        const int n = static_cast<int>(shape->cycle.size());
        for (int i = -n / 4; i <= n / 4; ++i) {
            const auto idx = static_cast<std::size_t>((i + n) % n);
            const float in = std::sin(6.2831853f * static_cast<float>(i) / static_cast<float>(n));
            const float px_ = x + size * (in + 1.0f) * 0.5f;
            const float py_ = y + size * 0.5f - shape->cycle[idx] / peak * size * 0.5f;
            if (i == -n / 4)
                path.moveTo(px_, py_);
            else
                path.lineTo(px_, py_);
        }
        canvas.setColor(colour::inkA(0.16f));
        canvas.stroke(path, 0.0f, 0.0f, p.width(), p.height(), p.px(5.0f));
        canvas.setColor(colour::ink);
        canvas.stroke(path, 0.0f, 0.0f, p.width(), p.height(), p.px(1.5f));
        caps(canvas, ctx, "IN", x + size - p.px(14.0f), y + size + p.px(4.0f), p.px(12.0f), 0.4f, 8.0f);
        caps(canvas, ctx, "OUT", x, y - p.px(1.0f), p.px(12.0f), 0.4f, 8.0f);

        const float hx = p.px(kRightX + 186.0f);
        caps(canvas, ctx, "HARMONICS", hx, p.px(24.0f), p.px(12.0f), 0.5f);
        for (std::size_t h = 0; h < shape->harmonics.size(); ++h) {
            const float bx = hx + p.px(4.0f + 20.0f * static_cast<float>(h));
            const float bw = std::max(1.5f, p.px(1.8f));
            canvas.setColor(colour::inkA(0.12f));
            canvas.rectangle(bx, y, bw, size);
            const float level = shape->harmonics[h];
            // Coloured by where that harmonic of a 155 Hz note lands in the spectrum.
            canvas.setColor(spectralArgb(hzToSpec(155.0f * static_cast<float>(h + 2))));
            canvas.rectangle(bx, y + size * (1.0f - level), bw, size * level);
            text(canvas, ctx, std::to_string(h + 2), bx - p.px(8.0f), y + size + p.px(4.0f), p.px(18.0f), p.px(12.0f),
                 9.0f, 0.5f, Weight::regular, visage::Font::kCenter);
        }
    };
    return page;
}

std::unique_ptr<Page> spacePage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "SPACE  \xc2\xb7  FOCUS", [] { return std::string("Space"); });
    Page& p = *page;
    p.setNote("Phaser, chorus, tape delay and reverb,\nin that order.");
    p.tape(ParamId::phaserMix, "PHASER");
    p.tape(ParamId::phaserRate, "PHASER RATE");
    p.tape(ParamId::chorusMix, "CHORUS");
    p.tape(ParamId::delayMix, "DELAY");
    p.tape(ParamId::delayTime, "DELAY TIME", true);
    p.tape(ParamId::reverbMix, "REVERB", true);
    p.tape(ParamId::reverbDecay, "REVERB SIZE", true);
    return page;
}

std::unique_ptr<Page> outputPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "OUT  \xc2\xb7  FOCUS", [] { return std::string("Output"); });
    Page& p = *page;
    p.tokens(ParamId::bendRange, "PITCH BEND");
    p.tokens(ParamId::octave, "OCTAVE");
    p.tokens(ParamId::quality, "OVERSAMPLING");
    p.tape(ParamId::outputGain, "OUTPUT");
    p.tape(ParamId::glide, "GLIDE");
    p.tape(ParamId::monoSubHz, "MONO BELOW");
    auto& voicing = p.own<TokenRow>(ctx, ParamId::playMode, 12.0f, 14.0f, 24.0f);
    p.onLayout = [&p, &voicing] { voicing.setBounds(p.px(kRightX), p.px(46.0f), p.px(kRightW), p.px(80.0f)); };
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "VOICING", p.px(kRightX), p.px(24.0f), p.px(12.0f), 0.5f);
        const auto& tel = ctx.model.visuals();
        hline(canvas, p.px(kRightX), p.px(150.0f), p.px(kRightW), std::max(1.0f, p.px(0.8f)), colour::inkA(0.1f));
        caps(canvas, ctx, "VOICES", p.px(kRightX), p.px(166.0f), p.px(12.0f), 0.5f);
        for (int i = 0; i < Engine::kMaxVoices; ++i) {
            const float d = p.px(7.0f);
            const float vx = p.px(kRightX + static_cast<float>(i) * 17.0f), vy = p.px(190.0f);
            if (i < tel.activeVoices) {
                canvas.setColor(colour::ink);
                canvas.circle(vx, vy, d);
            } else {
                canvas.setColor(colour::inkA(0.3f));
                canvas.ring(vx, vy, d, std::max(1.0f, p.px(0.9f)));
            }
        }
        char buf[40];
        std::snprintf(buf, sizeof buf, "Limiter  %.1f dB", static_cast<double>(-tel.gainReductionDb));
        text(canvas, ctx, buf, p.px(kRightX), p.px(216.0f), p.px(kRightW), p.px(16.0f), 11.5f,
             tel.gainReductionDb > 0.1f ? 0.95f : 0.42f);
    };
    p.onTick = [&ctx, last = -1.0f]() mutable {
        const auto& tel = ctx.model.visuals();
        const float key = static_cast<float>(tel.activeVoices) + tel.gainReductionDb;
        const bool changed = key != last;
        last = key;
        return changed;
    };
    return page;
}

std::unique_ptr<Page> envelopePage(Context& ctx, bool amp) {
    auto page = std::make_unique<Page>(ctx, amp ? "MOTION  \xc2\xb7  ENV A" : "MOTION  \xc2\xb7  ENV F",
                                       [amp] { return std::string(amp ? "Amp envelope" : "Filter envelope"); });
    Page& p = *page;
    if (amp) {
        p.setNote("Shapes the level of every voice.\nDrag the nodes or the scales.");
        p.tape(ParamId::ampAttack, "ATTACK");
        p.tape(ParamId::ampDecay, "DECAY");
        p.tape(ParamId::ampSustain, "SUSTAIN");
        p.tape(ParamId::ampRelease, "RELEASE");
        envelopeZone(
            p, "SHAPE", ParamId::ampAttack, ParamId::ampDecay, ParamId::ampSustain, ParamId::ampRelease,
            [&ctx] { return ctx.model.visuals().envAmpValue; }, 40.0f, 150.0f);
    } else {
        p.setNote("Opens both filters. Amount sets how far,\nand which way.");
        p.tape(ParamId::filtAttack, "ATTACK");
        p.tape(ParamId::filtDecay, "DECAY");
        p.tape(ParamId::filtSustain, "SUSTAIN");
        p.tape(ParamId::filtRelease, "RELEASE");
        p.tape(ParamId::filtEnvAmt, "AMOUNT");
        envelopeZone(
            p, "SHAPE", ParamId::filtAttack, ParamId::filtDecay, ParamId::filtSustain, ParamId::filtRelease,
            [&ctx] { return ctx.model.visuals().envFiltValue; }, 40.0f, 150.0f);
    }
    return page;
}

std::unique_ptr<Page> lfoPage(Context& ctx, int lane) {
    const ParamId shape = lane == 0 ? ParamId::lfo1Shape : ParamId::lfo2Shape;
    const ParamId rate = lane == 0 ? ParamId::lfo1Rate : ParamId::lfo2Rate;
    const ParamId dest = lane == 0 ? ParamId::lfo1Dest : ParamId::lfo2Dest;
    const ParamId amt = lane == 0 ? ParamId::lfo1Amt : ParamId::lfo2Amt;
    auto page = std::make_unique<Page>(ctx, lane == 0 ? "MOTION  \xc2\xb7  LFO 1" : "MOTION  \xc2\xb7  LFO 2",
                                       [&ctx, shape] { return choiceName(ctx, shape); });
    Page& p = *page;
    p.tokens(shape, nullptr, 11.5f, 12.0f);
    p.chooser(dest, "MOVES");
    p.tape(rate, "RATE").setText([&ctx, shape, rate](float v) {
        const int s = static_cast<int>(std::lround(ctx.model.get(shape)));
        return isLfoSynced(s) ? std::string(formatSyncDivision(v)) : formatValue(spec(rate), v);
    });
    p.tape(amt, "DEPTH");
    auto* editor = p.adopt(makeCurveEditor(ctx, lane));
    p.onLayout = [&p, editor] {
        editor->setBounds(p.px(kRightX - 40.0f), p.px(20.0f), p.px(kRightW + 40.0f), p.height() - p.px(30.0f));
    };
    return page;
}

std::unique_ptr<Page> matrixPage(Context& ctx) {
    auto page = std::make_unique<Page>(ctx, "MOTION  \xc2\xb7  MATRIX", [] { return std::string("Matrix"); });
    Page& p = *page;
    p.setNote("Click a source or destination to step\nthrough them; shift-click steps back.\nDrag a bar to set depth.");
    auto* editor = p.adopt(makeMatrixEditor(ctx));
    p.onLayout = [&p, editor] {
        editor->setBounds(p.px(kCentreX), p.px(40.0f), p.px(kRightX + kRightW - kCentreX), p.px(170.0f));
    };
    p.onDraw = [&p, &ctx](visage::Canvas& canvas) {
        caps(canvas, ctx, "EIGHT ROUTES", p.px(kCentreX), p.px(24.0f), p.px(12.0f), 0.5f);
    };
    return page;
}

class Deck final : public Panel {
  public:
    explicit Deck(Context& ctx) : Panel(ctx) {
        pages_.push_back(sourcePage(ctx, 0));
        pages_.push_back(sourcePage(ctx, 1));
        pages_.push_back(sourcePage(ctx, 2));
        pages_.push_back(filterPage(ctx, 0));
        pages_.push_back(saturatePage(ctx));
        pages_.push_back(filterPage(ctx, 1));
        pages_.push_back(spacePage(ctx));
        pages_.push_back(outputPage(ctx));
        pages_.push_back(envelopePage(ctx, true));
        pages_.push_back(envelopePage(ctx, false));
        pages_.push_back(lfoPage(ctx, 0));
        pages_.push_back(lfoPage(ctx, 1));
        pages_.push_back(matrixPage(ctx));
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
        canvas.setColor(colour::bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
    }

  private:
    std::size_t wanted() const {
        switch (context_.focus) {
        case Focus::source:
            return static_cast<std::size_t>(std::clamp(context_.sourceTab, 0, 2));
        case Focus::filter1:
            return 3;
        case Focus::saturate:
            return 4;
        case Focus::filter2:
            return 5;
        case Focus::space:
            return 6;
        case Focus::output:
            return 7;
        case Focus::motion:
            return 8 + static_cast<std::size_t>(context_.motionTab);
        }
        return 3;
    }

    // The incoming page rises a few pixels as it fades in.
    void place() {
        const float t = smoothstep(reveal_.value);
        auto& page = *pages_[current_];
        page.setBounds(0.0f, (1.0f - t) * px(10.0f), width(), height());
        page.setAlphaTransparency(reveal_.value >= 1.0f ? 1.0f : t);
    }

    std::vector<std::unique_ptr<Page>> pages_;
    std::size_t current_ = 3;
    Smooth reveal_;
};

// ---------------------------------------------------------------------------------------------
// Bottom line: the eight macros a controller sees first, and what the voice engine is doing.

class MacroBar final : public Panel {
  public:
    explicit MacroBar(Context& ctx) : Panel(ctx) {
        struct Def {
            ParamId id;
            const char* label;
        };
        static constexpr Def kDefs[] = {{ParamId::cutoff1, "CUTOFF 1"},     {ParamId::res1, "RES 1"},
                                        {ParamId::drive, "DRIVE"},          {ParamId::filterBalance, "BALANCE"},
                                        {ParamId::cutoff2, "CUTOFF 2"},     {ParamId::hyperDetune, "DETUNE"},
                                        {ParamId::hyperDensity, "DENSITY"}, {ParamId::wtMorph, "MORPH"}};
        int n = 1;
        for (const auto& def : kDefs)
            cells_.push_back(&add<MacroCell>(ctx, def.id, n++, def.label));
        cells_[0]->setLive([&ctx] { return ctx.model.visuals().effCutoff1; });
        cells_[2]->setLive([&ctx] { return ctx.model.visuals().effDrive; });
        cells_[3]->setLive([&ctx] { return ctx.model.visuals().effFilterBal; });
        cells_[4]->setLive([&ctx] { return ctx.model.visuals().effCutoff2; });
        cells_[5]->setLive([&ctx] { return ctx.model.visuals().effDetune; });
        cells_[7]->setLive([&ctx] { return ctx.model.visuals().effMorph; });
    }

    void resized() override {
        for (std::size_t i = 0; i < cells_.size(); ++i)
            cells_[i]->setBounds(px(60.0f + 124.0f * static_cast<float>(i)), px(14.0f), px(108.0f), px(30.0f));
    }

    void tick() override {
        const auto& tel = context_.model.visuals();
        const float key = static_cast<float>(tel.activeNote) * 31.0f + static_cast<float>(tel.activeVoices) +
                          context_.model.get(ParamId::playMode) * 7.0f + context_.model.get(ParamId::quality) * 3.0f;
        if (key != key_) {
            key_ = key;
            redraw();
        }
    }

    void draw(visage::Canvas& canvas) override {
        canvas.setColor(colour::bg);
        canvas.rectangle(0.0f, 0.0f, width(), height());
        hline(canvas, 0.0f, 0.5f, width(), 1.0f, colour::inkA(0.07f));
        const auto& tel = context_.model.visuals();
        static constexpr const char* kNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        std::string line;
        if (tel.activeNote >= 0)
            line = std::string(kNames[tel.activeNote % 12]) + std::to_string(tel.activeNote / 12 - 1) + "     ";
        line += choiceName(context_, ParamId::playMode) + "     " + std::to_string(std::max(0, tel.activeVoices)) +
                " / 16     " + choiceName(context_, ParamId::quality) + " OS";
        text(canvas, context_, line, width() - px(44.0f) - px(260.0f), px(13.0f), px(260.0f), px(18.0f), 11.0f, 0.5f,
             Weight::regular, visage::Font::kRight);
    }

  private:
    std::vector<MacroCell*> cells_;
    float key_ = -1.0f;
};

} // namespace

std::unique_ptr<Panel> makeDeck(Context& context) { return std::make_unique<Deck>(context); }
std::unique_ptr<Panel> makeMacroBar(Context& context) { return std::make_unique<MacroBar>(context); }

} // namespace vl::ui
