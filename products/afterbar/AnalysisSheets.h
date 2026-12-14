// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Sheet.h"

namespace afterbar {
// Asks before one paid analysis of the selected recording.
class IdentifySheet final : public Card {
    juce::String note;

  public:
    std::function<void()> analyse;
    using Card::Card;
    void open(const Song& s, const juce::String& estimate) {
        note = "Estimated " + estimate + " USD. The model can miss instruments or confuse similar sounds.";
        sheet.open(*this, s);
    }
    void prepare(juce::TextButton& apply, juce::TextButton&) override { apply.setButtonText("Analyse audio"); }
    void accept() override {
        sheet.close();
        analyse();
    }
    void paint(juce::Graphics& g) override {
        paintPrompt(g, "Identify parts",
                    "Send the selected recording and measured pitch cues to OpenAI for one paid analysis. Review the "
                    "proposed instruments before changing your session.");
        g.setColour(accent);
        wave(g, *sheet.song().lane().selected(), {334, 362, 524, 98});
        paintFootnote(g, note, muted);
    }
};

// The analysis's answer: one recording ready to transcribe, or the parts it heard in a mix.
class ReviewSheet final : public Card {
    using String = juce::String;
    String description, note;
    bool solo() const { return sheet.song().mode == Mode::transcribe; }

  public:
    std::function<void(Song)> use;
    using Card::Card;
    void open(Song result, const String& estimate, bool replace) {
        note = "Analysis   ~" + estimate + " USD. Transcription is a separate paid request in the editor.";
        if (replace)
            note = "Replaces this arrangement. Undo restores it. " + note;
        sheet.open(*this, std::move(result));
    }
    void prepare(juce::TextButton& apply, juce::TextButton& cancel) override {
        description =
            solo() ? "Keep the recording in A. Transcribe it into a MIDI take on the same part."
                   : "Keep the original mix muted in A. Edit or mute parts, then choose Split mix to transcribe.";
        apply.setBounds(solo() ? 762 : 835, solo() ? 550 : 664, 159, 41);
        cancel.setBounds(solo() ? 650 : 696, solo() ? 550 : 664, solo() ? 100 : 127, 41);
        apply.setButtonText(solo() ? "Use this part" : "Use layout");
    }
    void accept() override {
        auto s = sheet.song();
        sheet.close();
        use(std::move(s));
    }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        const auto& layout = sheet.song();
        if (solo()) {
            auto& part = layout.lane();
            auto voice = part.voice == Voice::drums ? "Drums" : part.voice == Voice::mono ? "Mono" : "Polyphonic";
            paintCard(g, {239, 198, 714, 424}, 12, .16f);
            label(g, "AUDIO ANALYSIS    /    ONE PART", {271, 223, 485, 23}, 14, accent, true);
            label(g, voice, {768, 223, 153, 23}, 15, ink, true, Justification::centredRight);
            label(g, String::fromUTF8(part.name.c_str()), {270, 252, 651, 50}, 34, ink, true);
            g.setColour(muted);
            g.setFont(font(16));
            g.drawFittedText(String::fromUTF8(part.character.c_str()), 271, 308, 650, 56, Justification::topLeft, 3,
                             .94f);
            g.setColour(paper);
            g.fillRoundedRectangle(271, 371, 650, 89, 5);
            g.setColour(accent);
            wave(g, *part.a, {285, 383, 622, 65});
            label(g, description, {271, 471, 650, 38}, 16, ink);
            g.setColour(muted);
            g.setFont(font(14));
            g.drawFittedText(note, 271, 526, 358, 78, Justification::centredLeft, 4, .96f);
            return;
        }
        paintCard(g, {166, 88, 860, 646}, 12, .16f);
        label(g, "ASTRA    /    AUDIO ANALYSIS", {201, 117, 640, 22}, 14, accent, true);
        int parts = layout.count() - 1;
        label(g, String(parts) + (parts == 1 ? " suggested part" : " suggested parts"), {200, 148, 790, 50}, 34, ink,
              true);
        label(g, description, {201, 205, 790, 34}, 17, muted);
        bool detailed = parts <= 6;
        int rows = parts > 8 ? (parts + 1) / 2 : parts;
        int height = std::min(detailed ? 80 : 46, 372 / std::max(1, rows));
        for (int i = 0; i < parts; ++i) {
            auto& lane = layout.lanes[i + 1];
            int x = 201 + i / rows * 402, y = 252 + (i % rows) * height;
            int width = parts > 8 ? 383 : 792;
            g.setColour(line);
            g.fillRect(x, y, width, 1);
            auto voicing = lane.voice == Voice::mono ? "Mono" : lane.voice == Voice::drums ? "Drums" : "Polyphonic";
            label(g, String(i + 1).paddedLeft('0', 2), {x, y + 5, 32, 32}, 14, quiet, true);
            label(g, String::fromUTF8(lane.name.c_str()), {x + 39, y + 5, width - 161, 32}, 19, hues[i + 1], true);
            label(g, voicing, {x + width - 118, y + 5, 118, 32}, 15, muted, true, Justification::centredRight);
            if (detailed) {
                g.setColour(ink);
                g.setFont(font(15));
                g.drawFittedText(String::fromUTF8(lane.character.c_str()), x + 39, y + 31, width - 39, height - 35,
                                 Justification::centredLeft, 2, .92f);
            }
        }
        g.setColour(muted);
        g.setFont(font(15));
        g.drawFittedText(note, 201, 659, 465, 53, Justification::centredLeft, 3, .96f);
    }
};
} // namespace afterbar
