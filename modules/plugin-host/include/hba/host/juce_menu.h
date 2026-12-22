// SPDX-License-Identifier: GPL-3.0-or-later
// A JUCE menu drawn as the kit's (hba/ui/menu.h). A desktop plug-in opens its longest menus this way: each is a window
// of its own, so it can reach past a small editor, and JUCE plays it from the keyboard, which Visage's has no keys for.
// It draws names, breaks, submenus, chosen and greyed options; an icon, a shortcut or a section header it does not.
#pragma once

#include <hba/ui/menu_look.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <iterator>
#include <memory>
#include <utility>

namespace hba::host {

class JuceMenuLook final : public juce::LookAndFeel_V4 {
  public:
    explicit JuceMenuLook(const hba::ui::MenuLook& look)
        : look_(look), font_(juce::FontOptions(juce::Typeface::createSystemTypefaceFor(
                                                   hba::ui::fonts::Inter_Regular_ttf.data,
                                                   static_cast<std::size_t>(hba::ui::fonts::Inter_Regular_ttf.size)))
                                 .withPointHeight(kMenu.font)) {
        // JUCE makes the menu's window see-through, for its round corners, only where this is.
        setColour(juce::PopupMenu::backgroundColourId, juce::Colours::transparentBlack);
    }

    juce::Font getPopupMenuFont() override { return font_; }
    int getPopupMenuBorderSizeWithOptions(const juce::PopupMenu::Options&) override {
        return static_cast<int>(kMenu.kInset);
    }

    void getIdealPopupMenuItemSizeWithOptions(const juce::String& text, bool isSeparator, int, int& width, int& height,
                                              const juce::PopupMenu::Options&) override {
        const float name = isSeparator ? 0.0f : juce::GlyphArrangement::getStringWidth(font_, text);
        width =
            static_cast<int>(std::ceil(std::max(kMenu.minWidth - 2.0f * kMenu.kInset, name + 2.0f * kMenu.padding)));
        height = static_cast<int>(kMenu.row);
    }

    void drawPopupMenuBackgroundWithOptions(juce::Graphics& g, int width, int height,
                                            const juce::PopupMenu::Options&) override {
        const auto area = juce::Rectangle<int>(width, height).toFloat();
        const float corner = corners();
        g.setColour(juce::Colour(look_.ground));
        g.fillRoundedRectangle(area, corner);
        g.setColour(juce::Colour(look_.border()));
        g.drawRoundedRectangle(area.reduced(0.5f), std::max(0.0f, corner - 0.5f), 1.0f);
    }

    void drawPopupMenuItemWithOptions(juce::Graphics& g, const juce::Rectangle<int>& row, bool isHighlighted,
                                      const juce::PopupMenu::Item& item, const juce::PopupMenu::Options&) override {
        const auto area = row.toFloat();
        const float left = area.getX() + kMenu.nameLeft(), right = area.getRight() - kMenu.nameLeft();
        const float middle = area.getCentreY();
        if (item.isSeparator) {
            g.setColour(juce::Colour(look_.rule()));
            g.fillRect(left, middle, right - left, 1.0f);
            return;
        }
        const bool lit = isHighlighted && item.isEnabled;
        if (lit) {
            g.setColour(juce::Colour(look_.accent));
            g.fillRoundedRectangle(area.reduced(kMenu.kInset, 0.0f), kRowCorner);
        }
        if (item.isTicked) {
            g.setColour(juce::Colour(lit ? look_.onAccent : look_.accent));
            drawMark(g, {area.getX() + kMenu.markCentre(), middle}, item.subMenu != nullptr);
        }
        g.setColour(juce::Colour(lit ? look_.onAccent : item.isEnabled ? look_.name() : look_.disabledName()));
        const float nameRight = item.subMenu != nullptr ? right - kArrow : area.getRight() - kMenu.kInset;
        drawName(g, item.text, area.withLeft(left).withRight(nameRight));
        if (item.subMenu != nullptr) {
            juce::Path arrow;
            arrow.addTriangle(right - kArrow, middle - kArrow, right, middle, right - kArrow, middle + kArrow);
            g.fillPath(arrow);
        }
    }

    // Where a menu taller than the screen goes on: its rows fade out under an arrow.
    void drawPopupMenuUpDownArrowWithOptions(juce::Graphics& g, int width, int height, bool isScrollUpArrow,
                                             const juce::PopupMenu::Options&) override {
        const auto zone = juce::Rectangle<int>(width, height).toFloat();
        const auto ground = juce::Colour(look_.ground);
        const float outer = isScrollUpArrow ? 0.0f : zone.getBottom(), inner = zone.getBottom() - outer;
        // Inside the border, and round the menu's own corners at this end of it.
        juce::Path fade;
        const auto inside = zone.reduced(1.0f, 0.0f)
                                .withTrimmedTop(isScrollUpArrow ? 1.0f : 0.0f)
                                .withTrimmedBottom(isScrollUpArrow ? 0.0f : 1.0f);
        const float corner = std::max(0.0f, corners() - 1.0f);
        fade.addRoundedRectangle(inside.getX(), inside.getY(), inside.getWidth(), inside.getHeight(), corner, corner,
                                 isScrollUpArrow, isScrollUpArrow, !isScrollUpArrow, !isScrollUpArrow);
        g.setGradientFill(
            juce::ColourGradient(ground, 0.0f, zone.getCentreY(), ground.withAlpha(0.0f), 0.0f, inner, false));
        g.fillPath(fade);

        const float x = zone.getCentreX(), y = zone.getCentreY(), tip = isScrollUpArrow ? -2.0f : 2.0f;
        juce::Path arrow;
        arrow.addTriangle(x - 4.0f, y - tip, x + 4.0f, y - tip, x, y + tip);
        g.setColour(juce::Colour(look_.name()));
        g.fillPath(arrow);
    }

    // Asked for only on Windows, where JUCE would lay a square shadow round the menu's round corners. macOS shadows the
    // shape itself.
    std::unique_ptr<juce::DropShadower> createDropShadowerForComponent(juce::Component&) override { return nullptr; }

  private:
    static constexpr const hba::ui::MenuMeasures& kMenu = hba::ui::kPointerMenu;
    // Visage's own (visage::PopupList::draw): the panel's corners, a highlight's, and a submenu's arrow, as wide as
    // this and twice as tall.
    static constexpr float kPanelCorner = 8.0f, kRowCorner = 4.0f, kArrow = 3.0f;

    // Square where the desktop cannot show a see-through window (Linux without a compositor).
    static float corners() { return juce::Desktop::canUseSemiTransparentWindows() ? kPanelCorner : 0.0f; }

    // Filled as outlines, as Visage draws them: macOS thickens light text on dark. A player's preset name with a
    // character Inter has not (an emoji) is JUCE's to draw, which has the system's fonts and their colours.
    void drawName(juce::Graphics& g, const juce::String& name, const juce::Rectangle<float>& area) const {
        juce::GlyphArrangement glyphs;
        glyphs.addFittedText(font_, name, area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                             juce::Justification::centredLeft, 1);
        const auto inter = font_.getTypefacePtr();
        for (const auto character : name)
            if (!inter->getNominalGlyphForCodepoint(character)) {
                glyphs.draw(g);
                return;
            }
        juce::Path outlines;
        glyphs.createPath(outlines);
        g.fillPath(outlines);
    }

    static void drawMark(juce::Graphics& g, juce::Point<float> at, bool dot) {
        using Mark = hba::ui::MenuMark;
        if (dot) {
            g.fillEllipse(juce::Rectangle<float>(2.0f * Mark::kDotRadius, 2.0f * Mark::kDotRadius).withCentre(at));
            return;
        }
        juce::Path tick;
        tick.startNewSubPath(at.x + Mark::kTick[0].x, at.y + Mark::kTick[0].y);
        for (std::size_t p = 1; p < std::size(Mark::kTick); ++p)
            tick.lineTo(at.x + Mark::kTick[p].x, at.y + Mark::kTick[p].y);
        g.strokePath(tick, juce::PathStrokeType(Mark::kTickThickness, juce::PathStrokeType::mitered,
                                                juce::PathStrokeType::rounded));
    }

    const hba::ui::MenuLook look_;
    const juce::Font font_;
};

// Opens `menu` in a window of its own; `onSelection` is given the id picked, or 0. The look lives in the callback,
// which JUCE frees after the menu's window: the menu may outlast the editor that opened it by a moment.
inline void showJuceMenu(juce::PopupMenu& menu, const hba::ui::MenuLook& look, const juce::PopupMenu::Options& options,
                         std::function<void(int)> onSelection) {
    const auto drawnIn = std::make_shared<JuceMenuLook>(look);
    menu.setLookAndFeel(drawnIn.get());
    menu.showMenuAsync(options, [drawnIn, picked = std::move(onSelection)](int id) { picked(id); });
    menu.setLookAndFeel(nullptr);
}

} // namespace hba::host
