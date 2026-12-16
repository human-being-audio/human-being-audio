// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Guide.h"
#include <algorithm>
#include <numeric>

namespace kd::ui {
namespace {
constexpr Id pageSize = 24;
}
Guide::Guide(Browser& b) : browser(b) {
    setComponentID("guide");
    setWantsKeyboardFocus(true);
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    dismiss.setup(
        *this, "dismiss", "Close  (Esc)",
        [](Canvas& g, Rect r, bool hot) {
            if (hot)
                panel(g, r, 8, soft);
            symbol(g, Shape::close, r.withSizeKeepingCentre(26, 26));
        },
        [this] { hide(); });
    auto button = [&](Action& a, Text id, Text title, std::function<void()> fn) {
        a.setup(
            *this, id, title,
            [title, &a](Canvas& g, Rect r, bool hot) {
                const bool on = a.getToggleState();
                panel(g, r, 8, on ? ink : hot ? soft : inset, line);
                text(g, title, r, 17, on ? black : ink, medium, Align::centred);
            },
            std::move(fn));
    };
    button(motion, "reduce", "Reduce motion", [this] {
        browser.options(!browser.session().reduceMotion, browser.session().highContrast);
        show(false);
    });
    button(contrast, "contrast", "High contrast", [this] {
        browser.options(browser.session().reduceMotion, !browser.session().highContrast);
        show(false);
    });
    button(product, "product", "About Kindred", [this] {
        hide();
        if (about)
            about();
    });
    button(rescan, "rescan", "Rescan", [this] {
        hide();
        browser.rescan();
    });
    button(load, "load", "Sound maps", [this] {
        hide();
        if (choose)
            choose();
    });
    button(kit, "studio", "Studio sounds", [this] {
        hide();
        browser.open(Browser::starter());
    });
    button(notes, "scanNotes", "Scan notes", [this] { page(0); });
    button(overview, "notesOverview", "Overview", [this] { page(none); });
    button(previous, "notesPrevious", "Previous", [this] {
        if (offset >= pageSize)
            page(offset - pageSize);
    });
    button(next, "notesNext", "Next", [this] { page(offset + pageSize); });
    button(copy, "notesCopy", "Copy all", [this] {
        if (!snapshot)
            return;
        juce::StringArray lines;
        for (const auto& lineText : snapshot->issues)
            lines.add(lineText);
        juce::SystemClipboard::copyTextToClipboard(lines.joinIntoString("\n"));
    });
    copy.setTooltip("Copy all scan notes, including file paths");
    report.setComponentID("report");
    report.setTitle("Library report and predicted sound types");
    report.setReadOnly(true);
    report.setMultiLine(true);
    report.setScrollbarsShown(true);
    report.setBorder({12, 14, 12, 14});
    report.setFont(font(17));
    report.setColour(juce::TextEditor::backgroundColourId, inset);
    report.setColour(juce::TextEditor::textColourId, ink);
    report.setColour(juce::TextEditor::outlineColourId, line);
    report.setColour(juce::TextEditor::focusedOutlineColourId, iris);
    addChildComponent(report);
}

Text Guide::details() const {
    const auto* lib = browser.library();
    Text s;
    if (lib) {
        s << (lib->mapName.isEmpty() ? lib->location.getFullPathName() : lib->mapName) << "\n"
          << Text(static_cast<juce::int64>(lib->sounds.size())) << " sounds    "
          << Text(static_cast<juce::int64>(lib->duplicates)) << " duplicates    "
          << Text(static_cast<juce::int64>(lib->failures)) << " unreadable    "
          << Text(static_cast<juce::int64>(lib->hits)) << " source records reused\n\n";
        if (const auto* item = browser.sound(browser.selected())) {
            s << "PINNED SOUND\n" << item->details() << "\n\n";
            std::array<Id, kRoles.size()> order{};
            std::iota(order.begin(), order.end(), 0);
            std::stable_sort(order.begin(), order.end(), [&](Id a, Id b) { return item->scores[a] > item->scores[b]; });
            for (Id i = 0; i < 3; ++i) {
                const auto k = order[i];
                s << Text(kRoles[k].data()) << "     " << Text(100.f * item->scores[k], 1) << "% in library     "
                  << Text(100.f * lib->audio[browser.selected()].category[k], 1) << "% alone\n";
            }
            s << "\nScores are model estimates. A question mark flags a top score below 60%. "
                 "Only reciprocal matches can adjust the file prediction.\n\n";
        }
        if (!lib->issues.empty())
            s << "Open Scan notes for duplicate paths and unreadable files.\n\n";
    }
    s << "Audio is analysed on this device. The model uses the first second from the onset at 48 kHz. "
         "Longer files preview up to 30 seconds. Waveforms trim quiet edges for display only. The cache stores "
         "descriptors and waveform peaks. "
         "The original files stay untouched.";
    return s;
}

// Laying out thousands of duplicate paths in one TextEditor stalls the
// message thread. Keep the full list accessible and typeset only one page.
void Guide::page(Id first) {
    const Id count = snapshot ? snapshot->issues.size() : 0;
    const bool reviewing = first < count;
    notes.setVisible(info && !reviewing && count > 0);
    for (auto* button : {&overview, &previous, &next, &copy})
        button->setVisible(reviewing);
    setTitle(reviewing ? "Scan notes" : info ? "Library and sound details" : "Listening in Kindred");
    if (info) {
        Text body;
        if (reviewing) {
            offset = first;
            const auto end = std::min(count, first + pageSize);
            previous.setEnabled(first > 0);
            next.setEnabled(end < count);
            body << static_cast<juce::int64>(first + 1) << " – " << static_cast<juce::int64>(end) << " of "
                 << static_cast<juce::int64>(count) << "\n\n";
            for (Id i = first; i < end; ++i)
                body << snapshot->issues[i] << "\n\n";
        }
        report.setText(reviewing ? body : summary, false);
        report.setCaretPosition(0);
        if (isShowing())
            report.grabKeyboardFocus();
    }
    repaint();
}
void Guide::show(bool detailsMode) {
    info = detailsMode;
    snapshot = info ? browser.snapshot() : nullptr;
    summary = info ? details() : Text{};
    report.setVisible(info);
    page(none);
    load.setVisible(info);
    rescan.setVisible(info);
    rescan.setEnabled(browser.library() != nullptr);
    kit.setVisible(info && Browser::starter().isDirectory());
    motion.setVisible(!info);
    contrast.setVisible(!info);
    product.setVisible(!info);
    motion.setToggleState(browser.session().reduceMotion, juce::dontSendNotification);
    contrast.setToggleState(browser.session().highContrast, juce::dontSendNotification);
    setVisible(true);
    toFront(false);
    if (isShowing() && !hasKeyboardFocus(true))
        grabKeyboardFocus();
    repaint();
}
void Guide::hide() {
    snapshot.reset();
    setVisible(false);
    if (onDismiss)
        onDismiss();
}
juce::Rectangle<int> Guide::sheet() const { return getLocalBounds().withSizeKeepingCentre(736, 652); }
void Guide::resized() {
    auto r = sheet();
    dismiss.setBounds(r.getRight() - 67, r.getY() + 20, 45, 45);
    report.setBounds(r.reduced(35, 94));
    notes.setBounds(r.getRight() - 230, r.getY() + 24, 140, 40);
    overview.setBounds(r.getX() + 218, r.getY() + 24, 110, 40);
    previous.setBounds(r.getX() + 338, r.getY() + 24, 104, 40);
    next.setBounds(r.getX() + 452, r.getY() + 24, 80, 40);
    copy.setBounds(r.getX() + 542, r.getY() + 24, 104, 40);
    int x = r.getX() + 36, y = r.getBottom() - 72;
    for (auto* a : {&load, &motion})
        a->setBounds(x, y, 208, 44);
    for (auto* a : {&contrast, &rescan})
        a->setBounds(x + 224, y, 205, 44);
    for (auto* a : {&product, &kit})
        a->setBounds(x + 445, y, 218, 44);
}
void Guide::mouseDown(const juce::MouseEvent& e) {
    if (!sheet().contains(e.getPosition()))
        hide();
}
bool Guide::keyPressed(const juce::KeyPress& k) {
    if (k != juce::KeyPress::escapeKey)
        return false;
    hide();
    return true;
}
void Guide::paint(Canvas& g) {
    g.fillAll(black.withAlpha(.72f));
    auto r = sheet().toFloat();
    panel(g, r, 21, header, line, 1.5f);
    const auto x = r.getX() + 36, y = r.getY();
    text(g, getTitle(), {x, y + 19, 555, 50}, 30, ink, bold, Align::centredLeft, -.024f);
    if (info)
        return;
    float pos = y + 90;
    auto row = [&](Text key, Text action) {
        text(g, key, {x, pos, 188, 36}, 16, muted, medium);
        text(g, action, {x + 195, pos, 482, 36}, 16.5f, ink);
        pos += 36.f;
    };
    if (browser.session().kit.open) {
        row("New kit", "Change every unlocked pad that has alternatives.");
        row("Swap  /  Lock", "Replace one sound or keep it through new kits.");
        row("Nearby  /  Use pin", "Find a similar sound, then assign your new pin.");
        row("Play beat", "Audition a 96 BPM groove. Esc stops all playback.");
        row("Sample", "Trim with A and B. Drag between L1 and L2 to move.");
        row("Stretch  /  Repitch", "Set pitch and length separately or link them.");
        row("Envelope", "Shift-drag for precision. In Multi, bend a diamond.");
        row("Gate  /  Loop", "Hold a pad or MIDI key. Let go for the release.");
        row("MIDI to Kit", "36 kick, 38 snare, 39 clap, 42 / 46 hats, 43 tom.");
        row("Undo  /  Redo", "Step through up to 128 kit changes and edits.");
        rule(g, x, pos + 4, 664);
        text(g, "New kit uses the entire open folder. Missing roles stay empty.", {x, pos + 13, 666, 31}, 16, muted);
        text(g, "Hear edits previews drags. With the beat on, your edits play in time.", {x, pos + 44, 666, 31}, 16,
             muted);
        if (browser.standalone())
            text(g, "Space plays the beat. N draws a kit. S swaps the selected hit.", {x, pos + 75, 666, 31}, 16,
                 muted);
        return;
    }
    row("Click a dot", "Pin a sound. Drag across dots for a quick listen.");
    if (browser.standalone()) {
        row("Space  /  1 to 8", "Replay your pin or audition a nearby sound.");
        row("M", "Switch between the full map and nearby sounds.");
        row("L  /  Shift + L", "Cycle match modes forward or back.");
    } else {
        row("Waveform", "Replay your pin or click a nearby sound to listen.");
        row("Map  /  Nearby", "Switch between the full map and nearby sounds.");
        row("Match modes", "Choose how the eight nearby sounds match.");
    }
    row("Trackpad  /  Mouse", "Pinch or scroll to zoom. Drag empty space to pan.");
    row("Arrows  /  Enter", "Move through sounds, then pin your choice.");
    row("[  and  ]", "Step back or forward through your pins.");
    row(juce::SystemStats::getOperatingSystemType() & juce::SystemStats::MacOSX ? "/  or  Cmd + F" : "/  or  Ctrl + F",
        "Search by file, type or folder. Esc clears search.");
    if (browser.session().kitMidi)
        row("MIDI to Kit", "Switch MIDI to Map to play the pin and matches.");
    else
        row("MIDI 36 to 44", "Play the reference, followed by eight neighbors.");
    row("Esc", "Stop playback or close a panel.");
    rule(g, x, pos + 4, 664);
    text(g, "Match the attack (0 to 30 ms), body (30 to 160 ms) or tail (160 ms to 1 s).", {x, pos + 13, 666, 31}, 16,
         muted);
    text(g, "Instrument follows tone across notes. Variety favors distinct takes.", {x, pos + 44, 666, 31}, 16, muted);
    text(g, "Open the sound count for predictions, scan notes and folder controls.", {x, pos + 75, 666, 31}, 16, muted);
}
} // namespace kd::ui
