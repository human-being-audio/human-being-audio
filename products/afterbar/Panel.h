// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Services.h"
#include "KitEditor.h"
#include "InstrumentSound.h"
#include "SoundMap.h"
#include "BarPicker.h"
#include <future>

namespace afterbar {
enum class Sheet { account, add, edit, detect, review, kit, routing, print, inputs, picker };
class Panel final : public juce::Component {
    using Button = juce::TextButton;
    using String = juce::String;
    Sheet type{};
    KitEditor kit;
    SoundMap soundMap;
    BarPicker picker;
    bool mapped = false;
    juce::ComboBox host, printLength;
    int printGuide = 0;
    float printLevel = 0;
    juce::TextEditor key, name, inputs;
    juce::ComboBox role, arp;
    Button apply, cancel, remove, temporary, load, forget, clear;
    Services& services;
    String heading, description, note, error;
    bool confirming = false, connected = false;
    std::future<std::string> pending;
    Credential action{};
    Song layout;
    void place(juce::Component& c, String id, int x, int y, int w, int h = 34) {
        addChildComponent(c);
        c.setBounds(x, y, w, h);
        c.setComponentID(id);
        c.setName(id);
    }
    void button(Button& c, String id, int x, int y, int w, std::function<void()> fn) {
        place(c, id, x, y, w);
        c.setButtonText(id);
        c.setMouseCursor(juce::MouseCursor::PointingHandCursor);
        c.onClick = std::move(fn);
    }
    void fail(String message) {
        error = message;
        setDescription(message);
        repaint();
    }
    void close() {
        key.setText({}, false);
        setVisible(false);
        changed();
    }
    String secret() {
        auto value = key.getText().trim();
        checkRequest(value.toStdString(), {});
        return value;
    }
    void vault(Credential op) {
        if (pending.valid())
            return;
        try {
            action = op;
            auto value = op == Credential::save ? secret().toStdString() : std::string{};
            pending = services.run([op, value = std::move(value), store = services.vault] { return store(op, value); });
            for (auto* c : getChildren())
                c->setEnabled(false);
            error.clear();
            note = "Waiting for " + String(vaultName) + "...";
            repaint();
        } catch (const std::exception& e) {
            fail(e.what());
        }
    }
    void accept() {
        if (type == Sheet::picker) {
            auto picked = picker.result();
            auto original = layout;
            close();
            saveBars(original, std::move(picked));
            return;
        }
        if (type == Sheet::inputs) {
            close();
            return;
        }
        if (type == Sheet::print) {
            const int bars = printLength.getSelectedId();
            auto original = layout;
            close();
            print(original, bars);
            return;
        }
        if (type == Sheet::routing) {
            selectHost(host.getSelectedId() - 1);
            close();
            return;
        }
        if (type == Sheet::kit) {
            if (!kit.ready())
                return;
            auto selection = kit.result();
            close();
            assign(layout, selection);
            return;
        }
        if (type == Sheet::account) {
            vault(Credential::save);
            return;
        }
        if (type == Sheet::detect) {
            close();
            analyse();
            return;
        }
        if (type == Sheet::review) {
            close();
            useAnalysis(std::move(layout));
            return;
        }
        auto text = name.getText().trim().toStdString();
        if (text.empty() || text.size() > 100) {
            fail("Enter a short part name.");
            return;
        }
        const int item = role.getSelectedId();
        int source = arp.getSelectedId() - 2;
        const bool chosen = type == Sheet::add || item != voiceItem(layout.lane());
        if (type == Sheet::add) {
            layout.addPart(text, itemVoice(item), source);
            layout.focus = layout.count() - 1;
            layout.mode = Mode::part;
            useVoice(layout.lane(), item);
        } else {
            auto& l = layout.lane();
            l.name = text;
            useVoice(l, item);
            l.arpSource = source;
        }
        close();
        if (auto kit = itemKit(item); kit && chosen && kitChosen)
            kitChosen(*kit);
        commit(std::move(layout));
    }

  public:
    std::function<void(const Song&, Clip)> saveBars;
    void pick(const Song& s, bool prints) {
        open(Sheet::picker, s);
        picker.prepare(layout, prints);
    }
    std::function<void(const Song&, String)> suggest;
    void audioList(const Song& song, const String& text, const Route& route) {
        mapped = soundMap.prepare(song, route);
        inputs.setText(text, false);
        inputs.setCaretPosition(0);
        open(Sheet::inputs, song);
        setDescription(text);
    }
    bool stale(const Song& current) const {
        return isVisible() && (type == Sheet::print || type == Sheet::inputs || type == Sheet::picker) &&
               layout != current;
    }
    ExportButton dragClip;
    std::function<void(const Song&, int)> print;
    bool printing() const { return isVisible() && type == Sheet::print; }
    void inputLevel(float peak) {
        if (peak == printLevel)
            return;
        printLevel = peak;
        repaint(245, 450, 700, 62);
    }
    void preparePrint(const Song& s, int guide) {
        printGuide = guide;
        printLevel = 0;
        open(Sheet::print, s);
    }
    std::function<void(int)> selectHost;
    std::function<void(const Song&, const drums::Map&)> assign;
    std::function<void(drums::Kit)> kitChosen;
    std::function<void()> changed, analyse;
    std::function<void(Song)> commit, useAnalysis;
    std::function<void(String, String)> session;
    explicit Panel(Processor& owner) : soundMap(owner.services), picker(owner), services(owner.services) {
        place(picker, "Bar picker", 147, 82, 898, 587);
        picker.canSave = [this](bool ok) { apply.setEnabled(ok); };
        place(soundMap, "Sound map", 255, 332, 677, 266);
        soundMap.suggest = [this](String direction) {
            auto original = layout;
            close();
            suggest(original, direction);
        };
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        setWantsKeyboardFocus(true);
        place(kit, "Drum assignments", 153, 70, 886, 680);
        kit.valid = [this](bool ok) { apply.setEnabled(ok); };
        place(inputs, "Audio list", 255, 305, 677, 217);
        inputs.setMultiLine(true);
        inputs.setReadOnly(true);
        inputs.setFont(font(16));
        inputs.setIndents(16, 13);
        place(printLength, "Print length", 255, 555, 207, 45);
        place(dragClip, "Drag print MIDI", 741, 299, 191, 40);
        dragClip.setButtonText("Drag clip MIDI");
        dragClip.setColour(Button::textColourOffId, accent);
        dragClip.setTooltip("Drag this clip to your instrument. Click to save a MIDI file.");
        place(host, "DAW", 682, 190, 263, 42);
        for (int i = 0; i < int(std::size(guides)); ++i)
            host.addItem(guides[i].host, i + 1);
        host.onChange = [this] { repaint(); };
        place(key, "API key", 334, 373, 524, 42);
        key.setFont(font(16));
        key.setIndents(12, 12);
        key.setPasswordCharacter(0x2022);
        key.setTextToShowWhenEmpty("Paste an OpenAI API key", muted);
        key.onReturnKey = [this] {
            if (isVisible() && key.isVisible() && !pending.valid())
                accept();
        };
        key.onEscapeKey = [this] {
            if (isVisible() && key.isVisible() && !pending.valid())
                close();
        };
        place(name, "Part name", 334, 363, 524, 36);
        name.setFont(font(16));
        name.setIndents(10, 9);
        name.setInputRestrictions(24);
        name.setTextToShowWhenEmpty("e.g. Muted trumpet", muted);
        name.onReturnKey = [this] {
            if (isVisible() && name.isVisible())
                accept();
        };
        place(role, "Part voice", 334, 437, 209);
        addVoices(role);
        place(arp, "Arpeggiate", 557, 437, 301);
        arp.onChange = [this] {
            if (arp.getSelectedId() > 1)
                role.setSelectedId(2, juce::dontSendNotification);
        };
        button(cancel, "Cancel", 617, 519, 91, [this] { close(); });
        button(apply, "Apply", 716, 519, 142, [this] { accept(); });
        apply.setColour(Button::buttonColourId, accent);
        apply.setColour(Button::textColourOffId, ground);
        button(remove, "Remove part", 334, 519, 142, [this] {
            if (!confirming) {
                confirming = true;
                remove.setButtonText("Confirm removal");
                fail("Removes this part and all its takes. Undo restores them.");
                return;
            }
            layout.removePart(layout.focus);
            close();
            commit(std::move(layout));
        });
        button(load, "Load saved", 334, 427, 109, [this] { vault(Credential::load); });
        button(temporary, "Session only", 334, 519, 137, [this] {
            try {
                session(secret(), "Key active for this instance only.");
                close();
            } catch (const std::exception& e) {
                fail(e.what());
            }
        });
        button(forget, "Forget saved", 726, 427, 132, [this] {
            if (!confirming) {
                confirming = true;
                forget.setButtonText("Confirm delete");
                fail("Removes the saved key and clears this instance.");
                return;
            }
            vault(Credential::forget);
        });
        button(clear, "Disconnect", 451, 427, 115, [this] {
            session({}, "Disconnected. Your saved key is unchanged.");
            close();
        });
        for (auto* b : {&forget, &remove})
            b->setColour(Button::textColourOffId, hues[0]);
    }
    bool keyPressed(const juce::KeyPress& k) override {
        if (k.getKeyCode() != juce::KeyPress::escapeKey)
            return false;
        if (!pending.valid())
            close();
        return true;
    }
    void collect() {
        if (picker.isVisible())
            picker.tick();
        if (soundMap.isVisible())
            soundMap.collect();
        if (!pending.valid() || pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        for (auto* c : getChildren())
            c->setEnabled(true);
        try {
            clear.setEnabled(connected);
            auto value = pending.get();
            if (action != Credential::forget)
                checkRequest(value, {});
            session(String(value), action == Credential::save   ? "Key saved in " + String(vaultName) + "."
                                   : action == Credential::load ? "Using your saved key."
                                                                : "Saved key removed. Disconnected.");
            close();
        } catch (const std::exception& e) {
            fail(e.what());
        }
    }
    void visibilityChanged() override {
        if (!isVisible()) {
            soundMap.reset();
            if (type == Sheet::picker)
                picker.reset();
        }
    }
    void help(int index) {
        host.setSelectedId(index + 1, juce::dontSendNotification);
        open(Sheet::routing, {});
    }
    void open(Sheet what, Song s, String token = {}, String estimate = {}, bool replace = false) {
        using namespace juce;
        type = what;
        setDescription({});
        apply.setBounds(716, 519, 142, 34);
        cancel.setBounds(617, 519, 91, 34);
        layout = std::move(s);
        confirming = false;
        error.clear();
        note.clear();
        for (auto* c : getChildren())
            c->setVisible(false);
        cancel.setVisible(true);
        apply.setVisible(true);
        apply.setEnabled(true);
        if (type != Sheet::inputs)
            soundMap.reset();
        if (type == Sheet::picker) {
            picker.setVisible(true);
            apply.setButtonText("Save take");
            apply.setBounds(867, 681, 162, 42);
            cancel.setBounds(742, 681, 116, 42);
        } else if (type == Sheet::inputs) {
            soundMap.setVisible(mapped);
            inputs.setBounds(255, mapped ? 174 : 305, 677, mapped ? 110 : 217);
            inputs.setVisible(true);
            cancel.setVisible(false);
            apply.setButtonText("Done");
            apply.setBounds(782, mapped ? 653 : 569, 150, 42);
        } else if (type == Sheet::print) {
            auto c = layout.lane().selected();
            printLength.clear(dontSendNotification);
            printLength.addItem("Full clip   /   " + String(c->bars) + (c->bars == 1 ? " bar" : " bars"), c->bars);
            if (c->bars > 1)
                printLength.addItem("One bar of sound", 1);
            printLength.setSelectedId(c->bars, dontSendNotification);
            printLength.setVisible(true);
            dragClip.setVisible(true);
            cancel.setBounds(638, 555, 99, 45);
            apply.setBounds(747, 555, 185, 45);
            apply.setButtonText("Arm audio print");
            setDescription("Record the instrument playing this MIDI. Captured sound stays local until you select Last "
                           "bar or Full print.");
        } else if (type == Sheet::kit) {
            kit.open(layout.lane());
            kit.setVisible(true);
            apply.setBounds(859, 689, 152, 41);
            cancel.setBounds(740, 689, 108, 41);
            apply.setButtonText("Apply keys");
        } else if (type == Sheet::routing) {
            host.setVisible(true);
            apply.setButtonText("Done");
            apply.setBounds(806, 590, 139, 40);
            cancel.setVisible(false);
        } else if (type == Sheet::account) {
            heading = "Connect to OpenAI";
            description = "Use your own API key. OpenAI bills generation and analysis separately from ChatGPT. Local "
                          "playback, editing and export are free.";
            note = "Save replaces your key in " + String(vaultName) + ". Session only leaves it unchanged.";
            key.setText(token, false);
            forget.setButtonText("Forget saved");
            for (auto* b : {&temporary, &load, &forget, &clear})
                b->setVisible(true);
            key.setVisible(true);
            connected = token.isNotEmpty();
            clear.setEnabled(connected);
            cancel.setBounds(527, 519, 91, 34);
            apply.setBounds(626, 519, 232, 34);
            apply.setButtonText("Save to " + String(vaultName));
        } else if (type == Sheet::add || type == Sheet::edit) {
            bool adding = type == Sheet::add;
            heading = adding ? "Add a part" : "Edit part";
            description = adding ? "Name the instrument or its job in the music. You can change it later."
                                 : String(layout.lane().character);
            if (description.isEmpty())
                description = "Change the instrument name or how its notes are voiced.";
            name.setVisible(true);
            name.setText(adding ? "" : String(layout.lane().name), false);
            role.setVisible(true);
            role.setSelectedId(adding ? 1 : voiceItem(layout.lane()), dontSendNotification);
            arp.setVisible(true);
            arp.clear(dontSendNotification);
            arp.addItem("No arpeggio", 1);
            for (int i = 0; i < layout.count(); ++i)
                if (adding || i != layout.focus)
                    arp.addItem("Follow " + String(layout.lanes[i].name), i + 2);
            arp.setSelectedId(adding ? 1 : 2 + layout.lane().arpSource, dontSendNotification);
            apply.setButtonText(adding ? "Add part" : "Save changes");
            remove.setButtonText("Remove part");
            remove.setVisible(!adding && layout.count() > 1);
        } else if (type == Sheet::detect) {
            heading = "Identify parts";
            description = "Send the selected recording and measured pitch cues to OpenAI for one paid analysis. Review "
                          "the proposed instruments before changing your session.";
            note = "Estimated " + estimate + " USD. The model can miss instruments or confuse similar sounds.";
            apply.setButtonText("Analyse audio");
        } else {
            const bool solo = layout.mode == Mode::transcribe;
            description =
                solo ? "Keep the recording in A. Transcribe it into a MIDI take on the same part."
                     : "Keep the original mix muted in A. Edit or mute parts, then choose Split mix to transcribe.";
            note = "Analysis   ~" + estimate + " USD. Transcription is a separate paid request in the editor.";
            if (replace)
                note = "Replaces this arrangement. Undo restores it. " + note;
            apply.setBounds(solo ? 762 : 835, solo ? 550 : 664, 159, 41);
            cancel.setBounds(solo ? 650 : 696, solo ? 550 : 664, solo ? 100 : 127, 41);
            apply.setButtonText(solo ? "Use this part" : "Use layout");
        }
        setVisible(true);
        toFront(false);
        changed();
        if (isShowing()) {
            if (key.isVisible())
                key.grabKeyboardFocus();
            else if (name.isVisible())
                name.grabKeyboardFocus();
            else
                grabKeyboardFocus();
        }
        repaint();
    }
    void paint(juce::Graphics& g) override {
        using namespace juce;
        g.fillAll(ground.withAlpha(.84f));
        if (type == Sheet::picker) {
            g.setColour(panel);
            g.fillRoundedRectangle(122, 61, 948, 690, 14);
            label(g, "The notes keep their timing, length, velocity and bends.", {162, 681, 570, 42}, 15, muted);
            return;
        }
        if (type == Sheet::inputs && mapped) {
            g.setColour(panel);
            g.fillRoundedRectangle(217, 66, 758, 663, 13);
            label(g, "OPENAI    /    REQUEST AUDIO", {255, 87, 677, 25}, 14, accent, true);
            label(g, "What the model will hear", {254, 114, 678, 46}, 33, ink, true);
            label(g, "SOUND MAP    /    GENERATE", {255, 292, 280, 32}, 13, accent, true);
            label(g, "Aligned recordings only", {537, 292, 395, 32}, 14, muted, false, Justification::centredRight);
            label(g, "Choose Local only on a clip to exclude its print. No extra recording clears the A/B reference.",
                  {255, 601, 680, 32}, 14, muted);
            label(g, "Audio is sent only when you submit a request.", {255, 653, 500, 42}, 16, ink);
            return;
        }
        if (type == Sheet::inputs) {
            g.setColour(panel);
            g.fillRoundedRectangle(217, 180, 758, 460, 13);
            label(g, "OPENAI    /    REQUEST AUDIO", {255, 203, 677, 26}, 14, accent, true);
            label(g, "What the model will hear", {254, 236, 678, 49}, 35, ink, true);
            label(g, "Use Local only to exclude a print. Clear extra recordings in the audio reference menu.",
                  {255, 529, 678, 30}, 15, muted);
            label(g, "No audio leaves Afterbar until you submit a request.", {255, 570, 510, 40}, 16, ink);
            return;
        }
        if (type == Sheet::print) {
            const auto& lane = layout.lane();
            auto c = lane.selected();
            bool device = printGuide == standaloneGuide;
            g.setColour(panel);
            g.fillRoundedRectangle(217, 165, 758, 486, 13);
            g.setColour(line.brighter(.15f));
            g.drawRoundedRectangle(217, 165, 758, 486, 13, 1);
            label(g, "INSTRUMENT SOUND    /    " + String(guides[printGuide].host).toUpperCase(), {255, 187, 665, 25},
                  14, accent, true);
            label(g, "Print " + String(lane.name) + "   /   " + slotName(lane.pick), {254, 217, 682, 51}, 35, ink,
                  true);
            label(g, "MIDI keeps notes and velocity. The recording adds tone, attack and decay.", {255, 260, 692, 28},
                  17, muted);
            g.setColour(paper);
            g.fillRoundedRectangle(255, 299, 477, 40, 5);
            label(g,
                  String(c->bars) + (c->bars == 1 ? " bar" : " bars") + "     /     " + String(c->grid.bpm) +
                      " BPM     /     " + String(c->grid.numerator) + "/" + String(c->grid.denominator) +
                      "     /     MIDI ch " + String(lane.channel),
                  {270, 299, 448, 40}, 16, ink, true);
            auto step = [&](int y, String index, String text) {
                label(g, index, {255, y, 37, 44}, 17, accent, true);
                g.setFont(font(17));
                g.setColour(ink);
                g.drawFittedText(text, 295, y, 636, 44, Justification::centredLeft, 2, .96f);
            };
            step(351, "01",
                 device ? "Choose a loopback or instrument input in Audio/MIDI Settings. Clear Mute audio input. Use "
                          "headphones."
                 : printGuide == 0 ? "Drag the MIDI to a Live track with your instrument. Place Afterbar after it, or "
                                     "use Audio From on a separate track with Post FX and Monitor In."
                                   : String(guides[printGuide].audio) + " Drag this MIDI to the instrument.");
            step(
                403, "02",
                device
                    ? "Arm here and play the clip into that input after the count-in. The internal preview is excluded."
                    : "Stop playback. Line up the clip on a downbeat, match the tempo and meter, then arm here and "
                      "play from that bar.");
            label(g, "AUDIO IN", {255, 456, 92, 37}, 13, muted, true);
            g.setColour(line);
            g.fillRoundedRectangle(350, 472, 359, 6, 3);
            float fraction = jlimit(0.f, 1.f, (Decibels::gainToDecibels(printLevel) + 60.f) / 60.f);
            g.setColour(printLevel > 1 ? hues[0] : accent);
            g.fillRoundedRectangle(350, 472, 359 * fraction, 6, 3);
            label(g,
                  printLevel > silenceThreshold ? String(Decibels::gainToDecibels(printLevel), 1) + " dBFS"
                                                : "Waiting for signal",
                  {720, 456, 212, 37}, 15, muted, true, Justification::centredRight);
            label(g, "The print stays local until you choose Last bar or Full print. MIDI and takes stay intact.",
                  {255, 501, 680, 30}, 16, ink);
            label(g, "Capture incoming audio only. Escape cancels.", {255, 605, 676, 26}, 14, muted);
            return;
        }
        if (type == Sheet::kit)
            return;
        if (type == Sheet::routing) {
            const auto& guide = guides[host.getSelectedId() - 1];
            g.setColour(panel);
            g.fillRoundedRectangle(207, 147, 778, 525, 12);
            g.setColour(line.brighter(.16f));
            g.drawRoundedRectangle(207, 147, 778, 525, 12, 1);
            label(g, host.getSelectedId() == standaloneGuide + 1 ? "SETUP    /    APP" : "SETUP    /    VST3",
                  {247, 172, 364, 20}, 14, accent, true);
            label(g, "Routing", {246, 193, 371, 47}, 33, ink, true);
            int y = 257;
            auto section = [&](String title, String text) {
                g.setColour(line);
                g.fillRect(247, y, 698, 1);
                label(g, title, {247, y, 145, 77}, 16, accent, true);
                g.setFont(font(17));
                g.setColour(ink);
                g.drawFittedText(text, 395, y + 2, 550, 74, Justification::centredLeft, 3, .97f);
                y += 78;
            };
            section("Record audio", guide.audio);
            section("Record MIDI", guide.midi);
            section("MIDI out", guide.output);
            section("Separate parts", guide.tracks);
            label(g, "This guide only changes the routing hints in Afterbar.", {247, 589, 550, 41}, 15, muted);
            return;
        }
        if (type == Sheet::review && layout.mode == Mode::transcribe) {
            auto& part = layout.lane();
            auto voice = part.voice == Voice::drums ? "Drums" : part.voice == Voice::mono ? "Mono" : "Polyphonic";
            g.setColour(panel);
            g.fillRoundedRectangle(239, 198, 714, 424, 12);
            g.setColour(line.brighter(.16f));
            g.drawRoundedRectangle(239, 198, 714, 424, 12, 1);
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
        if (type == Sheet::review) {
            g.setColour(panel);
            g.fillRoundedRectangle(166, 88, 860, 646, 12);
            g.setColour(line.brighter(.16f));
            g.drawRoundedRectangle(166, 88, 860, 646, 12, 1);
            label(g, "ASTRA    /    AUDIO ANALYSIS", {201, 117, 640, 22}, 14, accent, true);
            int parts = layout.count() - 1;
            label(g, String(parts) + (parts == 1 ? " suggested part" : " suggested parts"), {200, 148, 790, 50}, 34,
                  ink, true);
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
            return;
        }
        g.setColour(panel);
        g.fillRoundedRectangle(304, 226, 584, 354, 12);
        g.setColour(line.brighter(.18f));
        g.drawRoundedRectangle(304, 226, 584, 354, 12, 1);
        g.setColour(accent);
        g.fillRoundedRectangle(335, 249, 34, 3, 1);
        label(g, heading, {334, 263, 524, 31}, 23, ink, true);
        g.setFont(font(15));
        g.setColour(muted);
        g.drawFittedText(description, 334, 299, 524, 49, Justification::centredLeft, 3, .94f);
        if (type == Sheet::add || type == Sheet::edit) {
            label(g, "PART NAME", {334, 343, 520, 19}, 11, accent, true);
            label(g, "VOICING", {334, 411, 200, 20}, 11, muted, true);
            label(g, "ARPEGGIATE FROM", {557, 411, 250, 20}, 11, muted, true);
        } else if (type == Sheet::account) {
            label(g, "OPENAI API KEY", {334, 349, 490, 20}, 12, accent, true);
        } else if (type == Sheet::detect) {
            g.setColour(accent);
            wave(g, *layout.lane().selected(), {334, 362, 524, 98});
        }
        g.setColour(error.isEmpty() ? muted : hues[0]);
        g.setFont(font(13));
        g.drawFittedText(error.isEmpty() ? note : error, 334, 477, 524, 34, Justification::centredLeft, 2, .95f);
    }
};
} // namespace afterbar
