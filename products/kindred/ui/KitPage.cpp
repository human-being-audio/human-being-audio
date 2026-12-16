// SPDX-License-Identifier: AGPL-3.0-or-later
#include "KitPage.h"
#include "KitFile.h"

namespace kd::ui {
namespace {
const Colour surface{0xff191e2eu}, track{0xff40465bu};
// The map's region of each of the 17 families. The first six are the drum pads'.
constexpr std::array families{Region::kicks,  Region::snares,     Region::claps, Region::hats,   Region::hats,
                              Region::toms,   Region::percussion, Region::bass,  Region::synths, Region::synths,
                              Region::synths, Region::piano,      Region::harp,  Region::wind,   Region::guitar,
                              Region::bass,   Region::pitched};
Text role(const Browser& b, Id i) { return kit::padRole(i, b.session().kit.mix, b.padSource(i) != nullptr); }
Colour tintFor(const Browser& b, Id i) {
    return i == 4 ? Colour(0xff92eda1u) : paintFor(families[b.session().kit.mix.pads[i].family]);
}

// A small relief of the indexed source. Back and front are the classifier's peak and
// sustained spectral profiles. The intermediate strokes interpolate between the two.
juce::Image relief(const Profile& profile, Colour c) {
    juce::Image image(juce::Image::ARGB, 556, 198, true);
    Canvas g(image);
    g.addTransform(juce::AffineTransform::scale(2.f));
    const auto& shape = profile.spectrum;
    const auto normalize = [](const auto& bands) {
        auto result = bands;
        const auto hi = *std::max_element(bands.begin(), bands.end());
        const auto lo = *std::min_element(bands.begin(), bands.end());
        if (hi <= lo) {
            result.fill(0);
            return result;
        }
        for (auto& v : result)
            v = (v - lo) / (hi - lo);
        return result;
    };
    const auto peak = normalize(shape.peak), body = normalize(shape.sustain);
    constexpr int ridges = 16;
    for (int j = 0; j < ridges; ++j) {
        const float t = static_cast<float>(j) / (ridges - 1);
        juce::Path path;
        const auto x0 = 4 + (1 - t) * 43, y0 = 62 + 34 * t;
        const auto point = [&](Id i) {
            const auto u = static_cast<float>(i) / 95.f;
            return XY{x0 + u * 226, y0 - std::lerp(peak[i], body[i], t) * (53 - 14 * t) - u * 8};
        };
        path.startNewSubPath(x0, y0);
        for (Id i = 0; i < peak.size(); ++i) {
            const auto p = point(i);
            path.quadraticTo(p, (p + point(std::min(i + 1, peak.size() - 1))) * .5f);
        }
        path.lineTo(x0 + 226, y0 - 8);
        auto fill = path;
        fill.closeSubPath();
        const auto shade = c.interpolatedWith(iris, .35f * (1 - t));
        g.setGradientFill({shade.withAlpha(.38f), {0, y0 - 48}, desk.withAlpha(.73f), {0, y0}, false});
        g.fillPath(fill);
        g.setGradientFill(
            {shade.interpolatedWith(ink, .47f).withAlpha(.98f), {0, y0 - 47}, c.withAlpha(.23f), {0, y0}, false});
        g.strokePath(path,
                     juce::PathStrokeType(j == 0 || j == ridges - 1 ? 1.6f : 1.05f, juce::PathStrokeType::curved));
    }
    return image;
}
struct Field {
    const char* label;
    float Pad::* member;
    double lo, hi, step, scale;
    const char* unit;
};
constexpr std::array<Field, 8> fields{{{"Level", &Pad::level, 0, 100, .1, 100, " %"},
                                       {"Pan", &Pad::pan, -100, 100, 1, 100, ""},
                                       {"Tune", &Pad::tune, -12, 12, .1, 1, " st"},
                                       {"Attack", &Pad::attack, 0, 1000, .1, 1, " ms"},
                                       {"Hold", &Pad::hold, 0, 2000, 1, 1, " ms"},
                                       {"Decay", &Pad::decay, 0, 3000, 1, 1, " ms"},
                                       {"Sustain", &Pad::sustain, 0, 100, .1, 100, " %"},
                                       {"Release", &Pad::release, 1, 3000, 1, 1, " ms"}}};
constexpr std::array<const char*, 2> groupNames{"Body", "Air"};
constexpr std::array<int, 8> rows{198, 244, 290, 455, 501, 547, 593, 639};
void button(Canvas& g, Rect r, const Text& title, bool hot, bool primary = false) {
    if (primary)
        wash(g, r.reduced(1), hot ? ink : Colour(0xffdacfffu), hot ? iris : Colour(0xffb6a1ffu), 11);
    else
        panel(g, r.reduced(1), 10, hot ? soft : raised, ink.withAlpha(.055f));
    const auto face = primary ? bold : medium;
    const bool icon = primary || title == "Undo" || title == "Redo" || title == "Swap";
    if (icon) {
        const auto x = r.getCentreX() - (length(title, 17, face) + 28.f) * .5f;
        symbol(g,
               title == "Undo"   ? Shape::undo
               : title == "Redo" ? Shape::redo
                                 : Shape::shuffle,
               {x, r.getCentreY() - 10, 20, 20},
               primary ? desk
               : hot   ? iris
                       : muted);
    }
    text(g, title, r.withTrimmedLeft(icon ? 28.f : 0.f), 17, primary ? desk : ink, face, Align::centred);
}
} // namespace
void Parameter::paint(Canvas& g) {
    if (isRotary()) {
        const float centre = static_cast<float>(getWidth()) * .5f;
        constexpr float cy = 66, radius = 46;
        const auto angle = [&](double v) { return 2.44f * (2 * static_cast<float>(valueToProportionOfLength(v)) - 1); };
        const auto a = angle(getMinimum() < 0 ? 0 : getMinimum()), b = angle(getValue());
        const bool hot = isMouseOverOrDragging();
        const auto point = [&](float theta, float r) {
            return XY{centre + r * std::sin(theta), cy - r * std::cos(theta)};
        };
        const auto arc = [&](float from, float to, float stroke, Colour c) {
            juce::Path p;
            p.addCentredArc(centre, cy, radius, radius, 0, from, to, true);
            g.setColour(c);
            g.strokePath(p, juce::PathStrokeType(stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        for (int i = -12; i <= 12; ++i) {
            const float theta = static_cast<float>(i) * 2.44f / 12;
            g.setColour(i % 6 == 0 ? muted : track);
            g.drawLine({point(theta, 54), point(theta, i % 6 == 0 ? 60.f : 57.f)}, 1.4f);
        }
        arc(-2.44f, 2.44f, 5, track);
        if (a != b)
            arc(std::min(a, b), std::max(a, b), 5, tint);
        const auto head = point(b, radius);
        glow(g, head, hot ? 23.f : 15.f, tint.withAlpha(.45f));
        g.setColour(ink);
        g.fillEllipse(head.x - 5, head.y - 5, 10, 10);
        g.setColour(tint);
        g.drawLine({point(b, 31), point(b, 38)}, 2.5f);
        text(g, getTitle(), {0, cy - 13, centre * 2, 27}, 17, ink, medium, Align::centred);
        panel(g, {centre - 49.5f, static_cast<float>(getHeight()) - 32, 99, 32}, 8, hot ? soft : inset,
              ink.withAlpha(.045f));
        return;
    }
    const auto pos = getPositionOfValue(getValue());
    const auto lo = getPositionOfValue(getMinimum()), hi = getPositionOfValue(getMaximum());
    const auto start = getMinimum() < 0 ? getPositionOfValue(0) : lo;
    const auto y = static_cast<float>(getHeight()) * .5f;
    const bool hot = isMouseOverOrDragging();
    const float minimum = std::min(pos, start), maximum = std::max(pos, start);
    panel(g, {lo - 2, y - 3, hi - lo + 4, 6}, 3, track.withAlpha(.7f));
    if (maximum > minimum) {
        g.setGradientFill({tint.withAlpha(.4f), {start, y}, tint, {pos, y}, false});
        g.fillRoundedRectangle({minimum, y - 3, maximum - minimum, 6}, 3);
    }
    if (hot) {
        for (int i = 0; i <= 10; ++i) {
            const auto x = std::lerp(lo, hi, static_cast<float>(i) * .1f);
            g.setColour(muted);
            g.fillRect(x - .5f, y + 7, 1.f, i % 5 == 0 ? 5.f : 2.f);
        }
    }
    if (getMinimum() < 0) {
        g.setColour(muted);
        g.fillRect(start - .75f, y - 8, 1.5f, 16.f);
    }
    panel(g, {pos - 4.5f, y - 12, 9, 24}, 3, desk);
    panel(g, {pos - 2.5f, y - 9, 5, 18}, 2, hot ? ink : tint);
    if (hot)
        glow(g, {pos, y}, 19, tint.withAlpha(.25f));
    panel(g, {static_cast<float>(getWidth() - getTextBoxWidth()), y - 16, static_cast<float>(getTextBoxWidth()), 32}, 7,
          hot ? soft : inset, hot ? tint.withAlpha(.6f) : ink.withAlpha(.045f));
}
KitPage::KitPage(Browser& b, Sampler& engine) : browser(b), sampler(engine), editor(b, engine) {
    addChildComponent(editor);
    editor.shapeChanged = [this] { refreshShape(); };
    hearEdits.setup(
        *this, "hearEdits", "Hear edits when dragging sample and envelope points",
        [this](Canvas& g, Rect r, bool hot) {
            const auto enabled = hearEdits.getToggleState();
            const auto c = enabled ? tintFor(browser, selected) : muted;
            panel(g, r.reduced(1), 8, enabled ? c.withAlpha(hot ? .2f : .1f) : hot ? soft : inset, enabled ? c : line);
            symbol(g, enabled ? Shape::sound : Shape::mute, {12, 9, 22, 22}, c);
            text(g, "Hear edits", r.withTrimmedLeft(44), 16, c, medium);
        },
        [this] { editor.setListening(hearEdits.getToggleState()); });
    hearEdits.setClickingTogglesState(true);
    hearEdits.setToggleState(b.standalone(), juce::dontSendNotification);
    hearEdits.setTooltip("Preview edits while dragging. A playing beat or held note follows edits without extra hits.");
    editor.setListening(b.standalone());
    editCurve.setup(
        *this, "editCurve", "Open the envelope over the sample",
        [](Canvas& g, Rect r, bool hot) { button(g, r, "Edit envelope", hot); }, [this] { expand(2); });
    for (Id i = 0; i < points.size(); ++i) {
        points[i].setup(
            *this, "point" + Text(static_cast<int>(i + 1)), "Select point " + Text(static_cast<int>(i + 1)),
            [this, i](Canvas& g, Rect r, bool hot) {
                const auto& p = browser.session().kit.mix.pads[selected];
                const auto& pt = p.shape.points[i];
                const bool on = editor.point() == i;
                const auto tint = tintFor(browser, selected);
                panel(g, r.reduced(2), 7, on ? tint.withAlpha(.13f) : hot ? soft : inset, on ? tint : line);
                const bool held = p.mode != Mode::shot && i + 1 == p.shape.sustain;
                text(g, Text(static_cast<int>(i + 1)) + (held ? "  H" : ""), {11, 2, 47, 27}, 14, on ? tint : muted,
                     medium);
                text(g, Text(pt.level * 100, 0) + "%", r.withHeight(31).withTrimmedRight(10), 15, ink, medium,
                     Align::centredRight);
                text(g, Text(pt.ms, 1) + " ms", r.withTrimmedTop(23).withTrimmedLeft(10), 14, muted);
            },
            [this, i] {
                expand(2);
                editor.selectPoint(i);
            });
    }
    setComponentID("kitPage");
    setFocusContainerType(FocusContainerType::focusContainer);
    roll.setup(
        *this, "newKit", "New kit. Replace unlocked pads from the whole library.",
        [](Canvas& g, Rect r, bool hot) { button(g, r, "New kit", hot, true); }, [this] { newKit(); });
    undo.setup(
        *this, "undoKit", "Undo last kit edit", [](Canvas& g, Rect r, bool hot) { button(g, r, "Undo", hot); },
        [this] { stepHistory(false); });
    redo.setup(
        *this, "redoKit", "Redo last kit edit", [](Canvas& g, Rect r, bool hot) { button(g, r, "Redo", hot); },
        [this] { stepHistory(true); });
    if (b.standalone()) {
        undo.setTooltip("Undo kit edit   Cmd/Ctrl + Z");
        redo.setTooltip("Redo kit edit   Cmd/Ctrl + Shift + Z");
    }
    preview.setup(
        *this, "kitBeat", "Play kit at 96 BPM",
        [this](Canvas& g, Rect r, bool hot) {
            panel(g, r.reduced(1), 10, hot ? soft : raised, playing ? lit : line);
            playIcon(g, {16, 13, 26, 26}, playing ? lit : ink, playing);
            text(g, playing ? "Stop beat" : "Play beat", r.withTrimmedLeft(54), 17, ink, medium);
        },
        [this] { toggleBeat(); });
    for (Id i = 0; i < kPads; ++i) {
        auto& cell = cells[i];
        cell.selection = i == selected ? 1.f : 0.f;
        const auto key = Text(static_cast<int>(i + 1));
        cell.hit.setup(
            *this, "pad" + key, role(browser, i), [this, i](Canvas& g, Rect r, bool hot) { drawPad(g, r, i, hot); },
            [this, i] {
                cancelPreview();
                selected = i;
                refresh();
            });
        cell.hit.onStateChange = [this, i] {
            auto& c = cells[i];
            const bool held = c.hit.isDown();
            if (c.down == held)
                return;
            c.down = held;
            if (held) {
                cancelPreview();
                selected = i;
                refresh();
            }
            sampler.preview(i, held);
        };
        cell.edit.setup(
            *this, "editPad" + key, "Edit " + role(browser, i) + " envelope",
            [this, i](Canvas& g, Rect r, bool over) {
                panel(g, r.reduced(1), 9, over ? soft : raised);
                symbol(g, Shape::envelope, r.withSizeKeepingCentre(24, 24),
                       over || i == selected ? tintFor(browser, i) : muted);
            },
            [this, i] {
                selected = i;
                expand(2);
            });
        cell.lock.setup(
            *this, "lock" + key, "Lock " + role(browser, i),
            [this, i](Canvas& g, Rect r, bool hot) {
                const bool locked = browser.session().kit.locked[i];
                const auto colour = locked ? tintFor(browser, i) : muted;
                panel(g, r.reduced(1), 8,
                      locked ? colour.withAlpha(.14f)
                      : hot  ? soft
                             : raised,
                      locked ? colour : ink.withAlpha(.055f));
                const Text title = locked ? "Locked" : "Lock";
                const float x = r.getCentreX() - (length(title, 16, medium) + 25.f) * .5f;
                g.setColour(colour);
                g.fillRoundedRectangle(x, 19, 14, 11, 2);
                juce::Path bow;
                bow.startNewSubPath(x + 2, 20);
                bow.lineTo(x + 2, 16);
                bow.cubicTo(x + 2, 9, x + 12, 9, x + 12, 16);
                if (locked)
                    bow.lineTo(x + 12, 20);
                g.strokePath(bow, juce::PathStrokeType(2));
                text(g, title, r.withTrimmedLeft(25), 16, colour, medium, Align::centred);
            },
            [this, i] { browser.lockPad(i); });
        cell.swap.setup(
            *this, "swap" + key, "Replace " + role(browser, i),
            [](Canvas& g, Rect r, bool hot) { button(g, r, "Swap", hot); },
            [this, i] {
                selected = i;
                swapSelected();
            });
    }
    swapCurrent.setup(
        *this, "swapSelected", "Replace selected pad", [](Canvas& g, Rect r, bool hot) { button(g, r, "Swap", hot); },
        [this] { swapSelected(); });
    nearby.setup(
        *this, "padNearby", "Pin this pad and find similar sounds in the full library",
        [](Canvas& g, Rect r, bool hot) {
            panel(g, r.reduced(1), 8, hot ? soft : raised, line);
            symbol(g, Shape::nearby, {13, 10, 21, 21}, ink);
            text(g, "Nearby", r.withTrimmedLeft(45), 16, ink, medium);
        },
        [this] {
            const auto id = browser.padSound(selected);
            if (id == none)
                return;
            browser.view(true);
            browser.filter({});
            browser.pin(id, false);
        });
    assign.setup(
        *this, "usePin", "Assign pinned sound",
        [this](Canvas& g, Rect r, bool hot) {
            const auto* s = browser.sound(browser.selected());
            panel(g, r.reduced(1), 9, hot ? soft : inset, line);
            symbol(g, Shape::pin, {15, 14, 22, 22}, paintFor(s));
            const auto other = browser.pinPad();
            const auto action =
                other == none || other == selected
                    ? Text("Use pin")
                    : (!browser.padSource(selected) ? "Move from " : "Trade with ") + role(browser, other);
            text(g, action, r.withTrimmedLeft(48), 16, ink, medium);
            const auto label = r.withTrimmedLeft(64 + length(action, 16, medium)).withTrimmedRight(17);
            if (s)
                text(g, sampleLabel(s->caption(), label.getWidth(), 16), label, 16, muted, regular,
                     Align::centredRight);
        },
        [this] { browser.assignPin(selected); });
    mode.setup({{"One shot", "Play to the end."},
                {"Gate", "Release when the note ends."},
                {"Loop", "Hold to loop between L1 and L2. Move L1 past Start to blend the seam."}},
               [this](int index) {
                   auto m = browser.session().kit.mix;
                   m.pads[selected].mode = static_cast<Mode>(index);
                   browser.mix(m);
               });
    addAndMakeVisible(mode);
    bus.setup({{"Body", "Route this pad to Body."}, {"Air", "Route this pad to Air."}}, [this](int index) {
        auto m = browser.session().kit.mix;
        m.pads[selected].bus = index;
        browser.mix(m);
    });
    addAndMakeVisible(bus);
    balance.setup(
        {{"As previewed", "Use the same gain as the Map. Keep all pad and group settings."},
         {"Match hits", "Balance hits by pad role. Your level, pan, envelope and group settings still apply."}},
        [this](int index) {
            auto m = browser.session().kit.mix;
            m.matchHits = index == 1;
            browser.mix(m);
        });
    addAndMakeVisible(balance);
    for (Id i = 0; i < knobs.size(); ++i) {
        auto& s = knobs[i];
        const bool group = i >= fields.size();
        const auto& spec = fields[group ? 0 : i];
        const Text name = group ? Text(groupNames[i - 8]) + " bus" : Text(spec.label);
        s.setTitle(name);
        s.setComponentID("kit" + name);
        s.setWantsKeyboardFocus(true);
        s.setSliderStyle(i < 3 ? juce::Slider::RotaryHorizontalVerticalDrag : juce::Slider::LinearHorizontal);
        s.setTextBoxStyle(i < 3 ? juce::Slider::TextBoxBelow : juce::Slider::TextBoxRight, false, 99, 32);
        s.setRange(spec.lo, spec.hi, spec.step);
        if (spec.hi >= 1000)
            s.setSkewFactorFromMidPoint(100);
        s.setTextValueSuffix(spec.unit);
        s.setDoubleClickReturnValue(true, group ? 100 : (Pad{}.*spec.member) * spec.scale);
        s.setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        s.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        s.setColour(juce::Slider::textBoxTextColourId, ink);
        s.setTooltip(name + ". Double-click to reset or type a value.");
        editor.watch(s);
        s.onValueChange = [this, i] {
            auto m = browser.session().kit.mix;
            if (i >= 8)
                m.bus[i - 8] = static_cast<float>(knobs[i].getValue() / 100);
            else
                m.pads[selected].*fields[i].member = static_cast<float>(knobs[i].getValue() / fields[i].scale);
            auto& v = knobs[i];
            if (m == browser.session().kit.mix)
                return;
            browser.mix(m, v.continuing);
            if (editMode && i >= 3 && i < 8)
                editor.audition(i == 7 ? EditCue::release : EditCue::point, v.dragging, std::min<Id>(i - 3, 2));
            v.continuing = v.dragging;
        };
        addAndMakeVisible(s);
    }
}
KitPage::~KitPage() {
    release();
    sampler.beat(false);
}
void KitPage::release() {
    cancelPreview();
    editor.cancelAudition();
    for (Id i = 0; i < kPads; ++i)
        if (cells[i].down) {
            cells[i].down = false;
            sampler.preview(i, false);
        }
}
void KitPage::enablementChanged() {
    if (!isEnabled())
        release();
}
void KitPage::visibilityChanged() {
    if (!isShowing())
        release();
}
void KitPage::focusPad() { cells[selected].hit.grabKeyboardFocus(); }
void KitPage::previewAfterSwap(Id i) {
    if (i >= kPads || sampler.running() || !browser.standalone())
        return;
    const auto* sound = browser.padSource(i);
    if (!sound)
        return;
    previewPad = i;
    previewSound = sound->clip.digest;
}
void KitPage::newKit() {
    if (editing() || !browser.canRoll())
        return;
    cancelPreview();
    editor.cancelAudition();
    browser.roll();
    refresh();
}
void KitPage::swapSelected() {
    if (editing() || !browser.canRoll(selected))
        return;
    editor.cancelAudition();
    browser.roll(selected);
    previewAfterSwap(selected);
    refresh();
}
void KitPage::stepHistory(bool forward) {
    if (editing() || !(forward ? browser.canRedoKit() : browser.canUndoKit()))
        return;
    editor.cancelAudition();
    cancelPreview();
    const auto before = browser.session().kit.hashes;
    if (forward)
        browser.redoKit();
    else
        browser.undoKit();
    Id changed = none;
    for (Id i = 0; i < kPads; ++i) {
        if (before[i] == browser.session().kit.hashes[i])
            continue;
        if (changed != none) {
            changed = none;
            break;
        }
        changed = i;
    }
    if (changed != none) {
        selected = changed;
        previewAfterSwap(changed);
    }
    refresh();
}
void KitPage::toggleBeat() {
    cancelPreview();
    if (preview.isEnabled())
        sampler.beat(!sampler.running());
    poll();
}
void KitPage::expand(int modeIndex) {
    cancelPreview();
    if (editMode != modeIndex)
        editor.cancelAudition();
    editMode = modeIndex;
    if (onExpand)
        onExpand(editMode);
    resized();
    refresh();
}
void KitPage::poll() {
    if (previewPad != none && !browser.kitBusy()) {
        const Id i = previewPad;
        cancelPreview();
        const auto* sound = browser.padSource(i);
        if (isVisible() && isEnabled() && selected == i && !sampler.running() && sound &&
            sound->clip.digest == previewSound && browser.renderedPad(i).source) {
            sampler.beginEdit(i, EditCue::hit, 0);
            sampler.endEdit();
        }
    }
    const bool reduced = browser.session().reduceMotion;
    const double time = juce::Time::getMillisecondCounterHiRes();
    const auto elapsed = static_cast<float>(std::max(0., time - lastPoll));
    lastPoll = time;
    const auto now = reduced ? -1 : sampler.step();
    for (Id i = 0; i < cells.size(); ++i) {
        auto& cell = cells[i];
        const float target = i == selected ? 1.f : 0.f;
        if (cell.selection != target || cell.flash > 0) {
            const auto delta = elapsed / 130.f;
            cell.selection = std::abs(target - cell.selection) <= delta
                                 ? target
                                 : cell.selection + std::copysign(delta, target - cell.selection);
            cell.flash = std::max(0.f, cell.flash - elapsed / 240.f);
            if (reduced || editMode) {
                cell.selection = target;
                cell.flash = 0;
            }
            if (!editMode)
                repaint(cell.hit.getBounds().expanded(11, 0).translated(0, -6).withHeight(290));
        }
        const auto progress = sampler.position(i);
        const float next = reduced && progress >= 0 ? 0.f : progress;
        if (cells[i].position == next)
            continue;
        if (!editMode && (cells[i].position < 0) != (next < 0))
            repaint(cells[i].hit.getBounds().expanded(10, 0).translated(0, -5).withHeight(288));
        cells[i].position = next;
        cells[i].hit.repaint();
    }
    if (editMode)
        editor.poll(reduced ? -1.f : editMode == 2 ? sampler.envelopePosition(selected) : cells[selected].position);
    if (step != now) {
        step = now;
        repaint(610, 0, 400, 58);
    }
    if (playing != sampler.running()) {
        playing = sampler.running();
        preview.label(playing ? "Stop beat" : "Play beat at 96 BPM");
        preview.repaint();
    }
}
void KitPage::refresh() {
    const auto& k = browser.session().kit;
    editor.setVisible(editMode != 0);
    if (editMode)
        editor.showPad(selected, editMode == 2, tintFor(browser, selected));
    editCurve.setVisible(!editMode);
    balance.setVisible(!editMode);
    balance.select(k.mix.matchHits ? 1 : 0);
    hearEdits.setVisible(editMode != 0);
    hearEdits.setEnabled(browser.padSource(selected) != nullptr);
    bool filled = false;
    for (Id i = 0; i < kPads; ++i) {
        const auto* s = browser.padSource(i);
        filled |= s != nullptr;
        auto& c = cells[i];
        c.hit.label(role(browser, i) + ", MIDI " + Text(notes[i]) + ", " + (s ? s->caption() : "empty") +
                    (s && k.mix.matchHits ? ", " + trimLabel(i) : Text{}));
        c.hit.setTooltip(c.hit.getTitle() +
                         (s && !editMode ? Text("\nRidges show peak and sustained frequencies.") : Text{}));
        c.lock.label((k.locked[i] ? "Unlock " : "Lock ") + role(browser, i));
        c.lock.setToggleState(k.locked[i], juce::dontSendNotification);
        c.swap.setEnabled(browser.canRoll(i));
        c.swap.setTooltip(k.locked[i]          ? "Unlock " + role(browser, i) + " to swap"
                          : c.swap.isEnabled() ? "Try another " + role(browser, i).toLowerCase()
                                               : "No other confident match for " + role(browser, i).toLowerCase());
        c.swap.setVisible(!editMode);
        c.lock.setVisible(!editMode);
        c.edit.setVisible(!editMode);
        c.edit.setEnabled(s != nullptr);
        if (!s)
            c.spectrum = {};
        else if (!editMode && (!c.spectrum.isValid() || s->clip.digest != c.fingerprint)) {
            if (c.spectrum.isValid() && !browser.session().reduceMotion)
                c.flash = 1;
            c.fingerprint = s->clip.digest;
            c.spectrum = relief(*browser.padProfile(i), tintFor(browser, i));
        }
    }
    swapCurrent.setVisible(editMode != 0);
    swapCurrent.setEnabled(cells[selected].swap.isEnabled());
    swapCurrent.label("Replace " + role(browser, selected));
    swapCurrent.setTooltip(cells[selected].swap.getTooltip());
    nearby.setEnabled(browser.padSound(selected) != none);
    nearby.label(nearby.isEnabled()            ? "Pin this pad and find similar sounds in this map"
                 : browser.padSource(selected) ? "This sound belongs to another map"
                                               : "Choose a sound for this pad");
    preview.setEnabled(sampler.running() || (filled && !browser.kitBusy()));
    roll.setEnabled(browser.canRoll());
    roll.setTooltip(!roll.isEnabled()      ? "No unlocked pads with suitable alternatives"
                    : browser.standalone() ? "New kit   N"
                                           : "Replace unlocked pads");
    undo.setEnabled(browser.canUndoKit());
    redo.setEnabled(browser.canRedoKit());
    assign.setEnabled(browser.canAssignPin(selected));
    const auto source = browser.pinPad();
    assign.label(source == none || source == selected
                     ? "Assign pinned sound to " + role(browser, selected)
                     : (!browser.padSource(selected)
                            ? "Move pinned sound from " + role(browser, source) + " to " + role(browser, selected)
                            : "Trade " + role(browser, selected) + " with " + role(browser, source)));
    refreshShape();
    poll();
    repaint();
}
void KitPage::refreshShape() {
    const auto& k = browser.session().kit;
    const auto& pad = k.mix.pads[selected];
    for (Id j = 0; j < points.size(); ++j) {
        auto& btn = points[j];
        btn.setVisible(pad.custom && j < pad.shape.count);
        if (!btn.isVisible())
            continue;
        const auto& pt = pad.shape.points[j];
        btn.setToggleState(editor.point() == j, juce::dontSendNotification);
        btn.label((editor.point() == j ? Text("Selected point ") : Text("Point ")) + Text(static_cast<int>(j + 1)) +
                  ", " + Text(pt.ms, 1) + " ms, " + Text(pt.level * 100, 1) + " percent, bend " +
                  Text(pt.bend * 100, 0) + (j + 1 == pad.shape.sustain && pad.mode != Mode::shot ? ", hold" : ""));
    }
    mode.select(static_cast<int>(pad.mode));
    bus.select(pad.bus);
    for (Id i = 0; i < knobs.size(); ++i) {
        auto& s = knobs[i];
        s.setVisible(i >= 8 ? !editMode : i < 3 || !pad.custom);
        s.tint = i < 8 ? tintFor(browser, selected) : ink;
        const auto v = i < 8 ? (pad.*fields[i].member) * fields[i].scale : k.mix.bus[i - 8] * 100.;
        s.setValue(v, juce::dontSendNotification);
    }
    repaint(1030, 0, 478, 833);
}
Text KitPage::trimLabel(Id i) const {
    if (browser.kitBusy())
        return "Preparing audio";
    const auto audio = browser.renderedPad(i);
    if (!audio.source)
        return "No audio";
    const auto gain = juce::Decibels::gainToDecibels(audio.matchRatio);
    return "Trim " + Text(gain >= .05f ? "+" : "") + Text(std::abs(gain) < .05f ? 0.f : gain, 1) + " dB";
}
void KitPage::drawPad(Canvas& g, Rect r, Id i, bool hot) {
    const auto* s = browser.padSource(i);
    const auto colour = tintFor(browser, i);
    const auto live = cells[i].position >= 0;
    const bool chosen = i == selected;
    if (editMode) {
        const auto fill = hot ? soft : surface;
        wash(g, r.reduced(1), fill.interpolatedWith(colour, chosen ? .25f : .04f), fill, 10);
        panel(g, r.reduced(1), 10, juce::Colours::transparentBlack, chosen ? colour : line, chosen ? 1.7f : 1.f);
        text(g, role(browser, i), {13, 6, r.getWidth() - 23, 26}, 17, chosen || live ? ink : muted, bold);
        if (s)
            wave(g, r.reduced(14, 0).withTrimmedTop(34).withHeight(23), *s, colour, cells[i].position);
        if (browser.session().kit.locked[i]) {
            g.setColour(ink);
            g.fillEllipse(r.getWidth() - 20, 16, 7, 7);
        }
        return;
    }
    // The extra inset is part of the target and leaves room for the tab cue.
    const Canvas::ScopedSaveState insetPad(g);
    g.setOrigin(9, 8);
    r = r.reduced(9, 8).withPosition(0, 0);
    const auto right = Align::centredRight;
    text(g, role(browser, i), {1, -1, 190, 39}, 25, ink, bold, Align::centredLeft, -.03f);
    caption(g, "GM " + Text(notes[i]), {183, 1, r.getWidth() - 184, 34}, chosen ? colour : muted, right);
    const Rect strip{0, 39, r.getWidth(), 99};
    if (s) {
        g.setOpacity(hot || live || chosen ? 1.f : .89f);
        g.drawImage(cells[i].spectrum, strip);
        wave(g, {149, 173, 128, 29}, *s, colour, cells[i].position);
    } else
        text(g, "Empty", strip, 17, muted, regular, Align::centred);
    const auto title = s                                              ? s->caption()
                       : browser.session().kit.hashes[i].isNotEmpty() ? Text("Missing sound")
                                                                      : Text("Assign a pinned sound");
    text(g, sampleLabel(title, r.getWidth() - 4, 17, medium), {1, 143, r.getWidth() - 2, 33}, 17, ink, medium);
    if (s) {
        const auto duration = static_cast<double>(s->clip.frames) / s->clip.rate;
        const auto& p = browser.session().kit.mix.pads[i];
        const auto seconds =
            duration * (p.region.end - p.region.start) * (p.independent ? p.duration : std::exp2(-p.tune / 12.));
        text(g, Text(seconds, 2) + " s" + middle() + Text(groupNames[browser.session().kit.mix.pads[i].bus]),
             {1, 175, 143, 26}, 15, muted);
    }
}
void KitPage::drawSteps(Canvas& g) {
    for (int i = 0; i < 16; ++i) {
        const auto x = 616.f + static_cast<float>(i) * 19.f + static_cast<float>(i / 4) * 6.f;
        const auto& pattern = browser.session().kit.mix.patterns[static_cast<Id>(std::max(0, sampler.variation()))];
        std::array<float, kPads> hits{};
        for (Id row = 0; row < kPads; ++row)
            hits[row] = pattern.steps[row][static_cast<Id>(i)] / 127.f;
        if (i == step)
            panel(g, {x - 2, 0, 18, 52}, 4, iris.withAlpha(.28f));
        for (Id row = 0; row < kPads; ++row) {
            const auto y = 4.f + static_cast<float>(row) * 5.3f;
            const auto c = hits[row] > 0 ? (i == step ? ink : tintFor(browser, row).withAlpha(.48f + .52f * hits[row]))
                                         : (i % 4 == 0 ? line : raised);
            panel(g, {x, y, 14, 3.6f}, 1.2f, c);
        }
    }
    const auto tempo = sampler.running() ? sampler.tempo() : browser.session().kit.mix.tempo;
    text(g, Text(juce::roundToInt(tempo)), {919, 0, 89, 32}, 23, ink, bold, Align::centredRight);
    caption(g, "BPM", {920, 29, 88, 21}, muted, Align::centredRight);
}
void KitPage::paint(Canvas& g) {
    drawSteps(g);
    if (!editMode) {
        for (Id i = 0; i < kPads; ++i) {
            const auto area = cells[i].hit.getBounds().toFloat().expanded(10, 0).translated(0, -5).withHeight(288);
            const auto c = tintFor(browser, i);
            const bool live = cells[i].position >= 0;
            const auto amount = cells[i].selection;
            const float ease = amount * amount * (3.f - 2.f * amount);
            const auto light = .085f + .135f * ease + .13f * cells[i].flash + (live ? .1f : 0.f);
            wash(g, area, surface.interpolatedWith(c, light), rail, 15);
            panel(g, area, 15, juce::Colours::transparentBlack, line.interpolatedWith(c, ease), 1.f + .8f * ease);
            panel(g, {area.getX() + 20, area.getY(), 45, 3.5f}, 1.75f, c);
        }
        wash(g, {28, 685, 980, 148}, surface, rail, 15);
        text(g, "Group levels", {52, 703, 300, 32}, 20, ink, medium);
        const auto status = browser.session().kit.mix.matchHits && browser.padSource(selected)
                                ? role(browser, selected) + middle() + trimLabel(selected)
                            : browser.kitBusy() ? Text("Preparing audio")
                                                : Text("Stereo out");
        text(g, status, {283, 703, 332, 32}, 16, muted, regular, Align::centredRight);
        for (Id i = 0; i < 2; ++i)
            text(g, groupNames[i], {52 + 480.f * static_cast<float>(i), 753, 65, 42}, 17, ink, medium);
    }
    const auto* sound = browser.padSource(selected);
    const auto c = tintFor(browser, selected);
    wash(g, {1030, 0, 478, 833}, surface, rail, 16);
    wash(g, {1030, 0, 478, 167}, surface.interpolatedWith(c, .16f), surface.withAlpha(0.f), 16);
    panel(g, {1030, 0, 478, 833}, 16, juce::Colours::transparentBlack, line);
    text(g, role(browser, selected), {1055, 12, 288, 43}, 31, ink, bold, Align::centredLeft, -.035f);

    text(g, sound ? sampleLabel(sound->caption(), 425, 18) : "Empty pad", {1056, 57, 425, 28}, 18, c);
    rule(g, 1057, 350, 424);
    const auto& p = browser.session().kit.mix.pads[selected];
    text(g, p.custom ? "Breakpoints" : "Amplitude", {1056, 362, 220, 37}, 20, ink, medium);
    auto s = p.curve();
    if (const auto ready = browser.renderedPad(selected); ready.source && !p.custom && p.mode == Mode::shot) {
        const auto limits = Bounds::from(p.region, ready.frames, ready.rate / 1000);
        s = p.timedCurve(limits.end - limits.start, ready.rate / 1000);
    }
    float total = 0;
    for (Id i = 0; i < s.count; ++i)
        total += s.points[i].ms;
    float px = 1058, level = 0;
    juce::Path curve;
    curve.startNewSubPath(px, 439);
    for (Id i = 0; i < s.count; ++i) {
        auto& pt = s.points[i];
        const float widthPx = 422 * pt.ms / std::max(1.f, total);
        for (int j = 1; j <= 24; ++j) {
            float t = static_cast<float>(j) / 24;
            curve.lineTo(px + t * widthPx, 439 - 32 * std::lerp(level, pt.level, contour(t, pt.bend)));
        }
        px += widthPx;
        level = pt.level;
    }
    auto area = curve;
    area.lineTo(px, 444);
    area.lineTo(1058, 444);
    area.closeSubPath();
    g.setGradientFill({c.withAlpha(.26f), {1058, 406}, c.withAlpha(0.f), {1058, 444}, false});
    g.fillPath(area);
    g.setColour(c);
    g.strokePath(curve, juce::PathStrokeType(2.2f));
    if (!p.custom) {
        for (Id i = 3; i < fields.size(); ++i)
            text(g, fields[i].label, {1056, static_cast<float>(rows[i]), 100, 42}, 17, ink);
    } else {
        text(g, p.mode == Mode::shot ? "Timed curve" : "Hold at " + Text(static_cast<int>(s.sustain)),
             {1056, 639, 213, 40}, 16, muted);
        text(g, Text(total, 1) + " ms", {1280, 639, 200, 40}, 16, muted, medium, Align::centredRight);
    }
    text(g, "Group", {1056, 286, 100, 42}, 17, ink);
}
void KitPage::resized() {
    editCurve.setBounds(1317, 360, 165, 40);
    hearEdits.setBounds(1331, 360, 151, 40);
    editor.setBounds(28, 156, 980, 677);
    for (Id i = 0; i < points.size(); ++i)
        points[i].setBounds(1053 + 108 * static_cast<int>(i % 4), 455 + 60 * static_cast<int>(i / 4), 108, 58);
    roll.setBounds(28, 0, 150, 52);
    undo.setBounds(190, 0, 110, 52);
    redo.setBounds(308, 0, 110, 52);
    preview.setBounds(430, 0, 164, 52);
    for (Id i = 0; i < kPads; ++i) {
        const int x = 47 + static_cast<int>(i % 3) * 332, y = 88 + static_cast<int>(i / 3) * 304;
        if (editMode)
            cells[i].hit.setBounds(28 + static_cast<int>(i) * 165, 73, 155, 67);
        else
            cells[i].hit.setBounds(x - 9, y - 8, 296, 224);
        cells[i].lock.setBounds(x, y + 218, 112, 42);
        cells[i].edit.setBounds(x + 232, y + 218, 46, 42);
        cells[i].swap.setBounds(x + 117, y + 218, 110, 42);
    }
    swapCurrent.setBounds(1232, 14, 110, 41);
    nearby.setBounds(1352, 14, 130, 41);
    bus.setBounds(1160, 285, 322, 43);
    balance.setBounds(638, 698, 346, 43);
    mode.setBounds(1056, 692, 426, 44);
    assign.setBounds(1056, 755, 426, 52);
    for (int i = 0; i < 3; ++i)
        knobs[static_cast<Id>(i)].setBounds(1051 + i * 150, 102, 136, 158);
    for (Id i = 3; i < 8; ++i)
        knobs[i].setBounds(1150, rows[i], 332, 42);
    for (int i = 0; i < 2; ++i)
        knobs[static_cast<Id>(8 + i)].setBounds(119 + 480 * i, 753, 381, 42);
}
} // namespace kd::ui
