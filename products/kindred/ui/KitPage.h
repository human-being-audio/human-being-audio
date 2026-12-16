// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "PadEdit.h"
namespace kd::ui {
class KitPage final : public juce::Component {
  public:
    KitPage(Browser&, Sampler&);
    ~KitPage() override;
    void refresh();
    void poll();
    void paint(Canvas&) override;
    void resized() override;
    void toggleBeat();
    void stepHistory(bool forward);
    void swapSelected();
    void newKit();
    void cancelPreview() { previewPad = none; }
    void focusPad();
    void expand(int modeIndex);
    int expanded() const { return editMode; }
    std::function<void(int)> onExpand;
    void visibilityChanged() override;
    void enablementChanged() override;

  private:
    struct Cell {
        Action hit, lock, swap, edit;
        Digest fingerprint{};
        juce::Image spectrum;
        bool down{};
        float position = -1;
        float selection{}, flash{};
    };
    Browser& browser;
    Sampler& sampler;
    PadEdit editor;
    int editMode = 0;
    std::array<Action, AmpShape::capacity> points;
    Action editCurve, hearEdits;
    std::array<Cell, kPads> cells;
    Id selected{}, previewPad = none;
    Digest previewSound{};
    double lastPoll{};
    bool editing() const { return editor.editing() || std::ranges::any_of(knobs, &Parameter::dragging); }
    void previewAfterSwap(Id index);
    int step = -1;
    bool playing{};
    Action roll, undo, redo, preview, assign, nearby, swapCurrent;
    Segments mode, bus, balance;
    std::array<Parameter, 10> knobs;
    Text trimLabel(Id) const;
    void drawPad(Canvas&, Rect, Id, bool);
    void refreshShape();
    void drawSteps(Canvas&);
    void release();
};
} // namespace kd::ui
