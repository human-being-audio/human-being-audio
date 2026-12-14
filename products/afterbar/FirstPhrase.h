// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Recording.h"

namespace afterbar {

inline void masthead(juce::Graphics& g) {
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i) {
            bool on = i + j == 3;
            g.setColour(on ? ink : quiet.withAlpha(.7f));
            g.fillEllipse(22.f + i * 6, 15.f + j * 6, on ? 4.6f : 3.6f, on ? 4.6f : 3.6f);
        }
    label(g, "afterbar", {56, 0, 98, 51}, 21, ink, true);
    label(g, JucePlugin_VersionString, {145, 2, 43, 51}, 12, quiet);
}

enum class InputPath { audio, midi, file };

class InputChoice final : public juce::TextButton {
  public:
    InputPath path{};
    void paintButton(juce::Graphics& g, bool over, bool down) override {
        using namespace juce;
        auto box = getLocalBounds().toFloat();
        bool selected = getToggleState();
        auto colour = selected ? accent : over ? ink : muted;
        auto bg = selected ? ground.interpolatedWith(accent, .12f) : paper;
        g.setColour(bg.brighter(down ? .15f : over ? .07f : 0.f));
        g.fillRoundedRectangle(box, 7);
        g.setColour(hasKeyboardFocus(true) ? ink : selected ? accent : line);
        g.drawRoundedRectangle(box.reduced(.8f), 7, selected ? 1.6f : 1.f);
        g.setColour(colour);
        if (path == InputPath::audio) {
            constexpr float h[]{7, 17, 10, 28, 19, 9, 14, 6};
            int i = 0;
            for (float height : h)
                g.fillRoundedRectangle(22.f + i++ * 4, 36 - height * .5f, 2.2f, height, 1.1f);
        } else if (path == InputPath::midi) {
            for (auto r : {Rectangle<float>{22, 43, 11, 4}, {30, 36, 12, 4}, {39, 29, 13, 4}, {45, 43, 7, 4}})
                g.fillRoundedRectangle(r, 1);
        } else {
            Path folder;
            folder.startNewSubPath(23, 26);
            folder.lineTo(34, 26);
            folder.lineTo(38, 30);
            folder.lineTo(51, 30);
            folder.lineTo(51, 47);
            folder.lineTo(23, 47);
            folder.closeSubPath();
            g.strokePath(folder, PathStrokeType(2, PathStrokeType::curved));
            g.drawLine(24, 34, 50, 34, 1.6f);
        }
        label(g, getButtonText(), {72, 0, getWidth() - 110, getHeight()}, 20, selected ? accent : ink, true);
        g.setColour(selected ? accent : quiet);
        g.drawEllipse(getWidth() - 36.f, 29.f, 14, 14, 1.25f);
        if (selected)
            g.fillEllipse(getWidth() - 32.5f, 32.5f, 7, 7);
    }
};

class FirstPhrase final : public juce::Component {
    using Button = juce::TextButton;
    using String = juce::String;
    InputChoice choices[3];
    Button skip, open, account, example;
    const Recording& recording;
    String info, warning;
    juce::Image preview;
    int position = -1;
    bool analysing = false;
    Processor::InputMonitor& monitor;
    const KitMemory& kits;
    float left = 0, right = 0;
    int note = 0;
    String inputText;
    void listen() {
        if (!monitor.enabled.load())
            return;
        auto l = monitor.left.takePeak(), r = monitor.right.takePeak();
        int event = monitor.note.exchange(0);
        if (path == InputPath::midi) {
            if (!event && inputText.isNotEmpty())
                return;
            if (event)
                note = event;
            inputText = note ? "Last note    " + juce::MidiMessage::getMidiNoteName(note >> 8, true, true, 4) +
                                   "     /     Velocity " + String(note & 255)
                             : "Waiting for a note";
        } else {
            if (l == left && r == right && inputText.isNotEmpty())
                return;
            left = l;
            right = r;
            auto peak = std::max(l, r);
            inputText = peak <= silenceThreshold
                            ? "Waiting for audio"
                            : "Peak   " + String(juce::Decibels::gainToDecibels(peak), 1) + " dBFS";
        }
        setDescription(warning.isEmpty() ? inputText : warning);
        repaint(630, 329, 468, 253);
    }
    void inputPage(juce::Graphics& g) {
        using namespace juce;
        bool midi = path == InputPath::midi;
        label(g, midi ? "Capture the performance" : "Record what you hear", {126, 358, 492, 45}, 30, ink, true);
        g.setColour(muted);
        g.setFont(font(18));
        auto guide = midi ? guides[hostIndex].midi : guides[hostIndex].audio;
        g.drawFittedText(guide, 127, 410, 466, 62, Justification::centredLeft, 3, .98f);
        auto detail =
            midi ? "Notes keep their timing, velocity and pitch bends. Match Bend to your instrument."
                 : "Astra can use timing, dynamics and tone. A clear solo line can also reveal bends and intonation.";
        g.setColour(ink);
        g.setFont(font(17));
        g.drawFittedText(detail, 127, 483, 475, 68, Justification::centredLeft, 3, .98f);
        g.setColour(line);
        g.fillRect(620, 360, 1, 191);
        label(g, midi ? "MIDI  IN" : "STEREO  IN", {654, 365, 184, 28}, 14, muted, true);
        bool signal = midi ? note > 0 : std::max(left, right) > silenceThreshold;
        g.setColour(signal ? accent : quiet);
        g.fillEllipse(1050, 375, 8, 8);
        if (midi) {
            int value = note >> 8;
            int base = std::clamp((value / 12 - 1) * 12, 0, 96);
            for (bool black : {false, true}) {
                int white = 0;
                for (int i = 0; i < 36; ++i) {
                    bool sharp = MidiMessage::isMidiNoteBlack(base + i);
                    if (sharp == black) {
                        bool active = note && base + i == value;
                        g.setColour(active ? accent : sharp ? ground : Colour(0xff62626d));
                        g.fillRoundedRectangle(float(655 + white * 19 - (sharp ? 6 : 0)), 408, sharp ? 11.f : 17.f,
                                               sharp ? 48.f : 78.f, 2);
                    }
                    if (!sharp)
                        ++white;
                }
            }
        } else {
            for (int channel = 0; channel < 2; ++channel) {
                float level = Decibels::gainToDecibels(channel ? right : left);
                int y = 414 + channel * 28;
                label(g, channel ? "R" : "L", {654, y, 22, 21}, 14, muted, true);
                for (int j = 0; j < 63; ++j) {
                    float db = j - 60;
                    g.setColour(level > db ? (db >= 0 ? hues[0] : accent) : line);
                    g.fillRoundedRectangle(float(681 + j * 6), float(y + 1), 4, 18, 1);
                }
            }
            for (int db : {-60, -48, -36, -24, -12, 0})
                label(g, String(db), {665 + (db + 60) * 6, 469, 32, 20}, 12, muted, false, Justification::centred);
        }
        label(g, inputText, {654, 502, 428, 40}, 18, signal ? accent : muted, true);
    }
    void renderPreview() {
        using namespace juce;
        preview = Image(Image::ARGB, 962, 148, true);
        Graphics g(preview);
        auto box = preview.getBounds();
        int low = 127, high = 0, soft = 127, loud = 0;
        for (auto n : clip->notes) {
            low = std::min(low, n.pitch);
            high = std::max(high, n.pitch);
            soft = std::min(soft, n.velocity);
            loud = std::max(loud, n.velocity);
        }
        g.setColour(line);
        for (int b = 0; b < clip->bars; ++b)
            g.fillRect(b * box.getWidth() / clip->bars, 0, 1, box.getHeight());
        g.setColour(accent);
        if (clip->notes.empty()) {
            wave(g, *clip, box);
            info = clip->right.empty() ? "Mono audio" : "Stereo audio";
            info += "     /     " + String(clip->sampleRate / 1000., 1) + " kHz";
        } else {
            float dx = float(box.getWidth()) / clip->ticks(), dy = std::min(14.f, 138.f / (high - low + 1));
            for (auto n : clip->notes) {
                float y = box.getCentreY() + (.5f * (high + low) - n.pitch) * dy;
                g.setColour(accent.withAlpha(.27f + .73f * n.velocity / 127.f));
                g.fillRoundedRectangle(n.tick * dx, y - .4f * dy, std::max(2.f, n.length * dx - 1),
                                       std::max(1.5f, .8f * dy), 1);
            }
            info = noteCount(clip->notes.size()) + "     /     " + MidiMessage::getMidiNoteName(low, true, true, 4) +
                   " - " + MidiMessage::getMidiNoteName(high, true, true, 4) + "     /     Velocity " + String(soft) +
                   " - " + String(loud);
            if (!clip->bends.empty())
                info += String::fromUTF8("     /     Bend ±") + String(clip->bendRange) + " st";
        }
    }
    static void style(juce::Component& c, String id, int x, int y, int w, int h) {
        c.setComponentID(id);
        c.setName(id);
        c.setBounds(x, y, w, h);
    }
    void button(Button& b, String id, int x, int y, int w, int h = 34) {
        addAndMakeVisible(b);
        style(b, id, x, y, w, h);
        b.setButtonText(id);
        b.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    }

  public:
    InputPath path = InputPath::audio;
    Button primary;
    juce::ComboBox length, bend, voice;
    juce::TextEditor name, tempo, meter;
    bool dropping = false;
    Button use, play, again, identify;
    Button routing;
    int hostIndex = 0;
    Source clip;
    bool standalone = false, hearClick = false;
    std::function<void()> changed;
    FirstPhrase(const Recording& rec, Processor::InputMonitor& m, const KitMemory& k)
        : recording(rec), monitor(m), kits(k) {
        using namespace juce;
        setOpaque(true);
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        button(routing, "Routing", 666, 10, 99);
        button(open, "Open project", 774, 10, 123);
        button(account, "Connect", 907, 10, 108);
        button(skip, "Skip to editor", 1025, 10, 145);
        skip.setColour(TextButton::textColourOffId, accent);
        button(example, "Try example", 94, 738, 144, 40);
        int i = 0;
        for (auto text : {"Record audio", "Record MIDI", "Import file"}) {
            auto& b = choices[i];
            b.path = InputPath(i);
            button(b, text, 94 + 338 * i, 233, 328, 72);
            b.onClick = [this, i] {
                path = InputPath(i);
                monitor.clear();
                note = 0;
                left = right = 0;
                inputText.clear();
                changed();
            };
            b.setRadioGroupId(1, dontSendNotification);
            ++i;
        }
        addAndMakeVisible(length);
        style(length, "Length", 94, 609, 150, 54);
        for (int bars : {1, 2, 4, 8, 12, 16, 24, 32, 48, 64, 96, 128})
            length.addItem(String(bars) + (bars == 1 ? " bar" : " bars"), bars);
        length.setSelectedId(4, dontSendNotification);
        length.onChange = [this] { changed(); };
        button(primary, "Arm phrase", 831, 609, 267, 54);
        addAndMakeVisible(bend);
        style(bend, "Source bend", 254, 609, 157, 54);
        for (int range = 1; range <= 96; ++range)
            if (validBendRange(range))
                bend.addItem(String::fromUTF8("Bend  ±") + String(range) + " st", range);
        bend.setSelectedId(2, dontSendNotification);
        bend.setTooltip("Set this to the range used when you played the MIDI part.");
        auto field = [&](TextEditor& c, String id, int x, String value, int limit, String allowed) {
            addAndMakeVisible(c);
            style(c, id, x, 611, 100, 50);
            c.setIndents(10, 15);
            c.setFont(font(18));
            c.setInputRestrictions(limit, allowed);
            c.setText(value, false);
            c.setSelectAllWhenFocused(true);
        };
        field(tempo, "File tempo", 94, "120", 7, "0123456789.");
        field(meter, "File meter", 252, "4/4", 5, "0123456789/");
        button(play, "Play phrase", 901, 237, 197, 45);
        button(again, "Start over", 94, 738, 144, 40);
        button(identify, "Identify parts", 831, 609, 267, 54);
        button(use, "Use phrase", 536, 609, 273, 54);
        addAndMakeVisible(voice);
        style(voice, "Voicing", 334, 609, 178, 54);
        addVoices(voice);
        addAndMakeVisible(name);
        style(name, "Part name", 94, 609, 228, 54);
        name.setFont(font(18));
        name.setIndents(13, 17);
        name.setInputRestrictions(24);
        name.setSelectAllWhenFocused(true);
        name.setTextToShowWhenEmpty("Name this part", muted);
        primary.setColour(TextButton::buttonColourId, accent);
        primary.setColour(TextButton::textColourOffId, ground);
    }
    void wire(std::function<void()> leave, std::function<void()> load, std::function<void()> connect,
              std::function<void()> demo) {
        skip.onClick = std::move(leave);
        open.onClick = std::move(load);
        account.onClick = std::move(connect);
        example.onClick = std::move(demo);
    }
    Song review(Source source, std::string title = {}, int channel = 0) {
        using namespace juce;
        clip = source;
        Song song;
        song.focus = 0;
        song.lanes.clear();
        song.grid = clip->grid;
        const bool audio = !clip->audio.empty();
        song.mode = audio ? Mode::transcribe : Mode::continuation;
        Voice type = audio ? Voice::poly : Voice::mono;
        int end = 0;
        for (auto n : clip->notes) {
            if (n.tick < end)
                type = Voice::poly;
            end = std::max(end, n.tick + n.length);
        }
        if (clip->drums)
            type = Voice::drums;
        if (title.empty())
            title = audio ? "Recording" : clip->drums ? "Drums" : type == Voice::poly ? "Harmony" : "Melody";
        song.addPart(title, type);
        auto& lane = song.lane();
        lane.a = source;
        if (channel)
            lane.channel = channel;
        lane.bendRange = source->bendRange;
        name.setText(String::fromUTF8(lane.name.c_str()), false);
        // The menu offers the kit chosen last. The part takes it with Use phrase, which reads the notes through it.
        voice.setSelectedId(voiceItem(type, kits.get()), dontSendNotification);
        renderPreview();
        return song;
    }
    void sync(bool connected, bool pending, String error) {
        using namespace juce;
        warning = error;
        analysing = pending;
        setDescription(warning.isEmpty() ? inputText : warning);
        const bool fresh = !clip;
        const bool audio = clip && !clip->audio.empty();
        const bool locked = pending || recording.active();
        for (auto* b : getChildren())
            b->setEnabled(!locked);
        account.setButtonText(connected ? "OpenAI" : "Connect");
        for (auto& b : choices) {
            b.setVisible(fresh);
            b.setToggleState(b.path == path, dontSendNotification);
        }
        skip.setVisible(fresh);
        example.setVisible(fresh);
        primary.setVisible(fresh);
        primary.setEnabled(fresh);
        recording.button(primary, false);
        if (path == InputPath::file)
            primary.setTooltip("Import MIDI or a whole-bar WAV file.");
        if (!recording.active())
            primary.setButtonText(path == InputPath::file ? "Choose file" : "Arm " + length.getText());
        length.setVisible(fresh && path != InputPath::file);
        bool file = fresh && path == InputPath::file;
        const bool clock = standalone && fresh && !file;
        tempo.setVisible(file || clock);
        meter.setVisible(file || clock);
        length.setBounds(94, 609, clock ? 112 : 150, 54);
        tempo.setBounds(clock ? Rectangle<int>{216, 609, 86, 54} : Rectangle<int>{94, 611, 100, 50});
        meter.setBounds(clock ? Rectangle<int>{353, 609, 78, 54} : Rectangle<int>{252, 611, 100, 50});
        primary.setBounds(clock ? 854 : 831, 609, clock ? 244 : 267, 54);
        bend.setVisible(fresh && path != InputPath::audio);
        bend.setBounds(file ? 377 : clock ? 441 : 254, 609, clock ? 134 : 157, 54);
        for (auto* c : std::initializer_list<Component*>{&voice, &name, &play, &use, &again})
            c->setVisible(!fresh);
        identify.setVisible(audio);
        identify.setEnabled(audio);
        play.setEnabled(!fresh);
        identify.setButtonText(pending ? "Cancel analysis" : "Identify parts");
        identify.setColour(TextButton::buttonColourId, pending ? line : accent);
        identify.setColour(TextButton::textColourOffId, pending ? ink : ground);
        use.setButtonText(audio ? "Set up transcription" : "Continue in editor");
        use.setBounds(audio ? 536 : 831, 609, audio ? 273 : 267, 54);
        use.setColour(TextButton::buttonColourId, audio ? panel : accent);
        use.setColour(TextButton::textColourOffId, audio ? ink : ground);
        if (fresh)
            position = -1;
        play.setButtonText(position >= 0 ? "Stop phrase" : "Play phrase");
        tick(position);
        repaint();
    }
    void tick(int now) {
        listen();
        if (recording.active()) {
            recording.button(primary, false);
            setDescription(recording.position() + ". " + recording.signal() + ". " + recording.guidance());
            repaint();
        }
        if (clip && now != position) {
            position = now;
            play.setButtonText(now >= 0 ? "Stop phrase" : "Play phrase");
            repaint(94, 299, 1004, 240);
        }
    }
    void reviewPage(juce::Graphics& g) {
        using namespace juce;
        bool audio = !clip->audio.empty();
        label(g, audio ? "Review your recording" : "Review your MIDI", {92, 130, 1008, 71}, 54, ink, true);
        auto grid = clip->grid;
        label(g,
              String(clip->bars) + (clip->bars == 1 ? " bar" : " bars") + "     /     " + String(grid.bpm) +
                  " BPM     /     " + String(grid.numerator) + "/" + String(grid.denominator),
              {94, 237, 780, 45}, 21, ink, true);
        g.setColour(paper);
        g.fillRoundedRectangle(94, 299, 1004, 231, 8);
        g.drawImageAt(preview, 115, 315);
        if (position >= 0) {
            g.setColour(ink);
            g.fillRect(115 + int(962LL * position / clip->ticks()), 315, 2, 148);
        }
        label(g, info, {116, 474, 960, 43}, 17, accent, true);
        label(g, audio ? "ONE INSTRUMENT" : "PART NAME", {94, 567, 228, 32}, 14, muted, true);
        label(g, "VOICING", {334, 567, 178, 32}, 14, muted, true);
        if (audio)
            label(g, "FULL MIX", {831, 567, 267, 32}, 14, accent, true);
        label(g,
              analysing ? "Listening with Astra. Review the suggested parts before applying them."
              : audio ? "For one voice with slides, choose Mono. For a mix, identify the parts before transcribing."
                      : "Check the name and voicing. The editor will use this phrase as the source for your next bars.",
              {258, 733, 840, 48}, 16, muted);
    }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        g.fillAll(ground);
        masthead(g);
        g.setColour(line);
        g.fillRect(0, 54, 1192, 1);
        g.fillRect(94, 709, 1004, 1);
        if (warning.isNotEmpty())
            label(g, warning, {94, 669, 1004, 34}, 15, hues[0], true);
        label(g, "01    SOURCE", {94, 96, 120, 22}, 14, clip ? muted : accent, true);
        label(g, "02    REVIEW", {234, 96, 120, 22}, 14, clip ? accent : quiet, true);
        label(g, "03    COMPOSE", {374, 96, 132, 22}, 14, quiet, true);
        if (clip) {
            reviewPage(g);
            return;
        }
        const auto title = !recording.active()     ? "Start with a phrase"
                           : !recording.live       ? "Ready to record"
                           : recording.trace.audio ? "Recording audio"
                                                   : "Recording MIDI";
        label(g, title, {92, 130, 1008, 71}, 54, ink, true);
        if (recording.live) {
            label(g, recording.timeLeft(), {796, 136, 300, 60}, 24, recording.colour(), true,
                  Justification::centredRight);
            g.setColour(recording.colour());
            g.fillRect(94.f, 208.f, 1004 * recording.trace.progress(), 2.f);
        }
        g.setColour(paper);
        g.fillRoundedRectangle(94, 329, 1004, 253, 8);
        if (recording.active()) {
            recording.paint(g, {94, 329, 1004, 253}, recording.trace.audio ? "Audio input" : "MIDI input");
        } else if (path == InputPath::file) {
            g.setColour(dropping ? accent : line);
            g.drawRoundedRectangle(95, 330, 1002, 251, 8, 1.5f);
            label(g, dropping ? "Drop to review" : "Drop WAV or MIDI here", {122, 369, 948, 54}, 32, accent, true,
                  Justification::centred);
            label(g, "Set the tempo and meter for a whole-bar WAV. MIDI files can supply their own clock.",
                  {114, 437, 964, 38}, 18, ink, false, Justification::centred);
            label(g, "One phrase opens in review. Multiple parts open together in the editor.", {114, 479, 964, 38}, 16,
                  muted, false, Justification::centred);
            label(g, "BPM", {204, 611, 46, 50}, 15, muted, true);
        } else
            inputPage(g);
        if (standalone && path != InputPath::file) {
            label(g, "BPM", {310, 611, 39, 50}, 15, muted);
            auto heading = [&](String text, int x) { label(g, text, {x, 583, 135, 25}, 12, muted, true); };
            heading("LENGTH", 94);
            heading("TEMPO", 216);
            heading("METER", 353);
            if (path == InputPath::midi)
                heading("BEND RANGE", 441);
            heading("METRONOME", 585);
            heading("COUNT-IN", 721);
            if (path == InputPath::audio && hearClick)
                label(g, "Use headphones", {441, 609, 135, 54}, 15, muted, false, Justification::centred);
        } else if (path != InputPath::file) {
            int x = path == InputPath::midi ? 429 : 271;
            label(g, recording.active() ? recording.guidance() : "Choose a length, arm, then start your DAW.",
                  {x, 611, 817 - x, 50}, 16, recording.silent() ? recording.colour() : muted);
        }
        label(g, "Capture and playback stay local. Connect to OpenAI when you want to analyse or generate.",
              {263, 737, 835, 42}, 15, muted);
    }
};
} // namespace afterbar
