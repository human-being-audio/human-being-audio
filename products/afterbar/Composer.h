// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Compose.h"
#include "Lineage.h"
#include "Zone.h"

namespace afterbar {
// What to write next and what it costs: the local arp, the modes, the outputs, the request and the brief.
class Composer final : public Zone {
  public:
    juce::ComboBox division, reference;
    juce::TextButton patterns[3], idea, pick, modes[7], focusOnly, ensemble, review, requestAudio, again, generate;
    juce::TextEditor bars, brief;

    static juce::String mode(int i) {
        return juce::StringArray{"Continue", "Bridge", "New part", "Transcribe", "Replace", "Split mix", "Vary"}[i];
    }
    Composer(const Song& song, const Route& route, const bool& everyPart, const std::optional<Song>& recoveredTake,
             const juce::String& paid, const double& cost)
        : view(song), plan(route), allParts(everyPart), recovered(recoveredTake), receipt(paid), estimate(cost) {
        menu(division, "Arp rate", {"1/16", "1/8", "1/8 triplet", "1/32"})
            .setTooltip("Note spacing for the next local pattern. A quarter note is 960 ticks.");
        for (int i = 0; i < 3; ++i) {
            button(patterns[i], juce::StringArray{"Up", "Down", "Bounce"}[i]);
            patterns[i].setColour(juce::TextButton::textColourOffId, hues[4]);
            patterns[i].setTooltip("Create a new MIDI take locally with the selected chord notes. No API call.");
        }
        button(idea, "Use idea");
        button(pick, "Pick bars").setColour(juce::TextButton::buttonColourId, accent.withAlpha(.17f));
        pick.setColour(juce::TextButton::textColourOffId, accent);
        for (int i = 0; i < int(std::size(modes)); ++i)
            button(modes[i], mode(i)).setToggleable(true);
        modes[int(Mode::vary)].setTooltip(
            "Generate three versions of a MIDI phrase. Keep timing, dynamics and bends, then pick the best bars.");
        button(focusOnly, "Focus")
            .setTooltip("Generate a new take on the highlighted row, with the other audible parts as context.");
        button(ensemble, "All parts")
            .setTooltip("One request for all eligible unmuted parts, including other pages. Solo to target a group.");
        menu(reference, "Audio reference", {"No extra recording"})
            .setTooltip("Include another recording with this request, or select No extra recording to clear it.");
        field(bars, "Output bars", "bars", 2, "0123456789");
        button(review, "Review")
            .setTooltip("Allow a second paid call with the same inputs only if no usable take survives local checks.");
        review.setClickingTogglesState(true);
        field(brief, "Brief", "Describe the groove, harmony or change you want to hear...", 500, {}, 38)
            .setMultiLine(true, true);
        brief.setFont(font(14));
        brief.setIndents(9, 4);
        brief.setSelectAllWhenFocused(false);
        button(requestAudio, "Request audio").setColour(juce::TextButton::textColourOffId, accent);
        button(again, "Regenerate");
        button(generate, "Generate").setColour(juce::TextButton::buttonColourId, accent);
        generate.setColour(juce::TextButton::textColourOffId, ground);
    }
    // What the next request sends and writes, fitted to width.
    juce::String requestLine(float width = 1.e6f) const {
        if (!plan.issue.empty())
            return plan.issue;
        auto& lane = view.lane();
        const auto type = font(14, true);
        auto room = [&](const juce::String& rest) {
            return width - juce::GlyphArrangement::getStringWidth(type, rest);
        };
        if (view.mode == Mode::continuation) {
            const juce::String length = "   " + juce::String(plan.bars) + (plan.bars == 1 ? " bar" : " bars");
            if (allParts) {
                juce::StringArray parts;
                for (int i : plan.targets)
                    parts.add(juce::String(view.lanes[i].name) + " " + slotName(plan.from[i]));
                return listText(parts, type, room(length + " each")) + length + " each";
            }
            juce::StringArray steps;
            for (int slot : lane.chain(plan.from[view.focus]))
                steps.add(slotName(slot));
            steps.add("new take");
            const juce::String name = juce::String(lane.name) + "   ";
            return name + chainText(steps, type, room(name + length)) + length;
        }
        juce::StringArray names;
        for (int i : plan.targets)
            names.add(view.lanes[i].name);
        auto tracks = names.size() > 5 ? juce::String(names.size()) + " audible parts across all pages"
                                       : names.joinIntoString(" + ");
        if (view.mode == Mode::extract)
            return "Experimental    /    " + juce::String(view.lanes[plan.mixLane].name) + " " +
                   slotName(plan.from[plan.mixLane]) + " only    >    " + tracks +
                   "    /    Solo to isolate outputs. Verify by ear.";
        if (view.mode == Mode::vary && singleKey(*lane.selected()))
            return juce::String(lane.name) + " " + slotName(lane.pick) +
                   "    /    One key    >    Three lines from your rhythm. Timing, velocity and bends locked.";
        if (view.mode == Mode::vary)
            return juce::String(lane.name) + " " + slotName(lane.pick) +
                   "    >    Close    /    Lift    /    Twist       Timing, velocity and bends locked.";
        if (allParts)
            return mode(int(view.mode)) + "    /    " + tracks + "    /    " + juce::String(plan.bars) +
                   (plan.bars == 1 ? " bar per part" : " bars per part");
        auto origin = slotName(plan.from[view.focus]);
        juce::String name(lane.name);
        juce::String dest = name + " " + slotName(int(lane.takes.size()) + 2);
        switch (view.mode) {
        case Mode::bridge:
            return name + " " + origin + "    >    " + dest + "    >    B landing";
        case Mode::transcribe:
            return name + " " + origin + " audio    >    " + dest + "    /    Check timing and pitch by ear.";
        case Mode::replace:
            return "Rework " + name + " " + origin + "    >    " + dest + "    /    Original kept.";
        case Mode::part: {
            juce::StringArray sources;
            for (int i = 0; i < view.count(); ++i)
                if (view.lanes[i].at(plan.from[i]))
                    sources.add(juce::String(view.lanes[i].name) + " " + slotName(plan.from[i]));
            return (sources.isEmpty() ? juce::String("Your brief") : sources.joinIntoString(" + ")) + "    >    " +
                   dest + (lane.a ? juce::String{} : "    /    Also fills source A.");
        }
        default:
            return {};
        }
    }
    // Where the request's progress shows in place of the brief while it runs.
    static juce::Rectangle<int> activityArea() { return {22, 116, 904, 48}; }

  private:
    void layout() override {
        // The modes and the arp patterns are each one size, a fixed gap apart.
        auto lineUp = [](auto& buttons, juce::Rectangle<int> area, int width, int gap) {
            juce::Grid row;
            row.templateRows.add(juce::Grid::TrackInfo(juce::Grid::Px(area.getHeight())));
            row.columnGap = juce::Grid::Px(gap);
            for (auto& b : buttons) {
                row.templateColumns.add(juce::Grid::TrackInfo(juce::Grid::Px(width)));
                row.items.add(juce::GridItem(b));
            }
            row.performLayout(area);
        };
        place(division, {685, 5, 108, 28});
        lineUp(patterns, at({799, 5, 3 * 88 - 5, 28}), 83, 5);
        place(idea, {1068, 6, 102, 24});
        lineUp(modes, at({22, 46, 7 * 83 - 3, 30}), 80, 3);
        for (auto [c, x, w] : {std::tuple<juce::Component*, int, int>{&focusOnly, 608, 63},
                               {&ensemble, 674, 81},
                               {&pick, 609, 145},
                               {&bars, 765, 42},
                               {&review, 850, 110},
                               {&again, 972, 198}})
            place(*c, {x, 47, w, 28});
        place(reference, {941, 84, 229, 28});
        place(generate, {942, 116, 228, 48});
        place(brief, {22, 121, 904, 38});
        place(requestAudio, {22, 166, 164, 28});
    }
    void draw(juce::Graphics& g) override {
        auto& lane = view.lane();
        auto c = lane.selected();
        const Take* take = lane.pick >= 2 ? &lane.takes[lane.pick - 2] : nullptr;
        auto hue = hues[view.focus];
        bool hasIdea = take && !take->idea.empty();
        juce::String hint;
        switch (view.mode) {
        case Mode::continuation:
            if (recovered)
                hint = "Recover take opens the paid result in its original project.";
            break;
        case Mode::bridge:
            hint = "Supply A and B. Play context auditions the source, the missing bars and the landing.";
            break;
        case Mode::part:
            hint =
                "Describe a new section or add a line over the selected clips. Mute any parts you want to leave out.";
            break;
        case Mode::vary:
            hint = "Try tapping one key over a chord track. Vary uses your rhythm and the harmony you supply.";
            break;
        case Mode::replace:
            hint = "Replace writes alternatives against the selected clips. Choose a single lane to keep the others "
                   "intact.";
            break;
        case Mode::transcribe:
            hint = "Convert a single recording per lane to notes. Choose Split mix for a band in one recording.";
            break;
        case Mode::extract:
            hint = "Experimental. Estimate several MIDI parts from one mix. Solo the parts you want and check them by "
                   "ear.";
            break;
        }
        if (c && singleKey(*c) && !hasIdea && view.mode != Mode::vary)
            hint = "One key is enough. Choose Vary to turn this rhythm into three lines over the other parts.";
        if (lane.arpSource >= 0 && !hasIdea)
            hint = patterns[0].isEnabled()
                       ? "Build an arp locally from " + juce::String(view.lanes[lane.arpSource].name) + " " +
                             slotName(view.lanes[lane.arpSource].pick) + " or generate below."
                       : "Select pitched MIDI on " + juce::String(view.lanes[lane.arpSource].name) +
                             " for local patterns.";
        if (hasIdea || hint.isNotEmpty())
            label(g, hasIdea ? "NEXT IDEA" : "WORKFLOW", {22, 0, 94, 37}, 12, quiet, true);
        label(g, hasIdea ? juce::String(take->idea) : hint, {117, 0, lane.arpSource >= 0 ? 563 : 940, 37}, 15,
              hasIdea ? ink : muted);
        if (view.mode == Mode::extract)
            label(g, "Audible outputs", {608, 46, 147, 30}, 14, hue, true, juce::Justification::centred);
        label(g, "bars", {812, 46, 39, 30}, 14, muted);
        g.setColour((plan.issue.empty() ? hue : hues[0]).withAlpha(.065f));
        g.fillRoundedRectangle(22, 84, 1148, 28, 4);
        label(g, plan.issue.empty() ? "REQUEST" : "NEEDS INPUT", {33, 84, 97, 28}, 11,
              plan.issue.empty() ? hue : hues[0], true);
        const juce::Rectangle<int> request{132, 84, reference.isVisible() ? 800 : 1025, 28};
        label(g, requestLine(float(request.getWidth())), request, 14, plan.issue.empty() ? ink : hues[0], true);
        label(g,
              juce::String(requestAudio.isVisible() ? "OpenAI   /   "
                                                    : "Generation sends context to OpenAI GPT-6.3 Astra. ") +
                  (review.getToggleState() ? "Up to two paid calls." : "One paid call."),
              requestAudio.isVisible() ? juce::Rectangle<int>{197, 162, 313, 36}
                                       : juce::Rectangle<int>{22, 162, 510, 36},
              13, muted);
        label(g, receipt, {515, 162, 439, 36}, 13, ink, false, juce::Justification::centredRight);
        label(g, plan.issue.empty() ? "Est. " + dollars(estimate) + " USD" : juce::String("No request"),
              {952, 162, 218, 36}, 14, accent, true, juce::Justification::centredRight);
    }
    const Song& view;
    const Route& plan;
    const bool& allParts;
    const std::optional<Song>& recovered;
    const juce::String& receipt;
    const double& estimate;
};
} // namespace afterbar
