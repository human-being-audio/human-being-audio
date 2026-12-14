// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Sheet.h"
#include "SoundMap.h"

namespace afterbar {
// Lists the audio a request would send, with the sound map of aligned recordings where there are any.
class AudioSheet final : public Card {
    SoundMap map;
    juce::TextEditor list;
    bool mapped = false;

  public:
    std::function<void(const Song&, juce::String)> suggest;
    AudioSheet(Sheet& frame, Services& services) : Card(frame), map(services) {
        place(map, "Sound map", 255, 332, 677, 266);
        map.suggest = [this](juce::String direction) {
            auto original = sheet.song();
            sheet.close();
            suggest(original, direction);
        };
        place(list, "Audio list", 255, 305, 677, 217);
        list.setMultiLine(true);
        list.setReadOnly(true);
        list.setFont(font(16));
        list.setIndents(16, 13);
    }
    void open(const Song& song, const juce::String& text, const Route& route) {
        mapped = map.prepare(song, route);
        list.setText(text, false);
        list.setCaretPosition(0);
        sheet.open(*this, song);
        sheet.setDescription(text);
    }
    bool tied() const override { return true; }
    void prepare(juce::TextButton& apply, juce::TextButton& cancel) override {
        map.setVisible(mapped);
        list.setBounds(255, mapped ? 174 : 305, 677, mapped ? 110 : 217);
        cancel.setVisible(false);
        apply.setButtonText("Done");
        apply.setBounds(782, mapped ? 653 : 569, 150, 42);
    }
    void accept() override { sheet.close(); }
    void collect() override {
        if (isVisible() && map.isVisible())
            map.collect();
    }
    void hidden() override { map.reset(); }
    void closed(bool) override { map.reset(); }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        if (mapped) {
            paintCard(g, {217, 66, 758, 663}, 13);
            label(g, "OPENAI    /    REQUEST AUDIO", {255, 87, 677, 25}, 14, accent, true);
            label(g, "What the model will hear", {254, 114, 678, 46}, 33, ink, true);
            label(g, "SOUND MAP    /    GENERATE", {255, 292, 280, 32}, 13, accent, true);
            label(g, "Aligned recordings only", {537, 292, 395, 32}, 14, muted, false, Justification::centredRight);
            label(g, "Choose Local only on a clip to exclude its print. No extra recording clears the A/B reference.",
                  {255, 601, 680, 32}, 14, muted);
            label(g, "Audio is sent only when you submit a request.", {255, 653, 500, 42}, 16, ink);
            return;
        }
        paintCard(g, {217, 180, 758, 460}, 13);
        label(g, "OPENAI    /    REQUEST AUDIO", {255, 203, 677, 26}, 14, accent, true);
        label(g, "What the model will hear", {254, 236, 678, 49}, 35, ink, true);
        label(g, "Use Local only to exclude a print. Clear extra recordings in the audio reference menu.",
              {255, 529, 678, 30}, 15, muted);
        label(g, "No audio leaves Afterbar until you submit a request.", {255, 570, 510, 40}, 16, ink);
    }
};
} // namespace afterbar
