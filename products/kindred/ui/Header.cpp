// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Header.h"

namespace kd::ui {
bool Header::Volume::keyPressed(const juce::KeyPress& key) {
    if (dragging || key.getModifiers().isAnyModifierKeyDown() ||
        (key != juce::KeyPress::leftKey && key != juce::KeyPress::rightKey && key != juce::KeyPress::upKey &&
         key != juce::KeyPress::downKey))
        return false;
    const ScopedDragNotification gesture(*this);
    return Navigable::keyPressed(key);
}

Header::~Header() {
    // The attachment is destroyed before the slider releases an active mouse drag.
    volume.onDragEnd = nullptr;
    if (volume.dragging)
        processor.level.endChangeGesture();
}

void Header::Volume::paint(Canvas& g) {
    auto area = getLocalBounds().toFloat();
    const float x = getPositionOfValue(getValue());
    const float mid = area.getCentreY();
    const float left = getPositionOfValue(getMinimum());
    const float right = getPositionOfValue(getMaximum());
    panel(g, {left, mid - 2, right - left, 4}, 2, line);
    if (x > left)
        panel(g, {left, mid - 2, x - left, 4}, 2, iris);
    g.setColour(ink);
    g.fillEllipse(x - 6, mid - 6, 12, 12);
}

Header::Header(Processor& p, Browser& b)
    : processor(p), browser(b), logo(mark()), connection(p.level, volume, nullptr) {
    setOpaque(true);
    brand.setup(
        *this, "about", "About Kindred",
        [this](Canvas& g, Rect, bool over) {
            g.setColour(over ? ink : iris);
            g.drawImage(logo, Rect{17, 11, 65, 47}, juce::RectanglePlacement::centred, true);
            text(g, "Kindred", {92, 4, 139, 39}, 29, ink, bold, Align::centredLeft, -.043f);
            text(g, "HUMAN BEING AUDIO", {94, 39, 149, 19}, 10.3f, over ? ink : muted, bold, Align::centredLeft, .115f);
        },
        [this] {
            if (about)
                about();
        });
    auto standard = [this](Action& a, const Text& id, const Text& label, Shape icon, std::function<void()> fn) {
        a.setup(
            *this, id, label,
            [icon](Canvas& g, Rect r, bool over) {
                if (over)
                    panel(g, r.reduced(4), 9, soft);
                symbol(g, icon,
                       r.withSizeKeepingCentre(icon == Shape::help ? 31.f : 25.f, icon == Shape::help ? 31.f : 25.f));
            },
            std::move(fn));
    };
    standard(folder, "folder", "Sound maps • Open, create or refresh", Shape::folder, [this] {
        if (open)
            open();
    });
    standard(guide, "help", "Help and display options  (?)", Shape::help, [this] {
        if (help)
            help();
    });
    standard(clearButton, "clear", "Clear search", Shape::close, [this] { clear(); });
    search.setComponentID("search");
    search.setTitle("Find a sound by name, type or folder");
    search.setTextToShowWhenEmpty("Find a sound", muted);
    search.setFont(font(18));
    search.setJustification(Align::centredLeft);
    search.setWantsKeyboardFocus(true);
    search.setInputRestrictions(256);
    search.setColour(juce::TextEditor::textColourId, ink);
    for (int id : {juce::TextEditor::backgroundColourId, juce::TextEditor::outlineColourId,
                   juce::TextEditor::focusedOutlineColourId})
        search.setColour(id, juce::Colours::transparentBlack);
    search.setColour(juce::TextEditor::highlightColourId, Colour(0xff47576du));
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
    addAndMakeVisible(search);
    volume.setComponentID("volume");
    volume.setTitle("Audition level");
    volume.setSliderStyle(juce::Slider::LinearHorizontal);
    volume.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    volume.setDoubleClickReturnValue(true, -9);
    volume.setWantsKeyboardFocus(true);
    volume.setTextValueSuffix(" dB");
    volume.setPopupDisplayEnabled(true, false, this);
    volume.onDragStart = [this] { volume.dragging = true; };
    volume.onDragEnd = [this] { volume.dragging = false; };
    volume.onValueChange = [this] {
        const auto db = volume.getValue();
        mute.label(db <= -60 ? "Unmute audition" : "Mute audition");
        volume.setTooltip(db <= -60 ? "Muted" : Text(db, 1) + " dB");
        mute.repaint();
        repaint(1381, 10, 90, 50);
    };
    addAndMakeVisible(volume);
    mute.setup(
        *this, "mute", "Mute audition",
        [this](Canvas& g, Rect r, bool over) {
            if (over)
                panel(g, r.reduced(4), 8, soft);
            symbol(g, volume.getValue() <= -60 ? Shape::mute : Shape::sound, r.withSizeKeepingCentre(25, 25));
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
    refresh();
}
void Header::find() {
    search.grabKeyboardFocus();
    search.selectAll();
    repaint();
}
void Header::clear() {
    search.setText({}, false);
    browser.filter({});
    if (leave)
        leave();
    refresh();
}
void Header::refresh() {
    if (search.getText() != browser.session().query)
        search.setText(browser.session().query, false);
    clearButton.setVisible(!search.isEmpty());
    repaint();
}
void Header::resized() {
    brand.setBounds(0, 0, 237, 70);
    search.setBounds(708, 15, 323, 40);
    folder.setBounds(1113, 9, 52, 52);
    clearButton.setBounds(1045, 12, 46, 46);
    mute.setBounds(1181, 11, 48, 48);
    volume.setBounds(1229, 10, 150, 50);
    guide.setBounds(1474, 9, 52, 52);
}
void Header::paint(Canvas& g) {
    wash(g, getLocalBounds().toFloat(), Colour(0xff1e2132u), header);
    rule(g, 0, 69, 1536);
    panel(g, {663, 13, 431, 44}, 11, inset, editing() ? iris : line, editing() ? 1.6f : 1.f);
    symbol(g, Shape::search, {678, 24, 22, 22}, muted);
    text(g, volume.getValue() <= -60 ? "Mute" : Text(volume.getValue(), 1) + " dB", {1381, 10, 86, 50}, 15, muted,
         medium, Align::centredRight);
    if (search.isEmpty())
        cap(g, {1050, 23, 27, 24}, "/");
}
} // namespace kd::ui
