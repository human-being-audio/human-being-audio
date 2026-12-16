// SPDX-License-Identifier: AGPL-3.0-or-later
#include "SoundList.h"
#include "Card.h"
#include "SoundMenu.h"

namespace kd::ui {
SoundList::SoundList(Browser& b, Highlight& hi) : browser(b), state(hi), list("results", this) {
    setComponentID("soundList");
    list.setComponentID("results");
    list.setTitle("Results");
    list.setRowHeight(rowHeight);
    list.setOutlineThickness(0);
    list.setColour(juce::ListBox::backgroundColourId, ground);
    list.setColour(juce::ListBox::outlineColourId, juce::Colours::transparentBlack);
    list.setMultipleSelectionEnabled(false);
    list.setWantsKeyboardFocus(true);
    auto& bar = list.getVerticalScrollBar();
    bar.setColour(juce::ScrollBar::thumbColourId, ink.withAlpha(.18f));
    bar.setColour(juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);
    list.getViewport()->setScrollBarThickness(8);
    list.addMouseListener(this, true);
    addAndMakeVisible(list);
}
SoundList::~SoundList() { list.removeMouseListener(this); }

const std::vector<Id>& SoundList::rows() const { return starredOnly ? browser.starredResults() : browser.results(); }
Id SoundList::rowSound(int row) const {
    const auto& r = rows();
    return row >= 0 && static_cast<Id>(row) < r.size() ? r[static_cast<Id>(row)] : none;
}
int SoundList::rowOf(Id sound) const {
    const auto& r = rows();
    const auto it = std::find(r.begin(), r.end(), sound);
    return it == r.end() ? -1 : static_cast<int>(it - r.begin());
}
void SoundList::showStarred(bool starred) {
    if (starredOnly == starred)
        return;
    starredOnly = starred;
    list.setTitle(starred ? "Starred" : "Results");
    seen = ~std::uint64_t{};
    refresh();
}
void SoundList::visibilityChanged() {
    if (isVisible())
        refresh();
}
void SoundList::refresh() {
    if (!isVisible() || seen == browser.revision())
        return;
    seen = browser.revision();
    ++caught;
    const juce::ScopedValueSetter<bool> quiet(syncing, true);
    list.updateContent();
    const auto row = rowOf(state.playing != none ? state.playing : browser.selected());
    if (row < 0)
        list.deselectAllRows();
    else if (list.getSelectedRow() != row)
        list.selectRow(row, true, true);
    list.repaint();
}
void SoundList::refreshPlayback(Id prior) {
    if (!isVisible())
        return;
    for (const auto id : {prior, state.playing, state.hover})
        if (const auto row = rowOf(id); row >= 0)
            list.repaintRow(row);
}
void SoundList::resized() { list.setBounds(getLocalBounds()); }

int SoundList::getNumRows() { return static_cast<int>(rows().size()); }

Rect SoundList::starArea(int w) const { return {static_cast<float>(w) - 92, 0, 28, static_cast<float>(rowHeight)}; }

void SoundList::paintListBoxItem(int row, Canvas& g, int w, int h, bool selected) {
    const auto id = rowSound(row);
    const auto* s = browser.sound(id);
    if (!s)
        return;
    const Rect r{0, 0, static_cast<float>(w), static_cast<float>(h)};
    const bool playing = id == state.playing;
    const bool over = row == hot || id == state.hover;
    if (selected || over)
        panel(g, r.reduced(0, 1), 4, selected ? pressedWash : hoverWash);
    const auto c = paintFor(s);
    g.setColour(c);
    g.fillEllipse(10, r.getCentreY() - 3, 6, 6);
    wave(g, {26, 10, 56, r.getHeight() - 20}, *s, c, playing ? state.progress : -1);
    const float right = static_cast<float>(w) - 98;
    text(g, sampleLabel(s->caption(), right - 96, type::body), {96, 0, right - 96, r.getHeight()}, type::body,
         id == browser.selected() ? ink
         : selected || over       ? ink
                                  : secondary);
    const bool star = browser.starred(id);
    if (star || over)
        symbol(g, star ? Shape::starred : Shape::star, starArea(w).withSizeKeepingCentre(14, 14),
               star ? ink : tertiary);
    text(g, lengthText(*s), {static_cast<float>(w) - 62, 0, 52, r.getHeight()}, type::small, tertiary, regular,
         Align::centredRight);
    if (id == browser.selected())
        g.fillRect(Rect{0, 8, 2, r.getHeight() - 16});
}

void SoundList::selectedRowsChanged(int row) {
    if (syncing)
        return;
    if (const auto id = rowSound(row); id != none)
        browser.listen(id, true);
}
void SoundList::returnKeyPressed(int row) {
    if (const auto id = rowSound(row); id != none)
        browser.pin(id, false);
}
void SoundList::listBoxItemClicked(int row, const juce::MouseEvent& e) {
    const auto id = rowSound(row);
    if (id == none)
        return;
    if (e.mods.isPopupMenu()) {
        const auto at = e.getEventRelativeTo(this).position;
        showSoundMenu(browser, id, *this, {at.x, at.y, 1, 1});
        return;
    }
    const auto local = e.getEventRelativeTo(&list);
    const auto rowTop = static_cast<float>(list.getRowPosition(row, true).getY());
    if (starArea(list.getVisibleRowWidth()).contains(local.position.withY(local.position.y - rowTop))) {
        browser.star(id, !browser.starred(id));
        list.repaintRow(row);
        return;
    }
    if (row == list.getSelectedRow())
        browser.listen(id, true);
}
void SoundList::listBoxItemDoubleClicked(int row, const juce::MouseEvent&) {
    if (const auto id = rowSound(row); id != none)
        browser.pin(id, false);
}
juce::String SoundList::getTooltipForRow(int row) {
    const auto* s = browser.sound(rowSound(row));
    return s ? s->details() : juce::String{};
}
juce::String SoundList::getNameForRow(int row) {
    const auto id = rowSound(row);
    const auto* s = browser.sound(id);
    if (!s)
        return {};
    return s->caption() + ", " + familyNames[static_cast<Id>(family(*s))] + ", " + lengthText(*s) +
           (browser.starred(id) ? ", starred" : "");
}

bool SoundList::keyPressed(const juce::KeyPress& key) {
    if (key == juce::KeyPress::spaceKey && !key.getModifiers().isAnyModifierKeyDown()) {
        if (const auto id = rowSound(list.getSelectedRow()); id != none) {
            browser.listen(id, true);
            return true;
        }
    }
    if (key.getKeyCode() == 'F' && !key.getModifiers().isAnyModifierKeyDown()) {
        if (const auto id = rowSound(list.getSelectedRow()); id != none) {
            browser.star(id, !browser.starred(id));
            return true;
        }
    }
    return false;
}

void SoundList::mouseDown(const juce::MouseEvent&) { dragged = false; }
void SoundList::mouseDrag(const juce::MouseEvent& e) {
    if (dragged || !e.mods.isLeftButtonDown() || e.getDistanceFromDragStart() < 8)
        return;
    const auto start = e.getEventRelativeTo(&list).getMouseDownPosition();
    const auto id = rowSound(list.getRowContainingPosition(start.x, start.y));
    if (id == none)
        return;
    dragged = true;
    dragSound(browser, id, *this);
}
void SoundList::mouseMove(const juce::MouseEvent& e) {
    const auto at = e.getEventRelativeTo(&list).getPosition();
    const int row = list.getRowContainingPosition(at.x, at.y);
    if (row == hot)
        return;
    const int prior = hot;
    hot = row;
    list.repaintRow(prior);
    list.repaintRow(row);
    if (onHover)
        onHover(rowSound(row));
}
void SoundList::mouseExit(const juce::MouseEvent& e) {
    if (e.eventComponent != &list && !list.isParentOf(e.eventComponent))
        return;
    if (!list.getScreenBounds().contains(e.getScreenPosition())) {
        list.repaintRow(hot);
        hot = -1;
        if (onHover)
            onHover(none);
    }
}
} // namespace kd::ui
