// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "BarPicker.h"
#include "Sheet.h"

namespace afterbar {
// Builds a new take bar by bar from the takes of one performance.
class PickerSheet final : public Card {
    BarPicker picker;

  public:
    std::function<void(const Song&, Clip)> save;
    PickerSheet(Sheet& frame, Processor& processor) : Card(frame), picker(processor) {
        place(picker, "Bar picker", 147, 82, 898, 587);
        picker.canSave = [this](bool ok) { sheet.apply.setEnabled(ok); };
    }
    void open(const Song& s, bool prints) {
        sheet.open(*this, s);
        picker.prepare(sheet.song(), prints);
    }
    bool tied() const override { return true; }
    void prepare(juce::TextButton& apply, juce::TextButton& cancel) override {
        apply.setButtonText("Save take");
        apply.setBounds(867, 681, 162, 42);
        cancel.setBounds(742, 681, 116, 42);
    }
    void accept() override {
        auto picked = picker.result();
        auto original = sheet.song();
        sheet.close();
        save(original, std::move(picked));
    }
    void collect() override {
        if (isVisible())
            picker.tick();
    }
    void closed(bool shown) override {
        if (shown)
            picker.reset();
    }
    void paint(juce::Graphics& g) override {
        paintCard(g, {122, 61, 948, 690}, 14);
        label(g, "The notes keep their timing, length, velocity and bends.", {162, 681, 570, 42}, 15, muted);
    }
};
} // namespace afterbar
