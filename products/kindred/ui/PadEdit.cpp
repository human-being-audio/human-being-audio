// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PadEdit.h"
#include <algorithm>
#include <cmath>

namespace kd::ui {
namespace {
constexpr float left = 55, right = 937, topY = 110, bottom = 389, span = right - left, high = bottom - topY;
constexpr int handleSize = 18;
constexpr Id bendHandle = 16, panorama = 32, loopBody = 33, loopOverview = 34;
bool movingLoop(Id h) { return h == loopBody || h == loopOverview; }
const Colour cyan{0xff69f5e1u}, grid{0xff262b40u};
constexpr std::array<const char*, 9> names{"Start", "End",  "Loop in", "Loop out", "Duration",
                                           "Seam",  "Time", "Level",   "Bend"};
constexpr std::array<const char*, 4> letters{"A", "H", "D", "R"};
float y(float level) { return bottom - high * level; }
double real(Id n) { return static_cast<double>(n); }
Id sample(double f) { return static_cast<Id>(std::max(0., std::floor(f + .5))); }
Text millis(double ms) {
    if (ms == 0)
        return "0 ms";
    if (ms >= 1000)
        return Text(ms / 1000, 3) + " s";
    return Text(ms, ms < 10 ? 2 : 1) + " ms";
}
void chip(Canvas& g, Rect r, Text label, bool hot, bool active = false) {
    panel(g, r.reduced(1), 8,
          active ? iris.withAlpha(.15f)
          : hot  ? soft
                 : raised,
          active ? iris.withAlpha(.55f) : ink.withAlpha(.04f));
    text(g, label, r, 16, active ? iris : ink, medium, Align::centred);
}
float amplitude(float value, float peak, bool logarithmic) {
    const float ratio = value / std::max(peak, 1.e-8f);
    return logarithmic ? std::clamp(1.f + std::log10(std::max(ratio, 1.e-4f)) / 3.f, 0.f, 1.f) : ratio;
}
// Rasterise once per print on the existing render worker. The cursor, playhead and
// breakpoint overlay can move without rebuilding thousands of paths per frame.
void raster(const PadPrint& w, Colour tint, bool logarithmic, juce::Image& raw, juce::Image& wet) {
    constexpr int half = static_cast<int>(high) - 18;
    constexpr int columns = 900;
    static_assert(PadPrint::resolution == columns * 2);
    raw = juce::Image(juce::Image::ARGB, columns, half * 2, true, juce::SoftwareImageType());
    wet = juce::Image(juce::Image::ARGB, columns, half * 2, true, juce::SoftwareImageType());
    using Bitmap = juce::Image::BitmapData;
    Bitmap dry(raw, Bitmap::writeOnly), shaped(wet, Bitmap::writeOnly);
    const auto source = Colour(0xff60698cu).getPixelARGB();
    const auto extent = [&](float v) {
        return std::clamp(juce::roundToInt(amplitude(v, w.peak, logarithmic) * half), 0, half);
    };
    // The centre brightens to show RMS, with the same height scale as the two peaks.
    std::array<juce::PixelARGB, half> core{};
    for (int y = 0; y < half; ++y) {
        const auto t = static_cast<float>(y) / half;
        core[static_cast<Id>(y)] = tint.interpolatedWith(ink, .61f * std::exp(-t * 3.8f)).getPixelARGB();
    }
    for (int i = 0; i < columns; ++i) {
        const auto& a = w.bins[static_cast<Id>(i * 2)];
        const auto& b = w.bins[static_cast<Id>(i * 2 + 1)];
        const auto frames = static_cast<float>(a.frames + b.frames);
        if (frames == 0)
            continue;
        const auto rms = extent(std::sqrt(
            (a.rms * a.rms * static_cast<float>(a.frames) + b.rms * b.rms * static_cast<float>(b.frames)) / frames));
        const auto outer = extent(std::max(a.dry, b.dry)), inner = extent(std::max(a.wet, b.wet));
        const auto hue = tint.interpolatedWith(iris, .7f * static_cast<float>(i) / columns)
                             .interpolatedWith(desk, .31f)
                             .getPixelARGB();
        const auto put = [&](Bitmap& dest, int row, juce::PixelARGB color) {
            *reinterpret_cast<juce::PixelARGB*>(dest.getPixelPointer(i, row)) = color;
        };
        for (int y = 0; y < outer; ++y) {
            put(dry, half - 1 - y, source);
            put(dry, half + y, source);
        }
        for (int y = 0; y < inner; ++y) {
            auto col = y < rms ? core[static_cast<Id>(y)] : hue;
            put(shaped, half - 1 - y, col);
            put(shaped, half + y, col);
        }
    }
}
} // namespace
PadEdit::PadEdit(Browser& b, Sampler& engine)
    : browser(b), sampler(engine), worker([](const Request& r) {
          auto p = std::make_shared<Print>();
          p->id = r.id;
          p->first = r.first;
          p->last = r.end;
          p->wave = printPad(r.audio, r.pad, r.first, r.end, r.envelope, r.keyUp, r.matched);
          p->logScale = r.logScale;
          if (r.end - r.first > 900)
              raster(p->wave, r.tint, r.logScale, p->source, p->processed);
          return p;
      }) {
    setComponentID("padEditor");
    setTitle("Sample trim and envelope");
    auto action = [&](Action& a, Text id, Text label, Text tip, std::function<void()> fn) {
        a.setup(*this, id, tip, [label](Canvas& g, Rect r, bool hot) { chip(g, r, label, hot); }, std::move(fn));
    };
    action(minus, "waveOut", Text::charToString(0x2212), "Zoom out", [this] { zoom(.5, .5); });
    action(plus, "waveIn", "+", "Zoom in", [this] { zoom(2, .5); });
    action(fit, "waveFit", "Fit", "Show the entire sound and envelope", [this] {
        first = origin;
        last = extent;
        submit();
    });
    action(attack, "waveAttack", "Attack", "Inspect the first 50 milliseconds", [this] {
        first = bounds.start;
        last = std::min(extent, first + sample(audio.rate * .05));
        submit();
    });
    scale.setup(
        *this, "waveScale", "Switch between linear and logarithmic waveform amplitude",
        [this](Canvas& g, Rect r, bool hot) { chip(g, r, db ? "dB" : "Linear", hot, db); },
        [this] {
            db = !db;
            scale.setToggleState(db, juce::dontSendNotification);
            submit();
        });
    scale.setToggleState(db, juce::dontSendNotification);
    scale.setTooltip("Waveform amplitude in dB (60 dB range) or linear. Envelope gain stays linear.");
    warp.setup({{"Repitch", "Pitch and speed change together."}, {"Stretch", "Set pitch and duration independently."}},
               [this](int index) {
                   auto p = pad;
                   p.independent = index == 1;
                   write(p);
               });
    shape.setup({{"AHDSR", "Attack, hold, decay, sustain and release."}, {"Multi", "Edit up to 12 curved segments."}},
                [this](int index) { mode(index == 1); });
    addAndMakeVisible(shape);
    addAndMakeVisible(warp);
    action(add, "addPoint", "Add point", "Split the selected segment", [this] { insert(selected, .5f); });
    action(remove, "deletePoint", "Delete", "Remove this endpoint", [this] { erase(); });
    action(hold, "sustainHere", "Hold here", "Sustain at this point until key up in Gate or Loop", [this] {
        auto p = pad;
        p.shape.sustain = selected + 1;
        write(p);
    });
    action(reset, "resetEdit", "Reset", "Reset this editing section", [this] {
        auto p = pad;
        if (env) {
            p.attack = p.hold = 0;
            p.decay = 100;
            p.sustain = 1;
            p.release = 60;
            p.fadeShot = true;
            p.shape = {};
            p.custom = false;
        } else {
            p.region = {};
            p.duration = 1;
            p.independent = true;
        }
        selected = 0;
        write(p);
    });
    for (Id i = 0; i < values.size(); ++i) {
        auto& s = values[i];
        s.setTitle(i >= 6 ? Text("Point ") + names[i] : Text(names[i]));
        s.setComponentID(names[i]);
        s.setWantsKeyboardFocus(true);
        s.setSliderStyle(juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(juce::Slider::TextBoxRight, false, 112, 34);
        s.setTextValueSuffix(i == 4 || i == 7 ? " %" : i == 8 ? "" : " ms");
        s.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour(juce::Slider::textBoxTextColourId, ink);
        watch(s);
        s.onValueChange = [this, i] {
            auto& v = values[i];
            auto value = static_cast<float>(v.getValue());
            bool changed = false;
            if (i < 4)
                changed = moveMarker(i, v.getValue() * audio.rate / 1000., v.continuing);
            else {
                auto p = pad;
                if (i == 4)
                    p.duration = value / 100;
                if (i == 5)
                    p.region.smoothMs = value;
                if (i == 6)
                    p.shape.points[selected].ms = value;
                if (i == 7)
                    p.shape.points[selected].level = value / 100;
                if (i == 8)
                    p.shape.points[selected].bend = value / 100;
                changed = write(p, v.continuing);
            }
            if (changed && i != 4) {
                const auto cue = i == 0   ? EditCue::hit
                                 : i == 1 ? EditCue::tail
                                 : i <= 5 ? EditCue::seam
                                          : EditCue::point;
                audition(cue, v.dragging);
            }
            v.continuing = (changed || v.continuing) && v.dragging;
        };
        addAndMakeVisible(s);
    }
    values[4].setRange(50, 200, .1);
    values[4].setDoubleClickReturnValue(true, 100);
    values[5].setTooltip("Blends audio before L1 into the loop tail. The graph shows the available blend.");
    values[5].setRange(0, 20, .1);
    values[5].setDoubleClickReturnValue(true, 1);
    values[6].setRange(0, 10000, .1);
    values[6].setSkewFactorFromMidPoint(120);
    values[7].setRange(0, 100, .1);
    values[8].setRange(-100, 100, 1);
    values[8].setDoubleClickReturnValue(true, 0);
}
void PadEdit::setListening(bool enabled) {
    listening = enabled;
    if (!enabled)
        cancelAudition();
}
void PadEdit::watch(Parameter& slider) {
    slider.onDragStart = [&slider] {
        slider.dragging = true;
        slider.continuing = false;
    };
    slider.onDragEnd = [this, &slider] {
        if (slider.continuing)
            browser.finishMixGesture();
        slider.dragging = false;
        slider.continuing = false;
        finishAudition();
    };
}
void PadEdit::audition(EditCue cue, bool held, Id pointIndex) {
    if (monitoring || !listening || !isVisible() || !isEnabled() || !audio.source || pending || sampler.running())
        return;
    sampler.beginEdit(slot, cue, pointIndex == none ? selected : pointIndex);
    monitoring = true;
    if (!held)
        finishAudition();
}
void PadEdit::finishAudition() {
    if (monitoring)
        sampler.endEdit();
    monitoring = false;
}
void PadEdit::cancelAudition() {
    sampler.cancelEdit();
    if (dragged)
        browser.finishMixGesture();
    monitoring = false;
    handle = none;
    dragged = false;
}
bool PadEdit::write(Pad next, bool continuous) {
    if (slot >= kPads)
        return false;
    auto mix = browser.session().kit.mix;
    if (next == mix.pads[slot]) {
        updateControls();
        return false;
    }
    mix.pads[slot] = next;
    browser.mix(mix, continuous);
    showPad(slot, env, accent);
    if (shapeChanged)
        shapeChanged();
    return pad == next;
}
void PadEdit::mode(bool multi) {
    auto p = pad;
    if (multi && !p.shape.count)
        p.shape = p.mode == Mode::shot ? p.timedCurve(bounds.end - bounds.start, audio.rate / 1000) : p.curve();
    selected = 0;
    p.custom = multi;
    write(p);
}
void PadEdit::selectPoint(Id i) {
    if (i >= count)
        return;
    selected = i;
    updateControls();
    repaint();
    if (shapeChanged)
        shapeChanged();
}
void PadEdit::insert(Id i, float part) {
    auto p = pad;
    if (!p.custom || !p.shape.split(i, part))
        return;
    selected = i;
    write(p);
}
void PadEdit::erase() {
    auto p = pad;
    auto& a = p.shape;
    if (!p.custom || a.count <= 2 || selected + 1 >= a.count)
        return;
    a.points[selected + 1].ms = std::min(10000.f, a.points[selected].ms + a.points[selected + 1].ms);
    for (Id i = selected; i + 1 < a.count; ++i)
        a.points[i] = a.points[i + 1];
    a.points[--a.count] = {};
    if (selected < a.sustain && a.sustain > 1)
        --a.sustain;
    write(p);
}
bool PadEdit::moveMarker(Id i, double f, bool continuous) {
    if (!audio.source)
        return false;
    auto p = pad;
    auto& r = p.region;
    const double len = real(audio.frames);
    auto limit = [&](Id low, Id hi) { return real(std::clamp(sample(f), low, hi)) / len; };
    if (i == 0) {
        r.start = limit(0, bounds.end - 1);
        if (bounds.loopIn == bounds.start || r.loopIn < r.start)
            r.loopIn = r.start;
        if (r.loopOut <= r.loopIn)
            r.loopOut = r.end;
    } else if (i == 1) {
        r.end = limit(bounds.start + 1, audio.frames);
        if (bounds.loopOut == bounds.end || r.loopOut > r.end)
            r.loopOut = r.end;
        if (r.loopIn >= r.loopOut)
            r.loopIn = r.start;
    } else if (i == 2)
        r.loopIn = std::max(r.start, limit(bounds.start, bounds.loopOut - 1));
    else if (i == 3)
        r.loopOut = std::min(r.end, limit(bounds.loopIn + 1, bounds.end));
    return write(p, continuous);
}
void PadEdit::layoutCurve() {
    const auto ms = audio.rate / 1000;
    origin = env ? bounds.start : 0;
    extent = env ? bounds.end : audio.frames;
    const auto timeline = padTimeline(pad, bounds.end - bounds.start, ms);
    count = timeline.shape.count;
    for (Id i = 0; i < count; ++i) {
        const auto& pt = timeline.shape.points[i];
        knots[i] = {real(bounds.start + timeline.at[i]), pt.level, pt.bend};
    }
    keyUp = bounds.start + timeline.keyUp;
    releaseEnd = bounds.start + timeline.end;
    if (env)
        extent = std::max(extent, releaseEnd);
    if (selected >= count)
        selected = 0;
}
void PadEdit::showPad(Id i, bool envelope, Colour tint) {
    auto next = browser.renderedPad(i);
    const auto& setting = browser.session().kit.mix.pads[i];
    const auto hash = browser.session().kit.hashes[i];
    const bool change = i != slot || env != envelope || hash != digest;
    const bool waiting = browser.kitBusy();
    if (waiting && i == slot && hash == digest && audio.source)
        next = audio;
    const bool replace = next.source != audio.source;
    const bool gainChanged = matched != browser.session().kit.mix.matchHits;
    matched = browser.session().kit.mix.matchHits;
    if (!replace && !change && !gainChanged && pad == setting && pending == waiting && audio.source)
        return;
    const bool full = first == origin && last == extent;
    pending = waiting;
    digest = hash;
    if (change || replace || gainChanged) {
        print.reset();
        firstCompatible = generation + 1;
    }
    if (change || !next.source)
        cancelAudition();
    if (change) {
        hover = {-1, -1};
        selected = 0;
        handle = none;
    }
    slot = i;
    env = envelope;
    pad = setting;
    accent = tint;
    audio = next;
    if (!audio.source) {
        print.reset();
        count = 0;
        for (auto* c : getChildren())
            c->setVisible(false);
        repaint();
        return;
    }
    bounds = Bounds::from(pad.region, audio.frames, audio.rate / 1000);
    layoutCurve();
    if (change || replace || full || first < origin || first >= extent) {
        first = origin;
        last = extent;
    }
    last = std::min(last, extent);
    updateControls();
    submit();
}
void PadEdit::submit() {
    if (!audio.source || first >= last)
        return;
    placeLabels();
    collectPrint();
    ++generation;
    if (!pending)
        worker.request({generation, audio, pad, first, last, keyUp, env, db, matched, accent});
    minus.setEnabled(first > origin || last < extent);
    plus.setEnabled(last - first > 64);
    repaint();
}
// During a continuous drag the worker may finish a frame between pointer events.
// Present completed frames in order. Never carry a frame across a pad, clip, view or scale change.
void PadEdit::collectPrint() {
    if (pending || !audio.source || ready())
        return;
    const auto latest = worker.latest();
    if (!latest || latest->id < firstCompatible || (print && latest->id <= print->id) || latest->first != first ||
        latest->last != last || latest->logScale != db)
        return;
    print = latest;
    repaint();
}
void PadEdit::poll(float pos) {
    if (monitoring && getPeer() && !getPeer()->isFocused())
        cancelAudition();
    collectPrint();
    if (progress != pos) {
        progress = pos;
        repaint(40, 80, 916, 340);
    }
}
void PadEdit::updateControls() {
    if (!audio.source)
        return;
    const bool custom = env && pad.custom;
    for (auto* c : {&minus, &plus, &fit, &attack, &scale, &reset})
        c->setVisible(true);
    for (auto* c : {&add, &remove, &hold})
        c->setVisible(custom);
    warp.setVisible(!env);
    shape.setVisible(env);
    warp.select(pad.independent ? 1 : 0);
    shape.select(pad.custom ? 1 : 0);
    add.setEnabled(count < AmpShape::capacity);
    remove.setEnabled(custom && count > 2 && selected + 1 < count &&
                      pad.shape.points[selected].ms + pad.shape.points[selected + 1].ms <= 10000.f);
    hold.setEnabled(pad.mode != Mode::shot && selected + 1 < count);
    const auto full = real(audio.frames) * 1000 / audio.rate;
    const auto seg = pad.shape.points[selected];
    const std::array<double, 9> amounts{pad.region.start * full,
                                        pad.region.end * full,
                                        pad.region.loopIn * full,
                                        pad.region.loopOut * full,
                                        pad.duration * 100.,
                                        pad.region.smoothMs,
                                        seg.ms,
                                        seg.level * 100.,
                                        seg.bend * 100.};
    for (Id i = 0; i < values.size(); ++i) {
        auto& v = values[i];
        v.setVisible(i < 6 ? !env : custom);
        v.setEnabled((i != 4 || pad.independent) && (i != 7 || selected + 1 < count));
        v.setAlpha(v.isEnabled() ? 1.f : .4f);
        v.tint = i == 2 || i == 3 || i == 5 ? cyan : accent;
        if (i < 4 && v.getMaximum() != full) {
            v.setRange(0, full, 0);
            v.setNumDecimalPlacesToDisplay(2);
        }
        v.setValue(amounts[i], juce::dontSendNotification);
    }
}
void PadEdit::resized() {
    attack.setBounds(493, 16, 100, 41);
    fit.setBounds(601, 16, 69, 41);
    minus.setBounds(678, 16, 46, 41);
    plus.setBounds(728, 16, 46, 41);
    scale.setBounds(783, 16, 81, 41);
    reset.setBounds(872, 16, 85, 41);
    for (Id i = 0; i < 4; ++i)
        values[i].setBounds(113 + static_cast<int>(i % 2) * 468, 486 + static_cast<int>(i / 2) * 52, 368, 42);
    warp.setBounds(26, 607, 252, 44);
    values[4].setBounds(383, 607, 244, 44);
    values[5].setBounds(710, 607, 240, 44);
    shape.setBounds(26, 489, 251, 45);
    add.setBounds(545, 489, 139, 45);
    remove.setBounds(693, 489, 117, 45);
    hold.setBounds(819, 489, 134, 45);
    for (int j = 0; j < 3; ++j)
        values[static_cast<Id>(6 + j)].setBounds(26 + 315 * j, 584, 294, 45);
}
float PadEdit::x(double n) const { return left + span * static_cast<float>((n - real(first)) / real(last - first)); }
double PadEdit::frame(float px) const {
    return real(first) + real(last - first) * std::clamp((px - left) / span, 0.f, 1.f);
}
void PadEdit::zoom(double factor, double pivot) {
    if (!audio.source)
        return;
    const auto width =
        std::clamp(sample(real(last - first) / factor), std::min<Id>(64, extent - origin), extent - origin);
    first = std::clamp(sample(real(first) + pivot * (real(last - first) - real(width))), origin, extent - width);
    last = first + width;
    submit();
}
void PadEdit::pan(float px) {
    const auto width = last - first;
    first = std::clamp(sample(real(origin) + real(extent - origin) * (px - left) / span - real(width) * .5), origin,
                       extent - width);
    last = first + width;
    submit();
}
void PadEdit::drawRuler(Canvas& g) {
    const double width = real(last - first) * 1000 / audio.rate;
    double step = std::pow(10., std::floor(std::log10(width / 6)));
    for (auto k : {1., 2., 5., 10.})
        if (k * step >= width / 8) {
            step *= k;
            break;
        }
    for (double tick = std::ceil((real(first - origin) * 1000 / audio.rate - .000001) / step) * step;
         tick <= real(last - origin) * 1000 / audio.rate + .000001; tick += step) {
        const auto px = x(real(origin) + tick * audio.rate / 1000);
        g.setColour(grid);
        g.fillRect(px, topY, 1.f, high + 6);
        const auto caption = step < 1 ? Text(tick, 2) + " ms" : millis(tick);
        text(g, caption, {px - 44, bottom + 9, 88, 26}, 14, muted, medium, Align::centred);
    }
    for (int n = 0; n <= 4; ++n) {
        const auto py = y(static_cast<float>(n) * .25f);
        rule(g, left, py, span, grid);
        if (env)
            text(g, Text(n * 25), {7, py - 12, 38, 24}, 13, muted, medium, Align::centredRight);
    }
    // The navigator always spans the whole edit, even when the main view is at sample scale.
    const auto project = [&](double n) {
        return left + span * static_cast<float>((n - real(origin)) / real(extent - origin));
    };
    const float px = project(real(first)), end = project(real(last));
    panel(g, {left, 434, span, 26}, 5, raised);
    if (env) {
        juce::Path mini;
        mini.startNewSubPath(left, 455);
        auto prior = real(origin);
        auto level = 0.f;
        for (Id i = 0; i < count; ++i) {
            const auto pt = knots[i];
            for (int part = 1; part <= 24; ++part) {
                const auto t = static_cast<float>(part) / 24;
                mini.lineTo(project(std::lerp(prior, pt.frame, static_cast<double>(t))),
                            455 - 16 * std::lerp(level, pt.level, contour(t, pt.bend)));
            }
            level = pt.level;
            prior = pt.frame;
        }
        if (!pad.custom)
            mini.lineTo(project(real(releaseEnd)), count == 4 ? 455 : 455 - 16 * level);
        g.setColour(accent);
        g.strokePath(mini, juce::PathStrokeType(1.55f));
    } else {
        const auto draw = [&](Id a, Id b, float py, Colour col) {
            const auto start = project(real(a));
            panel(g, {start, py, project(real(b)) - start, 5}, 2, col);
        };
        draw(bounds.start, bounds.end, 439, accent);
        draw(bounds.loopIn, bounds.loopOut, 450, cyan);
    }
    if (first != origin || last != extent) {
        g.setColour(black.withAlpha(.6f));
        g.fillRect(left, 434.f, px - left, 26.f);
        g.fillRect(end, 434.f, right - end, 26.f);
        const auto widthPx = std::max(end - px, 4.f);
        panel(g, {std::min(px, right - widthPx), 434, widthPx, 26}, 3, iris.withAlpha(.14f), ink, 1.4f);
    }
}
void PadEdit::drawWave(Canvas& g) {
    if (!print || print->first != first || print->last != last || print->logScale != db)
        return;
    const auto& w = print->wave;
    const auto magnitude = [&](float v) { return amplitude(v, w.peak, db); };
    const float mid = (topY + bottom) * .5f;
    rule(g, left, mid, span, muted.withAlpha(.35f));
    const auto width = last - first;
    if (width <= 900) {
        for (Id layer = 0; layer < (showingPrint() ? 4u : 2u); ++layer) {
            const auto colour = layer < 2 ? Colour(0xff858d96u) : accent;
            g.setColour(layer % 2 ? colour.withAlpha(.62f) : colour);
            juce::Path trace;
            for (Id j = 0; j < width; ++j) {
                const auto value = w.bins[j * w.resolution / width].samples[layer];
                const auto px = x(real(first + j));
                const auto py = mid - std::copysign(magnitude(std::abs(value)), value) * (high - 18) * .5f;
                if (j)
                    trace.lineTo(px, py);
                else
                    trace.startNewSubPath(px, py);
                if (width < 180)
                    g.fillEllipse(px - 1.9f, py - 1.9f, 3.8f, 3.8f);
                if (j + 1 == width)
                    trace.lineTo(right, py);
            }
            g.strokePath(trace, juce::PathStrokeType(1.65f));
        }
        return;
    }
    const Rect area{left, topY + 9, span, high - 18};
    g.setOpacity(1);
    g.drawImage(print->source, area, juce::RectanglePlacement::stretchToFit);
    if (showingPrint())
        g.drawImage(print->processed, area, juce::RectanglePlacement::stretchToFit);
}
Rect PadEdit::marker(Id index) const {
    const bool low = index >= 2, back = index % 2 != 0;
    const auto a = x(real(low ? bounds.loopIn : bounds.start));
    const auto b = x(real(low ? bounds.loopOut : bounds.end));
    // Turn both flags outwards before they could cover each other or the centre grip.
    const float yPos = low ? bottom - 28 : topY;
    if (b - a >= 86)
        return {back ? b - 34 : a, yPos, 34, 28};
    constexpr float maxFlag = right + 18.f - 34.f;
    const float l = std::clamp(a - 34.f, left - 18.f, maxFlag - 36.f);
    const float r = std::clamp(b, l + 36.f, maxFlag);
    return {back ? r : l, yPos, 34, 28};
}
Rect PadEdit::loopGrip() const {
    const auto a = std::max(left, x(real(bounds.loopIn))), b = std::min(right, x(real(bounds.loopOut)));
    if (loopFitsTrim() || b <= a)
        return {};
    // Lift the grip above the flags when the loop is too small to grab between them.
    return {std::clamp((a + b) * .5f - 21, left, right - 42), bottom - (b - a < 118 ? 54.f : 24.f), 42, 20};
}
void PadEdit::drawMarks(Canvas& g) {
    const std::array times{bounds.start, bounds.end, bounds.loopIn, bounds.loopOut};
    const auto start = x(real(bounds.start)), end = x(real(bounds.end));
    const auto loop = x(real(bounds.loopIn)), stop = x(real(bounds.loopOut));
    g.setColour(accent.withAlpha(.065f));
    g.fillRect(start, topY, end - start, high);
    const auto target = handle == none ? hit(hover) : handle;
    const bool moving = movingLoop(target);
    const float a = std::max(left, loop), b = std::min(right, stop);
    if (b > a) {
        g.setColour(cyan.withAlpha(moving ? .16f : .08f));
        g.fillRect(a, topY, b - a, high);
        rule(g, a, bottom - 2, b - a, cyan);
        if (loopFitsTrim() && b - a >= 360 && handle == none && hover.x > a && hover.x < b && hover.y > topY &&
            hover.y < bottom) {
            const Rect hint{(a + b) * .5f - 127, bottom - 27, 254, 24};
            panel(g, hint, 6, inset.withAlpha(.94f));
            text(g, "Drag L1 or L2 inward to move the loop", hint, 13, cyan, medium, Align::centred);
        }
    }
    for (Id i = 0; i < 4; ++i) {
        const float px = x(real(times[i]));
        if (times[i] < first || times[i] > last)
            continue;
        const bool low = i >= 2, back = i % 2 != 0;
        const auto c = low ? cyan : accent;

        g.setColour(c);
        g.fillRect(px - 1, topY, 2.f, high);
        const auto box = marker(i);
        panel(g, box, 4, target == i ? ink : c);
        text(g, low ? (back ? "L2" : "L1") : (back ? "B" : "A"), box, 15, black, bold, Align::centred);
    }
    const auto grip = loopGrip();
    if (!grip.isEmpty()) {
        panel(g, grip, 6, moving ? cyan : inset.withAlpha(.95f), cyan.withAlpha(.7f));
        for (int i = -1; i <= 1; ++i)
            panel(g, grip.withSizeKeepingCentre(2, 9).translated(static_cast<float>(i) * 5, 0), 1,
                  moving ? inset : cyan);
    }
}
void PadEdit::placeLabels() {
    for (Id i = 0; i < count; ++i) {
        const auto px = x(knots[i].frame), py = y(knots[i].level);
        const auto row = py + (knots[i].level > .5f ? 25.f : -25.f);
        if (px < left - 10 || px > right + 10) {
            labels[i] = {-100, -100};
            continue;
        }
        const float anchor = std::clamp(px, left + 4, right - 4);
        const float side = anchor <= (left + right) / 2 ? 1.f : -1.f;
        for (int j = 0; j < 24; ++j) {
            const float tag = anchor + side * static_cast<float>((j + 1) / 2) * (j % 2 ? 30.f : -30.f);
            if (tag < left || tag > right)
                continue;
            bool free = true;
            for (Id k = 0; k < i; ++k)
                if (std::abs(labels[k].x - tag) < 28 && std::abs(labels[k].y - row) < 25)
                    free = false;
            if (free) {
                labels[i] = {tag, row};
                break;
            }
        }
    }
}
bool PadEdit::canBend(Id i) const {
    const auto start = i ? knots[i - 1] : Knot{real(bounds.start), 0, 0};
    const auto px = x((start.frame + knots[i].frame) * .5);
    return pad.custom && px >= left && px <= right && x(knots[i].frame) - x(start.frame) > 64 &&
           std::abs(start.level - knots[i].level) > .025f;
}
XY PadEdit::bendPoint(Id i) const {
    const auto start = i ? knots[i - 1] : Knot{real(bounds.start), 0, 0};
    const auto& end = knots[i];
    return {x((start.frame + end.frame) * .5), y(std::lerp(start.level, end.level, contour(.5f, end.bend)))};
}
void PadEdit::drawCurve(Canvas& g) {
    const auto s = pad.curve();
    const float start = x(real(bounds.start));
    g.setColour(black.withAlpha(.46f));
    if (start > left)
        g.fillRect(left, topY, start - left, high);
    juce::Path path;
    path.startNewSubPath(start, bottom);
    double prior = real(bounds.start);
    float level = 0;

    for (Id i = 0; i < count; ++i) {
        auto point = knots[i];
        if (i == 3 && !pad.custom)
            break;
        for (int part = 1; part <= 48; ++part) {
            const float t = static_cast<float>(part) / 48;
            path.lineTo(x(std::lerp(prior, point.frame, static_cast<double>(t))),
                        y(std::lerp(level, point.level, contour(t, point.bend))));
        }
        level = point.level;
        prior = point.frame;
    }
    if (!pad.custom) {
        const auto end = real(bounds.end);
        auto up = std::max(prior, real(keyUp));
        path.lineTo(x(up), y(level));
        if (count == 4)
            path.lineTo(x(real(releaseEnd)), bottom);
        else
            path.lineTo(x(std::max(prior, end)), y(level));
    }
    auto under = path;
    under.lineTo(path.getCurrentPosition().x, bottom);
    under.closeSubPath();
    g.setGradientFill({accent.withAlpha(.17f), {left, topY}, accent.withAlpha(0.f), {left, bottom}, false});
    g.fillPath(under);
    g.setColour(black.withAlpha(.72f));
    g.strokePath(path, juce::PathStrokeType(5.4f));
    g.setColour(ink);
    g.strokePath(path, juce::PathStrokeType(2.4f));
    const auto target = hit(hover);
    for (Id i = 0; i < count; ++i) {
        if (canBend(i)) {
            const auto pos = bendPoint(i);
            juce::Path diamond;
            diamond.addPolygon(pos, 4, 7);
            g.setColour(black);
            g.strokePath(diamond, juce::PathStrokeType(4));
            g.setColour(i == selected ? accent : ink);
            g.fillPath(diamond);
        }
        auto pt = knots[i];
        const auto px = x(pt.frame), py = y(pt.level);
        if (px < left - 10 || px > right + 10)
            continue;
        const bool sustain = pad.custom && pad.mode != Mode::shot && i + 1 == s.sustain;
        const auto c = sustain ? cyan : i == selected ? accent : ink;
        if (sustain) {
            g.setColour(c.withAlpha(.6f));
            g.fillRect(px, topY, 1.f, high);
        }
        const bool active = i == selected || i == target;
        const float r = active ? 9 : 7;
        if (active) {
            glow(g, {px, py}, 28, c.withAlpha(.38f));
            g.setColour(c.withAlpha(.26f));
            g.drawEllipse(px - 14, py - 14, 28, 28, 1.5f);
        }
        g.setColour(black);
        g.fillEllipse(px - r - 2, py - r - 2, 2 * r + 4, 2 * r + 4);
        g.setColour(c);
        g.fillEllipse(px - r, py - r, 2 * r, 2 * r);
        g.setColour(desk);
        g.fillEllipse(px - 3, py - 3, 6, 6);
        const auto pos = labels[i];
        if (std::abs(pos.x - px) > 10) {
            g.setColour(c.withAlpha(.65f));
            g.drawLine(px, py, pos.x, pos.y);
        }
        const Rect tag{pos.x - 13, pos.y - 11.5f, 26, 23};
        panel(g, tag, 6, inset, c.withAlpha(.38f));
        text(g, pad.custom ? Text(static_cast<int>(i + 1)) : Text(letters[i]), tag, 14, c, bold, Align::centred);
    }
}
void PadEdit::paint(Canvas& g) {
    wash(g, getLocalBounds().toFloat().reduced(1), raised, rail, 16);
    if (!audio.source) {
        text(g, browser.kitBusy() ? "Preparing audio..." : "Use a pinned sound or choose another pad.",
             getLocalBounds().toFloat(), 20, muted, regular, Align::centred);
        return;
    }
    const double ms = 1000 / audio.rate;
    text(g, env ? "Envelope" : "Sample", {26, 13, 162, 45}, 25, ink, bold, Align::centredLeft, -.025f);
    auto readout = millis(real(bounds.end - bounds.start) * ms) + middle() + Text(audio.rate / 1000, 1) + " kHz";
    if (hover.x >= left && hover.x <= right && hover.y >= topY && hover.y <= bottom) {
        const auto n = sample(frame(hover.x));
        readout = millis(real(n - origin) * ms) + middle() +
                  (env ? Text((bottom - hover.y) * 100 / high, 1) + " %" : Text(static_cast<juce::int64>(n)) + " fr");
    }
    if (last - first <= 900 && handle == none &&
        (hover.x < left || hover.x > right || hover.y < topY || hover.y > bottom))
        readout = Text(static_cast<int>(last - first)) + " frames" + middle() + "L + R";
    text(g, readout, {191, 15, 291, 42}, 16, muted, medium);
    wash(g, {18, 70, 944, 401}, Colour(0xff101425u), black, 12);
    panel(g, {54, 84, 9, 9}, 2, Colour(0xff828caeu));
    panel(g, {151, 84, 9, 9}, 2, accent);
    text(g, "Source", {70, 76, 74, 23}, 14, muted, medium);
    text(g,
         pending          ? "Preparing..."
         : ready()        ? "Shaped"
         : showingPrint() ? "Updating"
                          : "Rendering...",
         {167, 76, 104, 23}, 14, accent, medium);
    if (showingPrint() && last - first > 900) {
        panel(g, {248, 84, 9, 9}, 2, accent.interpolatedWith(ink, .61f));
        text(g, "RMS", {265, 76, 66, 23}, 14, ink, medium);
    }
    const auto peak =
        showingPrint() && print->wave.peak > 0 ? Text(20 * std::log10(print->wave.peak), 1) + " dBFS" : Text("--");
    text(g,
         "View peak  " + peak + middle() + Text(real(extent - origin) / real(last - first), 1) +
             Text::charToString(0xd7),
         {567, 76, 370, 23}, 14, muted, medium, Align::centredRight);
    if (!env) {
        const auto seam = millis(real(bounds.seam) * ms);
        text(g, "Loop  " + millis(real(bounds.loopOut - bounds.loopIn) * ms) + middle() + "Blend  " + seam,
             {324, 76, 305, 23}, 14, cyan, medium);
    }
    drawRuler(g);
    {
        const Canvas::ScopedSaveState saved(g);
        g.reduceClipRegion(22, 98, 937, 304);
        drawWave(g);
        if (env)
            drawCurve(g);
        else
            drawMarks(g);
        if (progress >= 0) {
            const Canvas::ScopedSaveState cursorClip(g);
            g.reduceClipRegion(static_cast<int>(left), static_cast<int>(topY), static_cast<int>(span),
                               static_cast<int>(high));
            const auto at = x(progress * real(audio.frames));
            g.setGradientFill({accent.withAlpha(0.f), {at - 30, topY}, accent.withAlpha(.24f), {at, topY}, false});
            g.fillRect(at - 30, topY, 30.f, high);
            g.setColour(ink);
            g.fillRect(at - 1, topY, 2.f, high);
        }
        if (hover.x >= left && hover.x <= right && hover.y >= topY && hover.y <= bottom) {
            g.setColour(ink.withAlpha(.5f));
            g.fillRect(hover.x, topY, 1.f, high);
            if (env)
                rule(g, left, hover.y, span, ink.withAlpha(.29f));
        }
    }
    if (handle != none && handle != panorama && dragged) {
        Text info;
        XY at;
        const auto index = handle % bendHandle;
        if (movingLoop(handle)) {
            info = "Loop   " + millis(real(bounds.loopIn) * ms) + " to " + millis(real(bounds.loopOut) * ms) +
                   middle() + Text(static_cast<juce::int64>(bounds.loopOut - bounds.loopIn)) + " fr";
            at = {previous.x, bottom - 28};
        } else if (!env) {
            const std::array times{bounds.start, bounds.end, bounds.loopIn, bounds.loopOut};
            const auto n = times[index];
            info = Text(names[index]) + "   " + millis(real(n) * ms) + middle() + Text(static_cast<juce::int64>(n)) +
                   " fr";
            at = {x(real(n)), handle < 2 ? topY + 28 : bottom - 28};
        } else if (index < count) {
            const auto& knot = knots[index];
            const auto from = index ? knots[index - 1].frame : real(origin);
            at = {x(knot.frame), y(knot.level)};
            if (handle >= bendHandle) {
                at = bendPoint(index);
                info = "Bend   " + Text(knot.bend * 100, 1);
            } else if (pad.custom)
                info = millis((knot.frame - from) * ms) + middle() + Text(knot.level * 100, 1) + " %";
            else {
                constexpr std::array stage{"Attack", "Hold", "Decay", "Release"};
                info = Text(stage[index]) + "   " +
                       millis((index == 3 ? real(releaseEnd) - knot.frame : knot.frame - from) * ms);
                if (index == 2)
                    info += middle() + Text(knot.level * 100, 1) + " %";
            }
        }
        if (info.isNotEmpty()) {
            const auto w = length(info, 16, medium) + 28;
            const auto tag = Rect{at.x > left + span * .5f ? at.x - w - 34 : at.x + 34,
                                  at.y < (topY + bottom) * .5f ? at.y + 42 : at.y - 78, w, 36}
                                 .constrainedWithin({left, topY + 3, span, high - 6});
            panel(g, tag, 8, inset.withAlpha(.97f), !env && handle >= 2 ? cyan : accent);
            text(g, info, tag, 16, ink, medium, Align::centred);
        }
    }
    if (!env) {
        for (int i = 0; i < 4; ++i)
            text(g, names[static_cast<Id>(i)],
                 {28.f + 468 * static_cast<float>(i % 2), 486.f + 52 * static_cast<float>(i / 2), 88, 42}, 16,
                 i < 2 ? ink : cyan, medium);
        text(g, "Duration", {300, 607, 94, 44}, 16, ink, medium);
        text(g, "Seam", {651, 607, 65, 44}, 16, cyan, medium);
        return;
    }
    if (pad.custom) {
        text(g, "Point " + Text(static_cast<int>(selected + 1)) + " of " + Text(static_cast<int>(count)),
             {305, 489, 229, 45}, 17, accent, medium);
        for (int i = 0; i < 3; ++i)
            text(g, names[static_cast<Id>(6 + i)], {30.f + 315 * static_cast<float>(i), 548, 295, 35}, 16, ink, medium);
        text(g,
             pad.mode == Mode::shot
                 ? "Drag a dot to shape the hit or a diamond to bend it. Double-click to split a segment."
                 : "Hold at point " + Text(static_cast<int>(pad.shape.sustain)) +
                       ". The graph shows release at that point. Double-click to split.",
             {28, 634, 923, 29}, 15, muted);
    } else {
        constexpr std::array stages{"Attack", "Hold", "Decay", "Release"};
        const auto start = selected ? knots[selected - 1].frame : real(origin);
        const auto duration = selected == 3 ? real(releaseEnd) - knots[3].frame : knots[selected].frame - start;
        auto value = millis(duration * ms);
        if (selected == 2)
            value += middle() + Text(knots[selected].level * 100, 1) + " %";
        panel(g, {307, 496, 32, 32}, 8, accent.withAlpha(.14f));
        text(g, letters[selected], {307, 496, 32, 32}, 16, accent, bold, Align::centred);
        text(g, Text(stages[selected]) + "   " + value, {350, 489, 389, 46}, 17, ink, medium);
        cap(g, {755, 496, 65, 32}, "Shift");
        text(g, "Fine drag", {835, 489, 116, 46}, 16, muted, medium);
        rule(g, 28, 556, 924);
        std::array<Text, 5> data{"--", "--", "--", "--", "--"};
        if (showingPrint()) {
            auto& w = print->wave;
            auto dbfs = [](float value) {
                return value > 0 ? Text(20 * std::log10(value), 1) + " dBFS" : Text("Silent");
            };
            data[0] = dbfs(w.sourcePeak);
            data[1] = dbfs(w.shapedPeak);
            if (w.shapedPeak > 0)
                data[2] = millis(real(w.peakAt - origin) * ms);
            if (w.sourceEnergy > 0)
                data[3] = w.energy > 0 ? Text(10 * std::log10(w.energy / w.sourceEnergy), 1) + " dB" : Text("Silent");
            data[4] = count == 4 ? millis(real(releaseEnd - keyUp) * ms) : Text("Off");
        }
        for (Id i = 0; i < 5; ++i) {
            constexpr std::array labels{"Source peak", "Shaped peak", "Peak at", "Energy change", "Release length"};
            const float px = 29 + static_cast<float>(i) * 188;
            text(g, labels[i], {px, 565, 177, 26}, 15, muted, medium);
            text(g, data[i], {px, 591, 175, 37}, 23, i == 1 || i == 3 ? accent : ink, medium, Align::centredLeft,
                 -.017f);
        }
        const auto info = pad.mode == Mode::shot
                              ? (pad.fadeShot ? Text("Release fits the trim.")
                                              : Text("Legacy shot. Edit Release to enable the fade."))
                              : "Key up shown at " + millis(real(keyUp - origin) * ms) + ".";
        text(g, "Visible audio at full velocity, before the mixer. " + info, {28, 633, 924, 27}, 15, muted);
    }
}
Id PadEdit::hit(XY where) const {
    if (!audio.source)
        return none;
    if (where.y >= 432 && where.y <= 463 && where.x >= left && where.x <= right) {
        if (!env && !loopFitsTrim() && where.y >= 447) {
            const auto perPixel = real(extent - origin) / span;
            const auto n = real(origin) + (where.x - left) * perPixel;
            if (n >= real(bounds.loopIn) - 4 * perPixel && n <= real(bounds.loopOut) + 4 * perPixel)
                return loopOverview;
        }
        return first != origin || last != extent ? panorama : none;
    }
    if (where.y < 98 || where.y > 401)
        return none;
    if (!env) {
        const std::array times{bounds.start, bounds.end, bounds.loopIn, bounds.loopOut};
        for (Id i = 0; i < 4; ++i)
            if (times[i] >= first && times[i] <= last && marker(i).contains(where))
                return i;
        if (where.y < topY || where.y > bottom)
            return none;
        if (loopGrip().contains(where))
            return loopBody;
        const auto a = x(real(bounds.loopIn)), b = x(real(bounds.loopOut));
        // The visible lines resize. Reserve the centre even on a very narrow loop.
        const bool inside = where.x >= a && where.x <= b;
        Id nearest = none;
        float best = inside ? std::min(6.f, (b - a) * .22f) : 6.f;
        for (Id j = 0; j < 4; ++j) {
            const auto i = (j + (where.y > (topY + bottom) * .5f ? 2 : 0)) % 4;
            if (times[i] < first || times[i] > last)
                continue;
            const auto distance = std::abs(where.x - x(real(times[i])));
            if (distance < best) {
                nearest = i;
                best = distance;
            }
        }
        if (nearest != none)
            return nearest;
        return inside && !loopFitsTrim() && where.x >= left && where.x <= right ? loopBody : none;
    }
    Id found = none;
    float best = handleSize + 5;
    for (Id i = 0; i < count; ++i) {
        const auto px = x(knots[i].frame), py = y(knots[i].level);
        const auto dist = std::min(where.getDistanceFrom({px, py}), where.getDistanceFrom(labels[i]));
        if (canBend(i)) {
            const auto bendDist = where.getDistanceFrom(bendPoint(i));
            if (bendDist < std::min(15.f, best)) {
                found = bendHandle + i;
                best = bendDist;
            }
        }
        if (dist < best) {
            found = i;
            best = dist;
        }
    }
    return found;
}
void PadEdit::mouseDown(const juce::MouseEvent& e) {
    if (monitoring)
        cancelAudition();
    if (!e.mods.isLeftButtonDown() || e.mods.isRightButtonDown())
        return;
    handle = hit(e.position);
    dragged = false;
    dragOffset = {};
    previous = e.position;
    if (handle == none)
        return;
    if (movingLoop(handle)) {
        loopOrigin = pad.region;
        grabX = e.position.x;
        return;
    }
    if (handle == panorama) {
        const float scale = span / static_cast<float>(extent - origin);
        const float viewLeft = left + static_cast<float>(first - origin) * scale;
        const float viewRight = left + static_cast<float>(last - origin) * scale;
        if (e.position.x >= viewLeft && e.position.x <= viewRight)
            dragOffset.x = (viewLeft + viewRight) * .5f - e.position.x;
        else
            pan(e.position.x);
        return;
    }
    if (!env) {
        const std::array times{bounds.start, bounds.end, bounds.loopIn, bounds.loopOut};
        dragOffset.x = x(real(times[handle])) - e.position.x;
        return;
    }
    const auto i = handle % bendHandle;
    selectPoint(i);
    const auto pos = handle >= bendHandle ? bendPoint(i) : XY{x(knots[i].frame), y(knots[i].level)};
    dragOffset = pos - e.position;
}
void PadEdit::mouseDoubleClick(const juce::MouseEvent& e) {
    if (!audio.source || !env || !pad.custom || e.position.y < topY || e.position.y > bottom)
        return;
    const double t = frame(e.position.x);
    double from = real(bounds.start);
    for (Id i = 0; i < count; ++i) {
        if (t > from && t < knots[i].frame) {
            insert(i, static_cast<float>((t - from) / (knots[i].frame - from)));
            return;
        }
        from = knots[i].frame;
    }
}
void PadEdit::gesture(XY pos) {
    if (!audio.source || handle == none)
        return;
    if (handle == panorama) {
        pan(pos.x + dragOffset.x);
        return;
    }
    pos += dragOffset;
    if (movingLoop(handle)) {
        const auto initial = Bounds::from(loopOrigin, audio.frames, audio.rate / 1000);
        const auto length = initial.loopOut - initial.loopIn;
        const auto scale = real(handle == loopOverview ? extent - origin : last - first) / span;
        const auto start =
            std::clamp(sample(real(initial.loopIn) + (pos.x - grabX) * scale), initial.start, initial.end - length);
        auto next = pad;
        next.region = loopOrigin;
        if (start != initial.loopIn) {
            next.region.loopIn = std::max(next.region.start, real(start) / real(audio.frames));
            next.region.loopOut = std::min(next.region.end, real(start + length) / real(audio.frames));
        }
        dragged = write(next, dragged) || dragged;
        return;
    }
    const auto t = frame(pos.x);
    if (!env) {
        dragged = moveMarker(handle, t, dragged) || dragged;
        return;
    }
    auto p = pad;
    if (handle >= bendHandle) {
        auto i = handle - bendHandle;
        if (i >= count || !canBend(i))
            return;
        const float start = i ? knots[i - 1].level : 0;
        const auto fraction = ((bottom - pos.y) / high - start) / (knots[i].level - start);
        p.shape.points[i].bend = std::clamp((.5f - fraction) / .425f, -1.f, 1.f);
        dragged = write(p, dragged) || dragged;
        return;
    }
    if (handle >= count)
        return;
    const auto from = handle ? knots[handle - 1].frame : real(bounds.start);
    const auto ms = static_cast<float>((t - from) * 1000 / audio.rate);
    const float level = std::clamp((bottom - pos.y) / high, 0.f, 1.f);
    if (p.custom) {
        auto& pt = p.shape.points[handle];
        if (handle + 1 < count) {
            // Move a stack of simultaneous nodes together rather than pinning the first one at zero.
            Id after = handle + 1;
            while (after + 1 < count && p.shape.points[after].ms == 0)
                ++after;
            auto& next = p.shape.points[after];
            const float sum = pt.ms + next.ms;
            pt.ms = std::clamp(ms, std::max(0.f, sum - 10000), std::min(10000.f, sum));
            next.ms = sum - pt.ms;
            pt.level = level;
        } else
            pt.ms = std::clamp(ms, 0.f, 10000.f);
    } else if (handle == 0)
        p.attack = std::clamp(ms, 0.f, 1000.f);
    else if (handle == 1)
        p.hold = std::clamp(ms, 0.f, 2000.f);
    else if (handle == 2) {
        p.decay = std::clamp(ms, 0.f, 3000.f);
        p.sustain = level;
    } else {
        p.release = std::clamp(static_cast<float>((real(releaseEnd) - t) * 1000 / audio.rate), 1.f, 3000.f);
        p.fadeShot = true;
    }
    dragged = write(p, dragged) || dragged;
}
void PadEdit::mouseDrag(const juce::MouseEvent& e) {
    if (e.mods.isShiftDown() && handle != panorama)
        dragOffset += (previous - e.position) * .9f;
    previous = e.position;
    hover = handle == panorama ? e.position : e.position + dragOffset;
    gesture(e.position);
    if (dragged && !monitoring) {
        const auto cue = env ? (!pad.custom && handle == 3 ? EditCue::release : EditCue::point)
                             : (handle == 0   ? EditCue::hit
                                : handle == 1 ? EditCue::tail
                                              : EditCue::seam);
        audition(cue, true);
    }
}
void PadEdit::mouseUp(const juce::MouseEvent& e) {
    finishAudition();
    if (dragged)
        browser.finishMixGesture();
    handle = none;
    dragged = false;
    mouseMove(e);
}
void PadEdit::mouseMove(const juce::MouseEvent& e) {
    hover = e.position;
    const auto target = hit(hover);
    setMouseCursor(target == none       ? juce::MouseCursor::NormalCursor
                   : !env && target < 4 ? juce::MouseCursor::LeftRightResizeCursor
                                        : juce::MouseCursor::DraggingHandCursor);
    repaint();
}
void PadEdit::mouseExit(const juce::MouseEvent&) {
    hover = {-1, -1};
    repaint();
}
void PadEdit::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (handle != none || e.position.y < topY || e.position.y > bottom)
        return;
    zoom(std::exp2(3. * w.deltaY), std::clamp((e.position.x - left) / span, 0.f, 1.f));
}
} // namespace kd::ui
