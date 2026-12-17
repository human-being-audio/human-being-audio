// SPDX-License-Identifier: GPL-3.0-or-later
#include "hba/kit/sample_engine.h"

#include "hba/kit/text.h"

#include <hba/core/hash.h>
#include <hba/dsp/spectral_envelope.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <string>

namespace hba::kit::engines {

namespace grid = hba::dsp::hit;
using hba::ui::colour::withAlpha;

namespace {

float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }

float value(Model& model, int id, bool played) {
    if (id < 0)
        return 0.0f;
    return played ? model.played(id) : model.get(id);
}

// What a ground is drawn from, as a float a frame keeps (hba::kit::Key's).
float keyOf(const hba::core::Fnv1a& h) { return static_cast<float>(h.value() % 16777213ull); }

template <class T> void mix(hba::core::Fnv1a& h, T v) { h.add(v); }

// Seconds of a sound along the bottom of a plot that runs over it linearly, labels at least 56 px apart.
std::vector<GridLine> secondsLines(double seconds, float plotWidth, float px56) {
    std::vector<GridLine> out;
    if (!(seconds > 0.0))
        return out;
    const double least = seconds * static_cast<double>(px56 / std::max(1.0f, plotWidth));
    double step = 60.0;
    for (const double n : {0.01, 0.02, 0.05, 0.1, 0.2, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0})
        if (n >= least) {
            step = n;
            break;
        }
    for (double at = step; at < seconds - step * 0.3; at += step) {
        char label[16];
        std::snprintf(label, sizeof label, step < 0.1 ? "%.2f" : step < 1.0 ? "%.1f" : "%.0f", at);
        out.push_back({static_cast<float>(at), label, false});
    }
    return out;
}

double hann(double t) {
    const double s = std::sin(std::numbers::pi * std::clamp(t, 0.0, 1.0));
    return s * s;
}

// A grain's window outlined `h` either side of `y`: it reads `span` (a fraction of the sound, negative backwards) from
// `from`, each point where `place` puts it (wrapped into a loop), as high as `shape` at how far along it is. A wrap is
// a break in the outline, not a line across the loop. A narrow window takes no fewer than `fewest` steps.
template <class Shape, class Place>
void outline(visage::Canvas& canvas, const Graph& g, double from, double span, float y, float h, Shape shape,
             Place place, unsigned argb, float thickness, int fewest = 24) {
    if (!(std::abs(span) > 0.0))
        return;
    const int steps =
        std::clamp(static_cast<int>(std::abs(g.toX(static_cast<float>(span)) - g.toX(0.0f)) / g.px(2.0f)), fewest, 160);
    canvas.setColor(argb);
    double was = place(from);
    float px = g.toX(static_cast<float>(was)), top = y, bottom = y;
    for (int i = 1; i <= steps; ++i) {
        const double t = static_cast<double>(i) / steps;
        const double at = place(from + span * t);
        const auto a = static_cast<float>(shape(t));
        const float x = g.toX(static_cast<float>(at));
        if (std::abs((at - was) - span / steps) < 0.5 * std::abs(span) / steps) {
            canvas.segment(px, top, x, y - h * a, thickness, true);
            canvas.segment(px, bottom, x, y + h * a, thickness, true);
        }
        was = at;
        px = x;
        top = y - h * a;
        bottom = y + h * a;
    }
}

// A bracket from x0 to x1 at y, ticked at either end: what a handle at x1 measures from x0.
void bracket(visage::Canvas& canvas, float x0, float x1, float y, float tick, unsigned argb, float thickness) {
    if (x1 < x0)
        std::swap(x0, x1);
    hline(canvas, x0, y, x1 - x0, thickness, argb);
    vline(canvas, x0, y - tick, 2.0f * tick, thickness, argb);
}

void drawWave(visage::Canvas& canvas, const Wave& wave, float x, float y, float w, float h, unsigned argb) {
    if (wave.empty())
        return;
    const auto n = wave.low.size();
    canvas.setColor(argb);
    const float column = w / static_cast<float>(n);
    for (std::size_t i = 0; i < n; ++i) {
        const float lo = std::clamp(wave.low[i], -1.0f, 1.0f), hi = std::clamp(wave.high[i], -1.0f, 1.0f);
        const float top = y + h * 0.5f * (1.0f - hi), bottom = y + h * 0.5f * (1.0f - lo);
        canvas.rectangle(x + column * static_cast<float>(i), top, std::max(1.0f, column), std::max(1.0f, bottom - top));
    }
}

void drawMessage(visage::Canvas& canvas, const Graph& g, const std::string& said) {
    text(canvas, g.context(), said, g.plotX(), g.plotY() + g.plotH() * 0.5f - g.px(10.0f), g.plotW(), g.px(20.0f),
         11.5f, 0.45f, Weight::regular, visage::Font::kCenter);
}

// The region a hit plays, shaded on a plot that runs over the whole sound (`unit` places a fraction of it), its start
// the brighter edge whichever way it plays.
template <class Unit> void drawRegion(visage::Canvas& canvas, const Graph& g, const Sound& s, Unit unit) {
    const auto& t = g.context().theme;
    const float th = std::max(1.0f, g.px(1.0f));
    const float x0 = g.toX(unit(s.lo())), x1 = g.toX(unit(s.hi()));
    canvas.setColor(t.bgA(0.55f));
    canvas.rectangle(g.plotX(), g.plotY(), std::max(0.0f, x0 - g.plotX()), g.plotH());
    canvas.rectangle(x1, g.plotY(), std::max(0.0f, g.plotX() + g.plotW() - x1), g.plotH());
    vline(canvas, g.toX(unit(s.start)), g.plotY(), g.plotH(), th, t.inkA(0.45f));
    vline(canvas, g.toX(unit(s.end)), g.plotY(), g.plotH(), th, t.inkA(0.25f));
}

void drawHead(visage::Canvas& canvas, const Graph& g, float x) {
    vline(canvas, x, g.plotY(), g.plotH(), std::max(1.0f, g.px(1.4f)), g.context().theme.ink);
}

} // namespace

double Sound::folded(double at) const {
    if (!looped())
        return at;
    const double a = std::min(loop, end), length = std::max(loop, end) - a;
    double x = std::fmod(at - a, length);
    if (x < 0.0)
        x += length;
    return a + x;
}

void siftCells(const grid::Cells& db, const std::function<double(double)>& gain, grid::Cells& out,
               const grid::Cells* weighed) {
    const grid::Cells& by = weighed != nullptr ? *weighed : db;
    for (int c = 0; c < grid::kColumns; ++c) {
        const auto* column = db.data() + static_cast<std::ptrdiff_t>(c) * grid::kRows;
        const auto* heard = by.data() + static_cast<std::ptrdiff_t>(c) * grid::kRows;
        auto* kept = out.data() + static_cast<std::ptrdiff_t>(c) * grid::kRows;
        const float loudest = *std::max_element(heard, heard + grid::kRows);
        for (int r = 0; r < grid::kRows; ++r) {
            const double g = gain ? gain(static_cast<double>(heard[r] - loudest)) : 1.0;
            kept[r] = g > 0.0 ? std::max(grid::kFloorDb, column[r] + static_cast<float>(20.0 * std::log10(g)))
                              : grid::kFloorDb;
        }
    }
}

double sizeFor(const std::function<double(double, double)>& grainSeconds, double seconds, double pitch, double lo,
               double hi) {
    if (!grainSeconds)
        return std::clamp(seconds, lo, hi);
    if (seconds <= grainSeconds(lo, pitch))
        return lo;
    if (seconds >= grainSeconds(hi, pitch))
        return hi;
    for (int i = 0; i < 48; ++i) {
        const double mid = 0.5 * (lo + hi);
        (grainSeconds(mid, pitch) < seconds ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

double spacingFor(const std::function<double(double, double)>& tapSeconds, double seconds, double sizeSeconds,
                  double lo, double hi) {
    if (!tapSeconds)
        return lo;
    if (seconds <= tapSeconds(lo, sizeSeconds))
        return lo;
    if (seconds >= tapSeconds(hi, sizeSeconds))
        return hi;
    for (int i = 0; i < 48; ++i) {
        const double mid = 0.5 * (lo + hi);
        (tapSeconds(mid, sizeSeconds) < seconds ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

Peak loudest(const Partial& partial) {
    Peak out;
    float best = 0.0f;
    const auto n = std::min(partial.hz.size(), partial.level.size());
    for (std::size_t f = 0; f < n; ++f)
        if (partial.hz[f] > 0.0f && partial.level[f] > best) {
            best = partial.level[f];
            out = {static_cast<int>(f), partial.hz[f]};
        }
    return out;
}

// ---- Granular ---------------------------------------------------------------------------------------------------

GranularPicture::GranularPicture(Context& context, GranularSetup setup)
    : Panel(context), setup_(std::move(setup)),
      ground_(add<hit::Layer>(
          context, [this](visage::Canvas& canvas) { paintGround(canvas); }, [this] { return groundKey(); })),
      graph_(add<Graph>(context)) {
    setName("Grains");
    auto& g = graph_;
    g.setInsets(6.0f, 26.0f, 6.0f, 18.0f);
    g.watch = [this] { return groundKey(); };
    g.animate = [this] { return context_.model.sounding() || sound_.head >= 0.0f; };
    g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paintLive(canvas, graph); };
    auto& model = context_.model;

    // A grain's length, measured from Start the way the hit plays: the window its first grain reads, as much of the
    // sound as a grain reads at the pitch it plays.
    Graph::Handle size = handle(model, "Size", setup_.size, -1);
    size.place = [this](bool played) {
        const double span = sound_.seconds > 0.0 ? grainSpan(played) / sound_.seconds : 0.0;
        return visage::Point{clamp01(sound_.start + sound_.direction() * static_cast<float>(span)), 0.86f};
    };
    size.pick = [this](visage::Point u) {
        const auto& info = context_.model.param(setup_.size);
        const double seconds = sound_.direction() * (static_cast<double>(u.x) - sound_.start) * sound_.seconds;
        const double s = sizeFor(setup_.grainSeconds, seconds, sound_.pitch, static_cast<double>(info.min) * 0.001,
                                 static_cast<double>(info.max) * 0.001);
        context_.model.set(setup_.size, std::clamp(static_cast<float>(s * 1000.0), info.min, info.max));
    };
    size.shown = [this] { return sound_.seconds > 0.0 && setup_.size >= 0; };
    g.addHandle(std::move(size));

    // How far apart the taps read: the head, once every tap has begun, is that many spacings past Start, where the
    // last tap begins.
    Graph::Handle spacing = handle(model, "Spacing", setup_.spacing, -1);
    spacing.place = [this](bool played) {
        const double span = sound_.seconds > 0.0 ? tapSeconds(played) / sound_.seconds * spacings(played) : 0.0;
        return visage::Point{clamp01(sound_.start + sound_.direction() * static_cast<float>(span)), 0.14f};
    };
    spacing.pick = [this](visage::Point u) {
        const auto& info = context_.model.param(setup_.spacing);
        const double seconds =
            sound_.direction() * (static_cast<double>(u.x) - sound_.start) * sound_.seconds / spacings(false);
        const double s = spacingFor(setup_.tapSeconds, seconds, sizeSeconds(false), static_cast<double>(info.min),
                                    static_cast<double>(info.max));
        context_.model.set(setup_.spacing, static_cast<float>(s));
    };
    spacing.shown = [this] { return sound_.seconds > 0.0 && setup_.spacing >= 0 && setup_.tapSeconds; };
    g.addHandle(std::move(spacing));
}

void GranularPicture::resized() {
    ground_.setBounds(0.0f, 0.0f, width(), height());
    graph_.setBounds(0.0f, 0.0f, width(), height());
}

void GranularPicture::tick() {
    if (isDrawing())
        refresh();
}

void GranularPicture::refresh() {
    if (setup_.sound)
        sound_ = setup_.sound();
    shares_.clear();
    if (sound_.head >= 0.0f && setup_.tapShares)
        shares_ = setup_.tapShares();
    const float k = setup_.key ? setup_.key() : 0.0f;
    if (k != waveKey_ && setup_.wave) {
        waveKey_ = k;
        wave_ = setup_.wave();
    }
}

double GranularPicture::sizeSeconds(bool played) {
    return static_cast<double>(value(context_.model, setup_.size, played)) * 0.001;
}
double GranularPicture::tapSeconds(bool played) {
    if (!setup_.tapSeconds || setup_.spacing < 0)
        return 0.0;
    return setup_.tapSeconds(static_cast<double>(value(context_.model, setup_.spacing, played)), sizeSeconds(played));
}
double GranularPicture::tapGain(int tap) const { return setup_.tapGain ? setup_.tapGain(tap) : 1.0; }
double GranularPicture::grainSpan(bool played) {
    const double size = sizeSeconds(played);
    return setup_.grainSeconds ? setup_.grainSeconds(size, sound_.pitch) : size;
}
int GranularPicture::taper(bool played) {
    return setup_.taper < 0 ? 0 : static_cast<int>(std::lround(value(context_.model, setup_.taper, played)));
}
double GranularPicture::windowAt(double x, bool played) {
    return setup_.window ? setup_.window(taper(played), x) : hann(x);
}
int GranularPicture::taps(bool played) {
    if (setup_.taps < 0)
        return 1;
    return 1 + static_cast<int>(std::lround(value(context_.model, setup_.taps, played)));
}
int GranularPicture::spacings(bool played) { return std::max(1, taps(played) - 1); }

double GranularPicture::tapShare(int tap) {
    if (tap < 0 || static_cast<std::size_t>(tap) >= shares_.size() || !(sound_.seconds > 0.0))
        return 1.0;
    const double head = sound_.head, start = sound_.start;
    const bool looping = sound_.looped() && head >= std::min(sound_.loop, sound_.end) - 1.0e-6 &&
                         head <= std::max(sound_.loop, sound_.end) + 1.0e-6;
    const double apart = tapSeconds(true) / sound_.seconds;
    const bool begun = tap == 0 || looping || sound_.direction() * (head - start) >= apart * tap - 1.0e-9;
    return begun ? std::clamp(static_cast<double>(shares_[static_cast<std::size_t>(tap)]), 0.0, 1.0) : 1.0;
}

bool GranularPicture::thinned() {
    for (int k = 0; k < taps(true); ++k)
        if (tapShare(k) < 1.0)
            return true;
    return false;
}

std::vector<GrainWindow> GranularPicture::liveWindows() {
    std::vector<GrainWindow> out;
    if (!(sound_.seconds > 0.0) || sound_.head < 0.0f || !setup_.grains)
        return out;
    for (const auto& grain : setup_.grains()) {
        const double age = std::clamp(static_cast<double>(grain.age), 0.0, 1.0), left = 1.0 - age;
        if (left < 1.0e-4)
            continue;
        const double span = static_cast<double>(grain.seconds) / sound_.seconds / left;
        out.push_back({static_cast<double>(grain.at) - span * age, span, age, static_cast<double>(grain.level),
                       grain.taper, grain.tap});
    }
    return out;
}

std::vector<TapRead> GranularPicture::tapReads(bool played) {
    std::vector<TapRead> out;
    if (!(sound_.seconds > 0.0))
        return out;
    const int n = taps(played);
    const double dir = sound_.direction(), apart = tapSeconds(played) / sound_.seconds;
    const double length = std::abs(static_cast<double>(sound_.end) - sound_.start);
    const double head = sound_.start + dir * std::min(length, apart * (n - 1));
    const bool looping = sound_.looped() && head >= std::min(sound_.loop, sound_.end) - 1.0e-9 &&
                         head <= std::max(sound_.loop, sound_.end) + 1.0e-9;
    for (int k = 0; k < n; ++k) {
        const double at = head - dir * apart * k, share = played ? tapShare(k) : 1.0;
        if (looping) {
            out.push_back({sound_.folded(at), tapGain(k), k, share});
            continue;
        }
        if (dir * (at - sound_.start) < -1.0e-9)
            break;
        out.push_back({at, tapGain(k), k, share});
    }
    return out;
}

float GranularPicture::groundKey() {
    hba::core::Fnv1a h;
    mix(h, waveKey_);
    mix(h, sound_.seconds);
    mix(h, sound_.start);
    mix(h, sound_.end);
    mix(h, sound_.loop);
    mix(h, sound_.pitch);
    const float size = value(context_.model, setup_.size, true), spacing = value(context_.model, setup_.spacing, true);
    const int n = taps(true);
    mix(h, size);
    mix(h, spacing);
    mix(h, n);
    mix(h, taper(true));
    // Each tap's share to a 32nd: a share that wavers as the budget follows a read's cost redraws no more often.
    for (int k = 0; k < n; ++k)
        mix(h, static_cast<int>(std::lround(tapShare(k) * 32.0)));
    mix(h, context_.scale);
    mix(h, width());
    mix(h, height());
    return keyOf(h);
}

void GranularPicture::paintGround(visage::Canvas& canvas) {
    const Graph& g = graph_;
    const auto& t = context_.theme;
    if (!(sound_.seconds > 0.0) || wave_.empty()) {
        drawMessage(canvas, g, "No sound");
        return;
    }
    const float x = g.plotX(), y = g.plotY() + g.px(14.0f), w = g.plotW(), h = g.plotH() - g.px(28.0f);
    const auto seconds = static_cast<float>(sound_.seconds);
    drawGrid(canvas, g, Axis{0.0f, seconds}, secondsLines(sound_.seconds, w, g.px(56.0f)), Axis{}, {});
    hline(canvas, x, y + h * 0.5f, w, std::max(1.0f, g.px(1.0f)), t.inkA(0.08f));
    drawWave(canvas, wave_, x, y, w, h, t.inkA(0.3f));
    drawRegion(canvas, g, sound_, [](float f) { return f; });

    // One grain for each tap, behind the head, as loud as the law makes it and dimmer by as much of its grains as the
    // budget thins, read the way the hit plays with the window its taper draws and wrapped into the loop as the engine
    // wraps it; the head's drawn last, on top.
    const float th = std::max(1.0f, g.px(1.0f));
    const double dir = sound_.direction();
    const double size = grainSpan(true) / sound_.seconds, apart = tapSeconds(true) / sound_.seconds;
    const auto reads = tapReads(true);
    const bool looping = !reads.empty() && sound_.looped() && reads.front().at >= std::min(sound_.loop, sound_.end) &&
                         reads.front().at <= std::max(sound_.loop, sound_.end);
    const int shape = taper(true);
    const auto along = [this, shape](double x) { return setup_.window ? setup_.window(shape, x) : hann(x); };
    for (auto read = reads.rbegin(); read != reads.rend(); ++read)
        outline(
            canvas, g, read->at, dir * size, y + h * 0.5f, h * 0.5f, along,
            [this, looping](double at) { return std::clamp(looping ? sound_.folded(at) : at, 0.0, 1.0); },
            t.accentA(0.75f * static_cast<float>(read->level * read->share)), th);
    // What Size measures, the hit's first grain from Start, and Spacing, the last step from tap 1 up to the head.
    const float x0 = g.toX(sound_.start);
    bracket(canvas, x0, g.toX(clamp01(sound_.start + static_cast<float>(dir * size))), g.toY(0.86f), g.px(4.0f),
            t.inkA(0.4f), th);
    if (setup_.tapSeconds && setup_.spacing >= 0) {
        const double to = sound_.start + dir * apart * spacings(true);
        bracket(canvas, g.toX(clamp01(static_cast<float>(to - dir * apart))), g.toX(clamp01(static_cast<float>(to))),
                g.toY(0.14f), g.px(4.0f), t.inkA(0.4f), th);
    }
}

std::string GranularPicture::caption() {
    auto& model = context_.model;
    std::string text;
    if (setup_.size >= 0)
        text = "Size " + model.format(setup_.size, value(model, setup_.size, true)) + "  \xc2\xb7  ";
    if (setup_.density >= 0)
        text += model.format(setup_.density, value(model, setup_.density, true)) + " overlapping  \xc2\xb7  ";
    const int n = taps(true);
    return text + std::to_string(n) + (n == 1 ? " tap" : " taps");
}

void GranularPicture::paintLive(visage::Canvas& canvas, Graph& graph) {
    const auto& t = context_.theme;
    if (!(sound_.seconds > 0.0))
        return;
    const std::string said = caption();
    drawCaption(canvas, graph, said);
    if (thinned())
        caps(canvas, context_, "  \xc2\xb7  thinned", graph.plotX() + capsWidth(context_, said), graph.px(1.0f),
             graph.px(12.0f), 0.32f);
    if (sound_.head < 0.0f || !setup_.grains)
        return;
    // The grains sounding now: each one's whole window, from where it began to where it ends (wrapped into the loop
    // where it reads in one), and a stem where it reads, as high as the gain it sounds at: on its window, or under it
    // where a crossing or a cut fades it.
    const float y = graph.plotY() + graph.px(14.0f), h = graph.plotH() - graph.px(28.0f), mid = y + h * 0.5f;
    const float hair = std::max(1.0f, graph.px(1.0f)), stem = std::max(1.0f, graph.px(2.0f));
    const double lo = std::min(sound_.loop, sound_.end), hi = std::max(sound_.loop, sound_.end);
    for (const auto& w : liveWindows()) {
        const double at = w.from + w.span * w.age;
        const bool looping = sound_.looped() && at >= lo - 1.0e-6 && at <= hi + 1.0e-6;
        const auto alpha = static_cast<float>(tapGain(w.tap));
        const auto place = [this, looping](double x) { return std::clamp(looping ? sound_.folded(x) : x, 0.0, 1.0); };
        outline(
            canvas, graph, w.from, w.span, mid, h * 0.5f,
            [this, &w](double x) { return setup_.window ? setup_.window(w.taper, x) : hann(x); }, place,
            t.accentA(0.3f * alpha), hair, 6);
        const float x = graph.toX(static_cast<float>(place(at))), a = h * 0.5f * clamp01(static_cast<float>(w.level));
        canvas.setColor(t.accentA(0.85f * alpha));
        canvas.rectangle(x - 0.5f * stem, mid - a, stem, 2.0f * a);
    }
    drawHead(canvas, graph, graph.toX(clamp01(sound_.head)));
}

// ---- Additive ---------------------------------------------------------------------------------------------------

AdditivePicture::AdditivePicture(Context& context, AdditiveSetup setup)
    : Panel(context), setup_(std::move(setup)),
      ground_(add<hit::Layer>(
          context, [this](visage::Canvas& canvas) { paintGround(canvas); }, [this] { return groundKey(); })),
      graph_(add<Graph>(context)) {
    setName("Partials");
    auto& g = graph_;
    g.setInsets(40.0f, 26.0f, 6.0f, 18.0f);
    g.watch = [this] { return groundKey(); };
    g.animate = [this] { return context_.model.sounding() || sound_.head >= 0.0f; };
    g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paintLive(canvas, graph); };
    auto& model = context_.model;
    const Axis freq = hit::frequencyAxis();

    // How many partials sound, strongest first: up the right edge, as much of its travel as of the range.
    Graph::Handle count = handle(model, "Partials", -1, setup_.partials);
    count.fixedX = 0.97f;
    count.shown = [this] { return ready() && setup_.partials >= 0; };
    g.addHandle(std::move(count));

    // Shift, on the strongest partial: where it sounds at the pitch the sound plays, moved by the Hz every partial
    // moves.
    Graph::Handle shift = handle(model, "Shift", -1, setup_.shift);
    shift.place = [this, freq](bool played) {
        const Peak p = model_.partials.empty() ? Peak{} : loudest(model_.partials.front());
        const auto frames = model_.partials.empty() ? std::size_t{1} : model_.partials.front().hz.size();
        const float x =
            p.frame < 0 ? 0.5f
                        : (static_cast<float>(p.frame) + 0.5f) / static_cast<float>(std::max<std::size_t>(1, frames));
        const float hz = (p.hz > 0.0f ? p.hz : 1000.0f) * pitch() + this->shift(played);
        return visage::Point{x, clamp01(freq.unit(std::max(hz, freq.min)))};
    };
    shift.pick = [this, freq](visage::Point u) {
        const Peak p = model_.partials.empty() ? Peak{} : loudest(model_.partials.front());
        const float base = (p.hz > 0.0f ? p.hz : 1000.0f) * pitch();
        const auto& info = context_.model.param(setup_.shift);
        context_.model.set(setup_.shift, std::clamp(freq.value(u.y) - base, info.min, info.max));
    };
    shift.shown = [this] { return ready() && setup_.shift >= 0; };
    g.addHandle(std::move(shift));
}

void AdditivePicture::resized() {
    ground_.setBounds(0.0f, 0.0f, width(), height());
    graph_.setBounds(0.0f, 0.0f, width(), height());
}

void AdditivePicture::tick() {
    if (isDrawing())
        refresh();
}

void AdditivePicture::refresh() {
    if (setup_.sound)
        sound_ = setup_.sound();
    const float k = setup_.key ? setup_.key() : 0.0f;
    if (k != modelKey_ && setup_.model) {
        modelKey_ = k;
        model_ = setup_.model();
    }
}

int AdditivePicture::sounding(bool played) {
    if (setup_.partials < 0)
        return static_cast<int>(model_.partials.size());
    return std::max(0, static_cast<int>(std::lround(value(context_.model, setup_.partials, played))));
}
float AdditivePicture::shift(bool played) { return value(context_.model, setup_.shift, played); }
float AdditivePicture::pitch() const { return static_cast<float>(sound_.pitch > 0.0 ? sound_.pitch : 1.0); }

float AdditivePicture::groundKey() {
    hba::core::Fnv1a h;
    mix(h, modelKey_);
    mix(h, sound_.seconds);
    mix(h, sound_.start);
    mix(h, sound_.end);
    const int n = sounding(true);
    const float moved = shift(true);
    mix(h, n);
    mix(h, moved);
    mix(h, sound_.pitch);
    mix(h, context_.scale);
    mix(h, width());
    mix(h, height());
    return keyOf(h);
}

void AdditivePicture::paintGround(visage::Canvas& canvas) {
    const Graph& g = graph_;
    const auto& t = context_.theme;
    const Axis freq = hit::frequencyAxis();
    drawGrid(canvas, g, Axis{0.0f, static_cast<float>(std::max(sound_.seconds, 1.0e-3))},
             secondsLines(sound_.seconds, g.plotW(), g.px(56.0f)), freq, frequencyLines(50.0f, 10000.0f));
    if (model_.analysing) {
        char said[64];
        std::snprintf(said, sizeof said, "Analysing the sound into partials  %d%%",
                      static_cast<int>(std::lround(clamp01(model_.progress) * 100.0f)));
        drawMessage(canvas, g, said);
        const float y = g.plotY() + g.plotH() * 0.5f + g.px(16.0f), w = g.px(160.0f);
        const float x = g.plotX() + (g.plotW() - w) * 0.5f;
        hline(canvas, x, y, w, std::max(1.0f, g.px(1.0f)), t.inkA(0.12f));
        hline(canvas, x, y, w * clamp01(model_.progress), std::max(1.0f, g.px(1.5f)), t.accentA(0.9f));
        return;
    }
    if (!ready()) {
        drawMessage(canvas, g, sound_.seconds > 0.0 ? "No partials in this sound" : "No sound");
        return;
    }
    // Each partial across the sound, as loud as it is, at the pitch the sound plays: the ones that sound in the light,
    // moved by Shift; the rest faint.
    const int n = sounding(true);
    const float moved = shift(true), ratio = pitch();
    const float th = std::max(1.0f, g.px(1.2f));
    for (int pass = 0; pass < 2; ++pass)
        for (std::size_t i = 0; i < model_.partials.size(); ++i) {
            const bool lit = static_cast<int>(i) < n;
            if (lit != (pass == 1)) // the faint ones first, under
                continue;
            const auto& p = model_.partials[i];
            const auto frames = std::min(p.hz.size(), p.level.size());
            if (frames < 2)
                continue;
            const std::size_t stride = std::max<std::size_t>(1, frames / 160);
            for (std::size_t f = 0; f + stride < frames; f += stride) {
                const std::size_t e = f + stride;
                if (!(p.hz[f] > 0.0f) || !(p.hz[e] > 0.0f))
                    continue;
                const float level = std::sqrt(clamp01(0.5f * (p.level[f] + p.level[e])));
                if (level < 0.02f)
                    continue;
                const float add = lit ? moved : 0.0f;
                const float ha = p.hz[f] * ratio + add, hb = p.hz[e] * ratio + add;
                if (ha < freq.min || hb < freq.min)
                    continue;
                const float xa = g.toX((static_cast<float>(f) + 0.5f) / static_cast<float>(frames));
                const float xb = g.toX((static_cast<float>(e) + 0.5f) / static_cast<float>(frames));
                canvas.setColor(lit ? t.accentA(0.15f + 0.85f * level) : t.inkA(0.12f * level));
                canvas.segment(xa, g.toY(clamp01(freq.unit(ha))), xb, g.toY(clamp01(freq.unit(hb))), th, true);
            }
        }
    drawRegion(canvas, g, sound_, [](float f) { return f; });
}

std::string AdditivePicture::caption() {
    if (!ready())
        return {};
    const int n = std::min(sounding(true), static_cast<int>(model_.partials.size()));
    std::string text = std::to_string(n) + " of " + std::to_string(model_.partials.size()) + " partials";
    if (setup_.shift >= 0)
        text += "  \xc2\xb7  shifted " + context_.model.format(setup_.shift, shift(true));
    return text;
}

void AdditivePicture::paintLive(visage::Canvas& canvas, Graph& graph) {
    if (!ready())
        return;
    drawCaption(canvas, graph, caption());
    if (sound_.head >= 0.0f)
        drawHead(canvas, graph, graph.toX(clamp01(sound_.head)));
}

// ---- Spectral ---------------------------------------------------------------------------------------------------

SpectralPicture::SpectralPicture(Context& context, SpectralSetup setup)
    : Panel(context), setup_(std::move(setup)), ramp_(hit::heatRamp(setup_.hue)),
      ground_(add<hit::Layer>(
          context, [this](visage::Canvas& canvas) { paintGround(canvas); }, [this] { return groundKey(); })),
      graph_(add<Graph>(context)) {
    setName("Spectrum");
    auto& g = graph_;
    g.setInsets(40.0f, 26.0f, 6.0f, 18.0f);
    g.watch = [this] { return groundKey(); };
    g.animate = [this] { return context_.model.sounding() || sound_.head >= 0.0f; };
    g.onPaint = [this](visage::Canvas& canvas, Graph& graph) { paintLive(canvas, graph); };
    auto& model = context_.model;
    const Axis freq = hit::frequencyAxis();
    const auto onFrequency = [freq](Graph::Handle& h) {
        h.yUnit = [freq](float hz) { return clamp01(freq.unit(std::max(hz, freq.min))); };
        h.yValue = [freq](float u) { return freq.value(u); };
    };

    Graph::Handle low = handle(model, "Low", -1, setup_.low);
    onFrequency(low);
    low.fixedX = 0.04f;
    low.shown = [this] { return db_ != nullptr && setup_.low >= 0; };
    g.addHandle(std::move(low));

    Graph::Handle high = handle(model, "High", -1, setup_.high);
    onFrequency(high);
    high.fixedX = 0.04f;
    high.shown = [this] { return db_ != nullptr && setup_.high >= 0; };
    g.addHandle(std::move(high));

    // Sift up the right edge: as much of its travel as of the range, the heat map showing what it keeps.
    Graph::Handle sift = handle(model, "Sift", -1, setup_.sift);
    sift.fixedX = 0.97f;
    sift.shown = [this] { return db_ != nullptr && setup_.sift >= 0; };
    g.addHandle(std::move(sift));
}

void SpectralPicture::resized() {
    ground_.setBounds(0.0f, 0.0f, width(), height());
    graph_.setBounds(0.0f, 0.0f, width(), height());
}

void SpectralPicture::tick() {
    if (isDrawing())
        refresh();
}

void SpectralPicture::refresh() {
    if (setup_.sound)
        sound_ = setup_.sound();
    const float k = setup_.key ? setup_.key() : 0.0f;
    if (k != spectrumKey_ && setup_.spectrum) {
        spectrumKey_ = k;
        db_ = setup_.spectrum();
        keptKey_ = -1.0f;
    }
}

float SpectralPicture::lift() const {
    const Axis freq = hit::frequencyAxis();
    const double ratio = sound_.pitch > 0.0 ? sound_.pitch : 1.0;
    return static_cast<float>(std::log(ratio) / std::log(static_cast<double>(freq.max / freq.min)));
}

float SpectralPicture::shapeKey() {
    auto& model = context_.model;
    hba::core::Fnv1a h;
    for (const int id : {setup_.sift, setup_.low, setup_.high, setup_.comb, setup_.formant}) {
        const float v = value(model, id, true);
        mix(h, v);
    }
    mix(h, sound_.pitch);
    return keyOf(h);
}

const grid::Cells& SpectralPicture::kept() {
    if (!db_)
        return kept_;
    const float key = shapeKey();
    if (key == keptKey_)
        return kept_;
    keptKey_ = key;
    auto& model = context_.model;
    const double sift = setup_.sift >= 0 ? static_cast<double>(value(model, setup_.sift, true)) : 0.0;
    const double low = setup_.low >= 0 ? static_cast<double>(value(model, setup_.low, true)) : 0.0;
    const double high =
        setup_.high >= 0 ? static_cast<double>(value(model, setup_.high, true)) : std::numeric_limits<double>::max();
    const double comb = setup_.comb >= 0 ? static_cast<double>(value(model, setup_.comb, true)) : 0.0;
    const double formant = setup_.formant >= 0 ? static_cast<double>(value(model, setup_.formant, true)) : 0.0;
    const double pitch = sound_.pitch > 0.0 ? sound_.pitch : 1.0;
    // Each cell as the engine weighs it before Sift, at the frequency it sounds: through Low and High, the comb and
    // the formant shift of its own frame's shape.
    std::array<double, grid::kRows> fixed{};
    for (int r = 0; r < grid::kRows; ++r) {
        const double hz = static_cast<double>(grid::rowHz(r)) * pitch;
        const double band = setup_.bandGain ? setup_.bandGain(hz, low, high) : (hz > low && hz < high ? 1.0 : 0.0);
        const double combed = setup_.combGain && comb > 0.0 ? setup_.combGain(hz, comb, pitch) : 1.0;
        fixed[static_cast<std::size_t>(r)] = band * combed;
    }
    const double ratio = std::exp2(formant / 12.0);
    hba::dsp::SpectralEnvelope shape;
    for (int c = 0; c < grid::kColumns; ++c) {
        const auto* column = db_->data() + static_cast<std::ptrdiff_t>(c) * grid::kRows;
        auto* w = weighed_.data() + static_cast<std::ptrdiff_t>(c) * grid::kRows;
        if (formant != 0.0) {
            shape.clear();
            for (int r = 0; r < grid::kRows; ++r)
                shape.add(static_cast<double>(grid::rowHz(r)) * pitch, std::pow(10.0, 0.1 * column[r]));
            shape.finish();
        }
        for (int r = 0; r < grid::kRows; ++r) {
            const double hz = static_cast<double>(grid::rowHz(r)) * pitch;
            const double gain =
                fixed[static_cast<std::size_t>(r)] * (formant != 0.0 ? shape.formantGain(hz, ratio) : 1.0);
            w[r] = column[r] + static_cast<float>(20.0 * std::log10(std::max(gain, 1.0e-12)));
        }
    }
    const auto law = setup_.siftGain;
    siftCells(*db_,
              law ? std::function<double(double)>([&law, sift](double under) { return law(under, sift); }) : nullptr,
              kept_, &weighed_);
    return kept_;
}

Axis SpectralPicture::timeAxis() const {
    return hit::timeAxis(hit::axisSeconds(static_cast<float>(std::max(sound_.seconds, 1.0e-3))));
}

float SpectralPicture::groundKey() {
    hba::core::Fnv1a h;
    mix(h, spectrumKey_);
    mix(h, sound_.seconds);
    mix(h, sound_.start);
    mix(h, sound_.end);
    mix(h, shapeKey());
    mix(h, context_.scale);
    mix(h, width());
    mix(h, height());
    return keyOf(h);
}

void SpectralPicture::paintGround(visage::Canvas& canvas) {
    const Graph& g = graph_;
    const Axis time = timeAxis(), freq = hit::frequencyAxis();
    if (db_)
        hit::paintHeat(canvas, g, time, kept(), static_cast<float>(sound_.seconds), ramp_, lift());
    drawGrid(canvas, g, time, hit::timeLines(time.max), freq, frequencyLines(50.0f, 10000.0f));
    if (!db_)
        drawMessage(canvas, g, sound_.seconds > 0.0 ? "Measuring the sound" : "No sound");
    else
        drawRegion(canvas, g, sound_,
                   [this, time](float f) { return time.unit(f * static_cast<float>(sound_.seconds)); });
}

std::string SpectralPicture::caption() {
    auto& model = context_.model;
    std::string text;
    if (setup_.low >= 0 && setup_.high >= 0)
        text = model.format(setup_.low, value(model, setup_.low, true)) + " to " +
               model.format(setup_.high, value(model, setup_.high, true));
    if (setup_.sift >= 0)
        text += (text.empty() ? "" : "  \xc2\xb7  ") + std::string("sift ") +
                model.format(setup_.sift, value(model, setup_.sift, true));
    return text;
}

float SpectralPicture::shadeAt(float yUnit) {
    auto& model = context_.model;
    const double hz = static_cast<double>(hit::frequencyAxis().value(clamp01(yUnit)));
    const double low = setup_.low >= 0 ? static_cast<double>(value(model, setup_.low, true)) : 0.0;
    const double high =
        setup_.high >= 0 ? static_cast<double>(value(model, setup_.high, true)) : std::numeric_limits<double>::max();
    const double kept = setup_.bandGain ? setup_.bandGain(hz, low, high) : (hz > low && hz < high ? 1.0 : 0.0);
    return static_cast<float>(1.0 - std::clamp(kept, 0.0, 1.0));
}

std::vector<LiveBand> SpectralPicture::liveBands() {
    if (!setup_.live || sound_.head < 0.0f)
        return {};
    const auto now = setup_.live();
    const Axis freq = hit::frequencyAxis();
    std::vector<LiveBand> out;
    for (std::size_t i = 0; i < std::min(now.hz.size(), now.db.size()); ++i) {
        const float db = std::isfinite(now.db[i]) ? now.db[i] : kLiveFloorDb;
        out.push_back({clamp01(freq.unit(now.hz[i])), clamp01(1.0f - db / kLiveFloorDb)});
    }
    return out;
}

void SpectralPicture::paintLive(visage::Canvas& canvas, Graph& graph) {
    if (!db_)
        return;
    const auto& t = context_.theme;
    auto& model = context_.model;
    const Axis freq = hit::frequencyAxis();
    // What Low and High leave, shaded by the law a pixel row at a time (rows of one shade as one), with a hairline at
    // each.
    const float th = std::max(1.0f, graph.px(1.0f));
    const float step = std::max(1.0f, graph.px(1.0f));
    const float top = graph.plotY(), foot = graph.plotY() + graph.plotH();
    float runFrom = top, runShade = -1.0f;
    const auto flush = [&](float to) {
        if (runShade > 0.0f && to > runFrom) {
            canvas.setColor(t.bgA(0.62f * runShade));
            canvas.rectangle(graph.plotX(), runFrom, graph.plotW(), to - runFrom);
        }
    };
    for (float y = top; y < foot; y += step) {
        const float shade = shadeAt(1.0f - (y + 0.5f * step - top) / graph.plotH());
        if (shade != runShade) {
            flush(y);
            runFrom = y;
            runShade = shade;
        }
    }
    flush(foot);
    // Each edge named at its far end, on the side of it the band keeps: the limit it is.
    for (const int id : {setup_.low, setup_.high})
        if (id >= 0) {
            const float y = graph.toY(clamp01(freq.unit(std::max(value(model, id, true), freq.min))));
            hline(canvas, graph.plotX(), y, graph.plotW(), th, t.accentA(0.6f));
            const bool low = id == setup_.low;
            const char* name = low ? "LOW" : "HIGH";
            const float lh = graph.px(12.0f), pad = graph.px(3.0f);
            const float lw = capsWidth(graph.context(), name, 7.5f);
            const float lx = graph.plotX() + graph.plotW() - graph.px(26.0f) - lw;
            const float ly = std::clamp(low ? y - lh - graph.px(2.0f) : y + graph.px(2.0f), top, foot - lh);
            canvas.setColor(t.bgA(0.7f));
            canvas.roundedRectangle(lx - pad, ly, lw + 2.0f * pad, lh, graph.px(2.5f));
            caps(canvas, graph.context(), name, lx, ly, lh, 0.75f, 7.5f, visage::Font::kLeft, lw);
        }
    drawCaption(canvas, graph, caption());
    if (sound_.head < 0.0f)
        return;
    const float x = graph.toX(timeAxis().unit(sound_.head * static_cast<float>(sound_.seconds)));
    // The frame sounding now, its level reaching right of the head as a spectrum turned on its side.
    if (const auto bands = liveBands(); bands.size() > 1) {
        const float reach = std::min(graph.px(56.0f), graph.plotX() + graph.plotW() - x);
        canvas.setColor(t.accentA(0.9f));
        for (std::size_t i = 1; i < bands.size(); ++i)
            canvas.segment(x + bands[i - 1].reach * reach, graph.toY(bands[i - 1].y), x + bands[i].reach * reach,
                           graph.toY(bands[i].y), graph.px(1.2f), true);
    }
    drawHead(canvas, graph, x);
}

} // namespace hba::kit::engines
