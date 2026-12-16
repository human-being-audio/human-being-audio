// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Header.h"
#include "Brand.h"

namespace kd::ui {
namespace {
const Rect titleArea{400, 8, 456, 40}, searchWell{872, 12, 352, 32};
} // namespace
Text Header::describe(const ScanState& p) {
    const auto n = Text(static_cast<juce::int64>(p.done));
    switch (p.stage) {
    case kd::Stage::qualify:
        return "Checking one-shots" + middle() + n + " checked";
    case kd::Stage::opening:
        return "Opening";
    case kd::Stage::discover:
        return "Finding samples" + middle() + n;
    case kd::Stage::analyze:
        return "Analysing " + n + " of " + Text(static_cast<juce::int64>(p.count));
    case kd::Stage::arrange:
        return "Placing sounds";
    case kd::Stage::save:
        return "Saving";
    }
    return {};
}

bool Header::Volume::keyPressed(const juce::KeyPress& key) {
    if (dragging || key.getModifiers().isAnyModifierKeyDown() ||
        (key != juce::KeyPress::leftKey && key != juce::KeyPress::rightKey && key != juce::KeyPress::upKey &&
         key != juce::KeyPress::downKey))
        return false;
    const ScopedDragNotification gesture(*this);
    return Navigable::keyPressed(key);
}
void Header::Volume::mouseEnter(const juce::MouseEvent& e) {
    Navigable::mouseEnter(e);
    repaint();
}
void Header::Volume::mouseExit(const juce::MouseEvent& e) {
    Navigable::mouseExit(e);
    repaint();
}
void Header::Volume::paint(Canvas& g) {
    const auto db = getValue();
    TapeLook look;
    look.caption = "Audition";
    look.number = db <= -60 ? Text("Mute") : Text(db, 1);
    look.unit = db <= -60 ? Text{} : Text("dB");
    look.position = static_cast<float>(valueToProportionOfLength(db));
    look.light = light;
    look.over = isMouseOverOrDragging();
    look.compact = true;
    look.enabled = isEnabled();
    tape(g, getLocalBounds().toFloat(), look);
}

Header::~Header() {
    // The attachment is destroyed before the slider releases an active mouse drag.
    volume.onDragEnd = nullptr;
    if (volume.dragging)
        processor.level.endChangeGesture();
}

Header::Header(Processor& p, Browser& b) : processor(p), browser(b), connection(p.level, volume, nullptr) {
    setOpaque(true);
    brand.setup(
        *this, "about", "About Kindred",
        [](Canvas& g, Rect r, bool over) {
            if (over)
                panel(g, r, 3, hoverWash);
            brand::drawLogotype(g, {r.getX() + 12, r.getCentreY() - 10}, 20, ink,
                                [](float size) { return font(size, medium); });
        },
        [this] {
            if (about)
                about();
        });
    folder.setup(
        *this, "folder", "Sound maps. Open, create or refresh a map.",
        [this](Canvas& g, Rect r, bool over) {
            if (over)
                panel(g, r, 3, hoverWash);
            const auto* lib = browser.library();
            const auto name =
                lib ? (lib->mapName.isEmpty() ? lib->location.getFileName() : lib->mapName) : Text("Sound maps");
            const auto right = progress.isNotEmpty() ? progress : title();
            const float rw = right.isEmpty() ? 0.f : length(right, type::body) + 12;
            const auto label = sampleLabel(name, r.getWidth() - rw - 60, type::body, medium);
            const float lw = length(label, type::body, medium);
            float x = r.getCentreX() - (22 + lw + rw) * .5f;
            symbol(g, Shape::folder, {x, r.getCentreY() - 8, 16, 16}, over ? ink : tertiary);
            x += 22;
            text(g, label, {x, r.getY(), lw + 2, r.getHeight()}, type::body, ink, medium);
            if (rw > 0)
                text(g, right, {x + lw + 12, r.getY(), rw, r.getHeight()}, type::body,
                     progress.isNotEmpty() ? secondary : tertiary);
        },
        [this] {
            if (open)
                open();
        });
    guide.setup(
        *this, "help", "Help and display options  (?)",
        [](Canvas& g, Rect r, bool over) { textButton(g, r, {}, over, false, Shape::help); },
        [this] {
            if (help)
                help();
        });
    clearButton.setup(
        *this, "clear", "Clear search",
        [](Canvas& g, Rect r, bool over) { textButton(g, r, {}, over, false, Shape::close); }, [this] { clear(); });
    search.setComponentID("search");
    search.setTitle("Find a sound by name, type or folder");
    search.setTextToShowWhenEmpty("Search sounds", tertiary);
    search.setFont(font(type::body));
    search.setJustification(Align::centredLeft);
    search.setWantsKeyboardFocus(true);
    search.setInputRestrictions(256);
    search.setColour(juce::TextEditor::textColourId, ink);
    for (int id : {juce::TextEditor::backgroundColourId, juce::TextEditor::outlineColourId,
                   juce::TextEditor::focusedOutlineColourId})
        search.setColour(id, juce::Colours::transparentBlack);
    search.setColour(juce::TextEditor::highlightColourId, ink.withAlpha(.22f));
    search.setColour(juce::CaretComponent::caretColourId, ink);
    search.setBorder({0, 0, 0, 0});
    search.setIndents(0, 0);
    search.onEscapeKey = [this] { clear(); };
    search.onReturnKey = [this] {
        browser.filter(search.getText());
        browser.acceptSearch();
        if (leave)
            leave();
    };
    search.onTextChange = [this] {
        if (browser.session().kit.open && search.getText().isNotEmpty())
            browser.view(false);
        browser.filter(search.getText());
    };
    search.onFocusLost = [this] { repaint(searchWell.toNearestInt()); };
    addAndMakeVisible(search);
    volume.setComponentID("volume");
    volume.setTitle("Audition level");
    volume.setSliderStyle(juce::Slider::LinearHorizontal);
    volume.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    volume.setSliderSnapsToMousePosition(false);
    volume.setMouseDragSensitivity(220);
    volume.setDoubleClickReturnValue(true, -9);
    volume.setWantsKeyboardFocus(true);
    volume.setTextValueSuffix(" dB");
    volume.setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    volume.onDragStart = [this] { volume.dragging = true; };
    volume.onDragEnd = [this] { volume.dragging = false; };
    volume.onValueChange = [this] {
        const auto db = volume.getValue();
        mute.label(db <= -60 ? "Unmute audition" : "Mute audition");
        volume.setTooltip(db <= -60 ? "Muted" : Text(db, 1) + " dB. Drag, scroll or use the arrow keys.");
        mute.repaint();
    };
    addAndMakeVisible(volume);
    mute.setup(
        *this, "mute", "Mute audition",
        [this](Canvas& g, Rect r, bool over) {
            textButton(g, r, {}, over, false, volume.getValue() <= -60 ? Shape::mute : Shape::sound);
        },
        [this] {
            const auto db = volume.getValue();
            if (db > -60)
                unmute = db;
            processor.level.beginChangeGesture();
            processor.level.setValueNotifyingHost(
                processor.level.convertTo0to1(static_cast<float>(db <= -60 ? unmute : -60)));
            processor.level.endChangeGesture();
        });
    volume.onValueChange();
    refresh();
}
Text Header::title() const {
    const auto* lib = browser.library();
    if (!lib)
        return {};
    const auto total = lib->sounds.size();
    const auto shown = browser.count();
    Text t = shown == total ? Text(static_cast<juce::int64>(total)) + (total == 1 ? " sound" : " sounds")
                            : Text(static_cast<juce::int64>(shown)) + " of " + Text(static_cast<juce::int64>(total));
    if (lib->failures)
        t << middle() << Text(static_cast<juce::int64>(lib->failures)) << " unreadable";
    return t;
}
void Header::setLight(Colour c) {
    if (volume.light == c)
        return;
    volume.light = c;
    volume.repaint();
}
void Header::find() {
    search.grabKeyboardFocus();
    search.selectAll();
    repaint(searchWell.toNearestInt());
}
void Header::clear() {
    search.setText({}, false);
    browser.filter({});
    if (leave)
        leave();
    refresh();
}
bool Header::poll() {
    const auto state = browser.progress();
    const auto line = state ? describe(*state) : Text{};
    const float now = state && state->stage == kd::Stage::analyze && state->count > 0
                          ? static_cast<float>(state->done) / static_cast<float>(state->count)
                      : state ? 0.f
                              : -1.f;
    if (line != progress || std::abs(now - fraction) > .002f) {
        progress = line;
        fraction = now;
        folder.repaint();
        repaint(0, height - 2, ui::width, 2);
    }
    return state.has_value();
}
void Header::refresh() {
    if (search.getText() != browser.session().query)
        search.setText(browser.session().query, false);
    clearButton.setVisible(!search.isEmpty());
    const auto* lib = browser.library();
    folder.label(lib ? (lib->mapName.isEmpty() ? lib->location.getFileName() : lib->mapName) + middle() + title() +
                           ". Sound maps: open, create or refresh."
                     : Text("Sound maps. Open, create or refresh a map."));
    poll();
    repaint();
}
void Header::resized() {
    brand.setBounds(8, 8, 118, 40);
    folder.setBounds(titleArea.toNearestInt());
    search.setBounds(904, 12, 288, 32);
    clearButton.setBounds(1194, 14, 28, 28);
    mute.setBounds(1240, 12, 32, 32);
    volume.setBounds(1282, 12, 172, 32);
    guide.setBounds(1478, 10, 40, 36);
}
void Header::paint(Canvas& g) {
    g.fillAll(ground);
    rule(g, 0, static_cast<float>(height - 1), static_cast<float>(ui::width));
    fieldWell(g, searchWell, editing());
    symbol(g, Shape::search, {searchWell.getX() + 12, searchWell.getCentreY() - 8, 16, 16}, tertiary);
    if (search.isEmpty() && !editing())
        cap(g, {searchWell.getRight() - 30, searchWell.getY() + 6, 20, 20}, "/");
    if (fraction >= 0) {
        g.setColour(hairline);
        g.fillRect(0.f, static_cast<float>(height - 1), static_cast<float>(ui::width), 1.f);
        g.setColour(ink.withAlpha(.7f));
        g.fillRect(0.f, static_cast<float>(height - 1), static_cast<float>(ui::width) * std::max(fraction, .02f), 1.f);
    }
}
} // namespace kd::ui
