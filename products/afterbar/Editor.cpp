// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Account.h"
#include "AnalysisSheets.h"
#include "AudioSheet.h"
#include "KitEditor.h"
#include "PickerSheet.h"
#include "PrintSheet.h"
#include "RoutingSheet.h"
#include "About.h"
#include "Activity.h"
#include "Arrangement.h"
#include "Composer.h"
#include "FirstPhrase.h"
#include "PartPanel.h"
#include "Popover.h"
#include "RollView.h"
#include "StatusLine.h"
#include "TopBar.h"
#include "Transport.h"
#include <hba/ui/editor_size.h>
#include <hba/host/audio_file_loader.h>
#include <hba/host/external_file_drag.h>
#include <hba/host/offline_export.h>
#include <future>

namespace afterbar {
using namespace juce;
class Style final : public LookAndFeel_V4 {
  public:
    Style() {
        setColour(TextButton::buttonColourId, paper);
        setColour(TextButton::buttonOnColourId, accent);
        setColour(TextButton::textColourOffId, ink);
        setColour(TextButton::textColourOnId, paper);
        setColour(TextEditor::backgroundColourId, paper);
        setColour(TextEditor::textColourId, ink);
        setColour(TextEditor::outlineColourId, line);
        setColour(TextEditor::focusedOutlineColourId, accent);
        setColour(TextEditor::highlightColourId, accent.withAlpha(0.35f));
        setColour(ComboBox::backgroundColourId, panel);
        setColour(ComboBox::outlineColourId, line);
        setColour(ComboBox::textColourId, ink);
        setColour(PopupMenu::backgroundColourId, panel);
        setColour(PopupMenu::highlightedBackgroundColourId, accent);
        setColour(PopupMenu::highlightedTextColourId, paper);
    }
    Font getTextButtonFont(TextButton&, int h) override { return font(h >= 44 ? 18 : 14, true); }
    Font getComboBoxFont(ComboBox& c) override { return font(c.getHeight() >= 44 ? 16 : 14, true); }
    int getCallOutBoxBorderSize(const CallOutBox&) override { return 12; }
    float getCallOutBoxCornerSize(const CallOutBox&) override { return 6; }
    void drawCallOutBoxBackground(CallOutBox&, Graphics& g, const Path& outline, Image&) override {
        DropShadow(Colours::black.withAlpha(.55f), 16, {0, 5}).drawForPath(g, outline);
        g.setColour(panel);
        g.fillPath(outline);
        g.setColour(line.brighter(.4f));
        g.strokePath(outline, PathStrokeType(1));
    }
    void drawButtonBackground(Graphics& g, Button& button, const Colour& bg, bool over, bool down) override {
        g.setColour(bg.brighter(down ? 0.22f : over ? 0.1f : 0.f).withMultipliedAlpha(button.isEnabled() ? 1.f : 0.6f));
        g.fillRoundedRectangle(button.getLocalBounds().toFloat(), 4);
        if (button.hasKeyboardFocus(true)) {
            g.setColour(ink);
            g.drawRoundedRectangle(button.getLocalBounds().toFloat().reduced(1), 4, 1);
        }
    }
};

using Error = std::runtime_error;
class Editor final : public AudioProcessorEditor, public Timer, public FileDragAndDropTarget {
    Processor& p;
    Style style;
    Song view;
    Sheet sheet;
    AccountPage accountSheet{sheet, *p.account};
    PickerSheet pickerSheet{sheet, p};
    AudioSheet audioSheet{sheet, p.services};
    KeysSheet keysSheet{sheet};
    PrintSheet printSheet{sheet};
    RoutingSheet routingSheet{sheet};
    IdentifySheet identifySheet{sheet};
    ReviewSheet reviewSheet{sheet};
    Recording recording;
    FirstPhrase start{recording, p.monitor, p.lastKit, p.standaloneApp()};
    PartPanel partPanel;
    CellWaysIn cellWays{p.standaloneApp()};
    // What the popover holds: the focused part's settings, or an empty cell's ways in.
    enum class Pop { part, cell } popped = Pop::part;
    int cellLane = 0, cellSlot = 0;
    Popover popover;
    ClickSettings visibleClick;
    // The app's click and count-in are set with a recording, on the first screen or at an empty cell; both show the
    // one setting.
    void showClick() {
        const auto settings = p.click.settings.load();
        visibleClick = settings;
        for (auto* ways : {&start.ways, &cellWays.ways}) {
            auto &click = ways->click, &lead = ways->lead;
            lead.setItemEnabled(1, settings.mode != ClickSettings::count);
            click.setItemEnabled(2, settings.bars > 0);
            lead.setSelectedId(settings.bars + 1, dontSendNotification);
            click.setSelectedId(int(settings.mode) + 1, dontSendNotification);
            click.setColour(ComboBox::outlineColourId, settings.mode == ClickSettings::off ? line : accent);
            click.setColour(ComboBox::textColourId, settings.mode == ClickSettings::off ? ink : accent);
        }
        start.hearClick = settings.mode != ClickSettings::off;
        start.repaint();
    }
    bool hearingPrint = false;
    void stopPreview() {
        p.preview.stop();
        hearingPrint = false;
        sound.tick(-1);
    }
    bool allParts = false;
    Source extra;
    std::unique_ptr<FileChooser> chooser;
    TooltipWindow tips{this};
    Wordmark wordmark;
    hba::host::StudioAboutPage about{aboutConfig()};
    void showAbout() {
        about.open();
        refresh();
    }
    String status = "Choose a lane, then drop music on A or load the example.", receipt;
    bool problem = false;
    int midiTick = -1;
    bool reportedOverflow = false, clockWarning = false;
    int page = 0;
    Route plan;
    InstrumentSound::Use printUse = InstrumentSound::Use::none;
    Listen listening = Listen::context;
    Activity activity;
    TopBar top;
    Arrangement arrangement{view, page};
    RollView rollView;
    Transport transport{view, rollView.roll};
    Composer composer{view, plan, allParts, p.recovered, receipt};
    StatusLine statusLine{status, problem, recording};
    TextButton &fresh = top.fresh, &open = top.open, &save = top.save, &undo = top.undo, &redo = top.redo,
               &account = top.account, &routing = top.routing;
    TextEditor &tempo = top.tempo, &meter = top.meter;
    ComboBox& destination = top.destination;
    Arrangement::Row (&rows)[maxLanes] = arrangement.rows;
    TextButton &earlier = arrangement.earlier, &later = arrangement.later, &prev = arrangement.prev,
               &next = arrangement.next, &addPart = arrangement.addPart, &example = arrangement.example;
    VoiceMenu& voice = partPanel.voice;
    KitLink& kitLink = transport.kitLink;
    TextButton &checkKeys = transport.checkKeys, &rewind = transport.rewind, &loop = transport.loop,
               &play = transport.play, &takeLeft = transport.takeLeft, &takeRight = transport.takeRight,
               &promote = transport.promote, &join = transport.join, &clear = transport.clear;
    TextButton (&scopes)[4] = transport.scopes;
    TextEditor& title = transport.title;
    ExportButton &exportMidi = transport.exportMidi, &bandMidiButton = top.allMidi;
    Roll& roll = rollView.roll;
    InstrumentSound& sound = rollView.sound;
    TextButton& prints = sound.prints;
    ComboBox &division = composer.division, &reference = composer.reference;
    TextButton (&patterns)[3] = composer.patterns;
    Composer::ModeButton (&modes)[7] = composer.modes;
    TextButton &idea = composer.idea, &pick = composer.pick, &requestAudio = composer.requestAudio,
               &again = composer.again, &generate = composer.generate;
    ToggleButton& review = composer.review;
    TextEditor &bars = composer.bars, &brief = composer.brief;
    // The editor's controls, with each zone's own in place of the zone.
    std::vector<Component*> controls() const {
        std::vector<Component*> all;
        for (auto* child : getChildren())
            if (dynamic_cast<Zone*>(child))
                all.insert(all.end(), child->getChildren().begin(), child->getChildren().end());
            else if (!popover.holds(child))
                all.push_back(child);
        return all;
    }
    // Moves a control between the first screen, which has its own scale, and the editor or one of its zones.
    void hold(Component& c, Component& parent) {
        if (c.getParentComponent() == &parent)
            return;
        parent.addChildComponent(c);
        c.setTransform(&parent == &start ? AffineTransform{} : designScale());
    }
    Song submitted;
    struct Previous {
        Generation request;
        Song result;
    };
    std::optional<Previous> previous;
    struct AudioList {
        String text;
        double duration = 0;
    };
    static AudioList audioList(const Song& song, const Route& r) {
        AudioList list;
        if (!r.issue.empty())
            return list;
        for (auto& item : r.audio) {
            const auto& c = item.source;
            list.duration += item.seconds();
            String use = item.extra                  ? "Extra recording"
                         : !c->sound                 ? "Source audio"
                         : c->use == SoundUse::last  ? "Last bar"
                         : c->sound->bars == c->bars ? "Full print"
                                                     : "One-bar example";
            list.text += String(item.lane + 1) + "   " + String(song.lanes[item.lane].name) + "   /   " +
                         slotName(item.slot) + "      " + use + "   /   " +
                         (item.audio().right.empty() ? "Mono" : "Stereo") + "   /   " + String(item.seconds(), 2) +
                         " s\n";
        }
        return list;
    }
    bool bandRequest() const { return allParts && view.mode != Mode::vary; }
    bool canRepeat() const {
        if (!previous || previous->request.band != bandRequest() || previous->request.extra != extra)
            return false;
        auto expected = previous->result;
        if (expected.count() != view.count())
            return false;
        auto targets = route(previous->request.origin, previous->request.band, extra);
        if (!targets.includes(view.focus))
            return false;
        for (int i : targets.targets) {
            if (view.lanes[i].takes.size() + (view.mode == Mode::vary ? variationCount : 1) > takeLimit)
                return false;
            expected.lanes[i].pick = view.lanes[i].pick;
        }
        expected.focus = view.focus;
        expected.send = view.send;
        for (int i = 0; i < view.count(); ++i) {
            expected.lanes[i].bendRange = view.lanes[i].bendRange;
            if (view.mode != Mode::vary)
                expected.lanes[i].kit = view.lanes[i].kit;
        }
        return expected == view;
    }
    bool singleContinuation() const { return view.mode == Mode::continuation && !bandRequest(); }
    struct Requests {
        Generation main;
        std::optional<Generation> other;
    };
    // In Continue, the main request writes after the selected clip and the other writes another take of the step
    // that made it, from the clip it followed. A bridge's step needs its landing, which Continue does not write.
    Requests requests(const Song& song) const {
        Requests actions{{song, bandRequest(), extra}, {}};
        if (singleContinuation()) {
            const auto& lane = song.lane();
            const int before = lane.follows(lane.pick);
            if (before != standalone && !lane.lands(lane.pick) && !p.recovered) {
                actions.other = actions.main;
                auto& retry = actions.other->origin.lane();
                retry.pick = before;
                if (retry.selected() == extra)
                    actions.other->extra.reset();
            }
        } else if (!p.recovered && canRepeat())
            actions.other = previous->request;
        return actions;
    }
    static int restoredPage(const Song& song) {
        auto& lane = song.lane();
        if (song.mode == Mode::vary)
            return std::clamp(lane.pick - 2, 0, std::max(0, int(lane.takes.size()) - 4));
        return std::max(0, lane.pick - 5);
    }
    static constexpr hba::ui::EditorDesign design{designWidth, designHeight};
    bool busy() const { return bool(p.running) || p.capture.state() != State::idle; }
    void add(Component& c, String id, int x, int y, int w, int h = 28) {
        c.setName(id);
        c.setComponentID(id);
        addAndMakeVisible(c);
        c.setBounds(x, y, w, h);
    }
    void tell(String message, bool error = false) {
        status = message;
        setDescription(message);
        problem = error;
        repaint();
    }
    template <class F> void guard(F fn) {
        try {
            fn();
        } catch (const std::exception& error) {
            tell(String::fromUTF8(error.what()), true);
        }
        refresh();
    }
    bool syncOutput(Song& song) {
        try {
            p.syncOutput(song);
            return true;
        } catch (const std::exception& error) {
            song.send = Send::off;
            tell("MIDI out stopped. " + String(error.what()), true);
            return false;
        }
    }
    bool commit(Song song, String message = {}, bool captured = false, const Song* expected = nullptr) {
        song.checkSize();
        stopPreview();
        bool sent;
        {
            std::lock_guard lock(p.stateLock);
            if (expected && *expected != p.book.get())
                throw Error("Project changed. Kept the newer session.");
            if (captured && p.captureRevision != p.stateRevision)
                throw Error("Project changed during recording. Kept the restored project.");
            sent = syncOutput(song);
            p.book.push(std::move(song));
        }
        p.updateHostDisplay(AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
        if (sent && message.isNotEmpty())
            tell(message);
        auto l = p.book.get().lane();
        if (l.pick >= 2)
            page = std::clamp(page, l.pick - 5, l.pick - 2);
        refresh();
        return sent;
    }
    template <class F> bool change(F fn) {
        if (busy())
            return false;
        bool sent = false;
        guard([&] {
            auto s = view;
            fn(s);
            sent = commit(std::move(s), {}, false, &view);
        });
        return sent;
    }
    // A kit becomes the one new drum parts take once a part plays it: a change the project refused chose nothing.
    void remember(int item) {
        const auto kit = itemKit(item);
        const auto song = p.book.get();
        if (kit && std::ranges::any_of(song.lanes,
                                       [&](const Lane& l) { return l.voice == Voice::drums && l.kit.kit == *kit; }))
            p.lastKit.set(*kit);
    }
    void choose(int i, int slot) {
        if (busy())
            return;
        int resume = hearingPrint ? -1 : p.preview.position.load();
        stopPreview();
        bool sent = true;
        {
            std::lock_guard lock(p.stateLock);
            if (p.book.get() != view)
                return;
            p.book.select(i, slot);
            auto s = p.book.get();
            if (listening == Listen::context)
                listening = s.lane().context(slot).size() > 1 ? Listen::context : Listen::clip;
            sent = syncOutput(s);
            if (!sent)
                p.book.push(std::move(s));
        }
        if (slot >= 2)
            page = std::clamp(page, slot - 5, slot - 2);
        refresh();
        if (!sent) {
            p.updateHostDisplay(AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
            return;
        }
        if (resume >= 0 && !roll.sections().empty()) {
            seek(resume % roll.ticks());
            return;
        }
        tell(slot == 0   ? "A feeds Continue, Bridge and Transcribe. Drop a file or import music here."
             : slot == 1 ? "B is the landing for Bridge. Load the phrase that should follow the gap."
                         : "Drag this take directly to your DAW. Select notes in the roll to edit them.");
    }
    void identify() {
        if (!p.account->status().canSend()) {
            sheet.open(accountSheet, view);
            return;
        }
        auto clip = view.lane().selected();
        if (!clip || clip->audio.empty())
            return;
        double seconds = clip->audio.size() / clip->sampleRate;
        identifySheet.open(view, dollars(Usage{int(500 + 230 * seconds), 0, 0, 700}.usd()));
    }
    void wireRows() {
        for (int i = 0; i < maxLanes; ++i) {
            auto& row = rows[i];
            row.title.onClick = [this, i] { openPart(i); };
            row.mute.onClick = [this, i] { change([&](Song& s) { s.lanes[i].mute = !s.lanes[i].mute; }); };
            row.solo.onClick = [this, i] { change([&](Song& s) { s.lanes[i].solo = !s.lanes[i].solo; }); };
            for (int j = 0; j < 6; ++j) {
                row.cells[j].onClick = [this, i, j] {
                    int slot = index(j);
                    if (p.capture.state() != State::idle)
                        cancelRecording();
                    else if (slot < 2 && !view.lanes[i].at(slot))
                        openWays(i, slot);
                    else if (slot >= 2 && !view.lanes[i].at(slot)) {
                        change([&](Song& s) {
                            s.focus = i;
                            if (!s.lane().selected())
                                s.mode = Mode::part;
                            listening = Listen::clip;
                        });
                        tell("Write a new " + String(view.lane().name) +
                             " take. Choose its length and describe your idea.");
                        brief.grabKeyboardFocus();
                    } else
                        choose(i, slot);
                };
                row.cells[j].drag = [this, i, j] { dragMidiFile(&rows[i].cells[j], i, index(j)); };
                row.cells[j].menu = [this, i, j] { return clipMenu(i, index(j)); };
            }
        }
    }
    static Rectangle<int> margin() { return {8, 8, designWidth - 16, designHeight - 16}; }
    // A part's name opens its settings beside its row, over the clips and below the song's row.
    void openPart(int i) {
        if (busy())
            return;
        choose(i, view.lanes[size_t(i)].pick);
        if (view.focus != i)
            return;
        popped = Pop::part;
        partPanel.reset();
        partPanel.show(view);
        const auto row = arrangement.partOf(i);
        const auto beside = margin().withLeft(row.getRight() - 12).withTop(arrangement.at({}).getY());
        popover.open(partPanel, *this, rows[i].title, row, beside, designScale());
    }
    // An empty source or landing cell offers the ways music gets in, and what comes in fills that cell.
    void openWays(int i, int slot) {
        if (busy())
            return;
        choose(i, slot);
        if (view.focus != i || view.lane().pick != slot)
            return;
        popped = Pop::cell;
        cellLane = i;
        cellSlot = slot;
        cellWays.show(recording, view.count());
        auto& cell = rows[i].cells[slot];
        popover.open(cellWays, *this, cell, cell.getBounds(), margin(), designScale());
    }
    // The first screen and an empty cell hand over what was chosen the same way: a recording into the selected cell,
    // or files into it.
    void enter(const WaysIn& ways, bool many) {
        if (p.capture.state() != State::idle) {
            cancelRecording();
            return;
        }
        popover.close();
        if (ways.path == InputPath::file)
            browse(false);
        else
            record(ways.bars(), ways.path == InputPath::audio, many);
    }
    bool capturing(int lane, int slot) const {
        return recording.active() && slot == p.captureSlot && (lane == p.captureLane || p.capture.multichannel());
    }
    // While a recording waits or runs, the cells it fills show it and stop it.
    void showCapture() {
        for (int i = arrangement.first(); i < arrangement.last(); ++i)
            for (int j = 0; j < 6; ++j)
                if (capturing(i, index(j))) {
                    rows[i].cells[j].setEnabled(true);
                    recording.button(rows[i].cells[j], true);
                }
    }

  public:
    explicit Editor(Processor& owner) : AudioProcessorEditor(owner), p(owner) {
        setLookAndFeel(&style);
        // Each band starts after the gap below the one above it, and the roll takes the height the others leave.
        struct Band {
            Zone* zone;
            int gap, height;
        };
        const Band bands[]{{&top, 12, 28},     {&arrangement, 12, 238}, {&transport, 9, 79}, {&rollView, 0, 0},
                           {&composer, 0, 200}, {&statusLine, 1, 37}};
        int left = designHeight;
        for (auto band : bands)
            left -= band.gap + band.height;
        int y = 0;
        for (auto [zone, gap, height] : bands) {
            const int h = zone == &rollView ? left : height;
            zone->setBand({0, y + gap, designWidth, h});
            addAndMakeVisible(zone);
            y += gap + h;
        }
        // The popover's contents take the editor's look before their text goes in.
        partPanel.setLookAndFeel(&style);
        cellWays.setLookAndFeel(&style);
        if (p.book.get().lane().selected())
            status = "Select a take to compare it. Drag a MIDI clip to the DAW or click its export button to save.";

        fresh.onClick = [this] {
            start.clip.reset();
            p.skipWelcome = false;
            allParts = false;
            previous.reset();
            extra.reset();
            receipt.clear();
            commit(newSong(p.lastKit.get()), "Empty project. Undo restores the previous arrangement.");
        };
        open.onClick = [this] { browse(true); };
        save.onClick = [this] { guard([this] { write(saveSong(view), "Session", ".afterbar"); }); };
        example.onClick = [this] {
            listening = Listen::context;
            commit(withKit(exampleSong(), p.lastKit.get()),
                   "Example loaded. Play the Chain to hear the seven-bar bridge, or the Mix.");
        };
        undo.onClick = [this] { history(false); };
        redo.onClick = [this] { history(true); };
        account.onClick = [this] { sheet.open(accountSheet, view); };
        earlier.onClick = [this] {
            auto i = arrangement.first() - 5;
            choose(i, view.lanes[i].pick);
        };
        later.onClick = [this] {
            auto i = arrangement.first() + 5;
            choose(i, view.lanes[i].pick);
        };
        prev.onClick = [this] {
            --page;
            refresh();
        };
        next.onClick = [this] {
            ++page;
            refresh();
        };
        wireRows();
        addPart.onClick = [this] {
            allParts = false;
            listening = Listen::mix;
            const bool added = change([](Song& s) {
                s.addPart("Part " + std::to_string(s.count() + 1), Voice::poly);
                s.focus = s.count() - 1;
                s.mode = Mode::part;
            });
            if (added) {
                tell("Name the new part and choose its voice. Undo removes it.");
                openPart(view.focus);
            }
        };
        destination.onChange = [this] {
            auto mode = Send(destination.getSelectedId() - 1);
            change([&](Song& s) {
                s.send = mode;
                tell(mode == Send::off     ? "MIDI output off."
                     : p.standaloneApp()   ? guides[standaloneGuide].output
                     : mode == Send::focus ? guides[p.guide].output
                                           : guides[p.guide].tracks);
            });
        };
        routing.onClick = [this] { routingSheet.help(p.guide); };
        kitLink.onClick = [this] {
            openPart(view.focus);
            if (popover.isOpen())
                voice.showPopup();
        };
        checkKeys.onClick = [this] { sheet.open(keysSheet, view); };
        for (int i = 0; i < 3; ++i) {
            auto name = StringArray{"Up", "Down", "Bounce"}[i];
            patterns[i].onClick = [this, i, name] {
                change([&](Song& s) {
                    const auto& from = s.lanes.at(s.lane().arpSource);
                    auto source = from.selected();
                    if (!source)
                        throw Error("Select MIDI on " + from.name + " first.");
                    auto part =
                        arpeggiate(*source, Arp(i), std::array{240, 480, 320, 120}[division.getSelectedItemIndex()]);
                    auto& l = s.lane();
                    l.add(std::move(part), (name + " " + division.getText()).toStdString(),
                          "Try a different rate or invert the direction.", 0, standalone);
                    if (!l.a)
                        l.a = l.selected();
                    listening = Listen::mix;
                    tell("Arp written locally from the selected chords. Play the Mix to compare. No API call.");
                });
            };
        }
        takeLeft.onClick = [this] { choose(view.focus, view.lane().pick - 1); };
        takeRight.onClick = [this] { choose(view.focus, std::max(2, view.lane().pick + 1)); };
        title.onTextChange = [this] { typed(); };
        // Each field is its own undo step: a tempo typed and then a meter are two.
        tempo.onTextChange = [this] { typed(2); };
        meter.onTextChange = [this] { typed(3); };
        partPanel.renamed = [this](int part, String name) {
            change([&](Song& s) {
                if (part < s.count())
                    s.lanes[size_t(part)].name = name.toStdString();
            });
        };
        partPanel.finished = [this] {
            popover.close();
            popover.giveBack();
        };
        partPanel.channel.onChange = [this] {
            change([&](Song& s) { s.lane().channel = partPanel.channel.getSelectedId(); });
        };
        partPanel.arp.onChange = [this] {
            const int source = partPanel.arp.getSelectedId() - 2;
            change([&](Song& s) {
                auto& l = s.lane();
                l.arpSource = source;
                if (source >= 0)
                    useVoice(l, voiceItem(Voice::mono, l.kit.kit));
            });
        };
        partPanel.removing = [this] {
            popover.close();
            allParts = false;
            listening = Listen::mix;
            if (change([](Song& s) { s.removePart(s.focus); }))
                tell("Part removed. Undo restores it with its takes.");
        };
        partPanel.bend.onChange = [this] {
            change([&](Song& s) {
                s.lane().bendRange = partPanel.bend.getSelectedId();
                tell(String::fromUTF8("Set the receiving instrument to ±") + String(s.lane().bendRange) +
                     " semitones. MIDI files and host output use this range.");
            });
        };
        for (int k = 0; k < 4; ++k)
            std::array<Button*, 4>{&promote, &join, &clear, &exportMidi}[size_t(k)]->onClick = [this, k] {
                clipCommands().at(size_t(k)).run();
            };
        voice.customKeys = [this] {
            popover.close();
            sheet.open(keysSheet, view);
        };
        voice.onChange = [this] {
            const int item = voice.getSelectedId();
            change([&](Song& s) {
                useVoice(s.lane(), item);
                if (itemKit(item))
                    tell(String(s.lane().name) + " sends " + keysName(s.lane()) +
                         " on MIDI out, clip drag and export.");
            });
            remember(item);
        };
        rewind.onClick = [this] { seek(0); };
        loop.onClick = [this] { p.preview.looping = loop.getToggleState(); };
        loop.setToggleState(p.preview.looping, dontSendNotification);
        play.onClick = [this] { listen(listening); };
        for (int i = 0; i < 4; ++i)
            scopes[i].onClick = [this, i] { scope(Listen(i)); };
        prints.onClick = [this] {
            guard([&] {
                bool enable = !prints.getToggleState();
                int tick = p.preview.position.load();
                if (!hearingPrint && tick >= 0)
                    startPreview(roll.sections(), listening, tick, enable);
                prints.setToggleState(enable, dontSendNotification);
                tell(enable ? "Previewing full-length prints. Audio sharing stays as set on each clip."
                            : "Previewing MIDI with guide sounds. Audio sharing stays as set on each clip.");
            });
        };
        bandMidiButton.onClick = [this] { exportFile(true); };
        exportMidi.drag = [this] { dragMidiFile(&exportMidi, view.focus, view.lane().pick); };
        bandMidiButton.drag = [this] { dragMidiFile(&bandMidiButton, -1, 0); };
        sound.record.onClick = [this] {
            stopPreview();
            p.monitor.clear();
            printSheet.open(view, p.standaloneApp() ? standaloneGuide : p.guide);
        };
        printSheet.dragClip.drag = [this] {
            if (sheet.showing(printSheet) && !sheet.stale(p.book.get()))
                dragMidiFile(&printSheet.dragClip, view.focus, view.lane().pick);
            else
                refresh();
        };
        printSheet.dragClip.onClick = [this] {
            if (sheet.showing(printSheet) && !sheet.stale(p.book.get()))
                exportFile(false);
            else
                refresh();
        };
        printSheet.print = [this](const Song& original, int bars) {
            if (original != p.book.get()) {
                tell("The selection changed. Reopen Print sound for the current clip.", true);
                return;
            }
            record(bars, true, false, true);
        };
        sound.load.onClick = [this] {
            chooser = std::make_unique<FileChooser>(
                "Pair a WAV with " + String(view.lane().name) + " " + slotName(view.lane().pick), File{}, "*.wav");
            chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                                 [this, original = view](auto& dialog) {
                                     auto file = dialog.getResult();
                                     if (file != File{})
                                         guard([&] { attachWav(file, original); });
                                 });
        };
        sound.remove.onClick = [this] {
            change([&](Song& s) {
                s.lane().setSound({}, SoundUse::local);
                tell("Sound detached. Your MIDI is unchanged. Undo restores the recording.");
            });
        };
        sound.choose = [this](SoundUse use) {
            change([&](Song& s) {
                auto& l = s.lane();
                l.setSound(l.selected()->sound, use);
                tell(use == SoundUse::local ? "Local only. This print stays out of requests."
                                            : "When these notes are used to compose, the chosen audio goes with them. "
                                              "Check the request before generating.");
            });
        };
        sound.hear.onClick = [this] {
            guard([&] {
                if (hearingPrint) {
                    stopPreview();
                    tell("Print stopped.");
                    return;
                }
                auto c = view.lane().selected();
                int first = c->use == SoundUse::last ? (c->bars - 1) * c->grid.ticks() : 0;
                p.preview.start(Timeline{{c->sound, 0, view.focus, view.lane().pick}}, p.sampleRate.load(), first,
                                true);
                hearingPrint = true;
                sound.tick(first);
                tell(first ? "Playing the final bar of the print." : "Playing the instrument print.");
            });
        };
        roll.seek = [this](int tick) { seek(tick); };
        roll.describe = [this](String msg) { tell(msg); };
        roll.edit = [this](int n, int t, int d, int v) { adjust(n, t, d, v); };
        idea.onClick = [this] {
            change([](Song& s) {
                auto& l = s.lane();
                s.brief = l.takes[l.pick - 2].idea;
            });
        };
        pick.onClick = [this] {
            stopPreview();
            pickerSheet.open(view, prints.getToggleState());
        };
        for (int i = 0; i < int(std::size(modes)); ++i)
            modes[i].onClick = [this, i] {
                change([&](Song& s) {
                    if (s.mode != Mode::transcribe && s.mode != Mode::extract && s.mode != Mode::vary)
                        s.bars = barCount();
                    s.mode = Mode(i);
                });
            };
        composer.part.onChange = [this] {
            allParts = composer.part.getSelectedId() == 2;
            refresh();
        };
        composer.clip.onChange = [this] {
            if (const int slot = composer.clip.getSelectedId() - 1; slot >= 0 && slot != view.lane().pick)
                choose(view.focus, slot);
        };
        composer.split.onClick = [this] { identify(); };
        reference.onChange = [this] {
            int id = reference.getSelectedId() - 2;
            extra = id < 0 ? Source{} : view.lanes.at(id / 2).at(id % 2);
            refresh();
        };
        bars.onTextChange = [this] { typed(); };
        review.onClick = [this] { refresh(); };
        brief.onTextChange = [this] { typed(); };
        requestAudio.onClick = [this] { audioSheet.open(view, requestAudio.getDescription(), plan); };
        again.onClick = [this] {
            if (!p.recovered) {
                run(false, true);
                return;
            }
            guard([&] {
                auto saved = *p.recovered;
                if (commit(saved, "Paid result restored. Undo returns to the previous project.", false, &view)) {
                    p.recovered.reset();
                    receipt = saved.receipt;
                }
            });
        };

        generate.onClick = [this] { run(); };
        add(start, "First phrase", 0, 0, 1192, 820);
        start.setVisible(false);
        if (start.standalone) {
            start.path = InputPath::file;
            for (auto* ways : {&start.ways, &cellWays.ways})
                ways->click.onChange = ways->lead.onChange = [this, ways] {
                    ClickSettings settings{ClickSettings::Mode(ways->click.getSelectedId() - 1),
                                           ways->lead.getSelectedId() - 1};
                    if (settings.valid())
                        p.click.settings = settings;
                    showClick();
                };
        }
        cellWays.ways.changed = [this] { cellWays.show(recording, view.count()); };
        cellWays.ways.go = [this] { enter(cellWays.ways, cellWays.many()); };
        start.routing.onClick = routing.onClick;
        routingSheet.tryExample = [this] { example.onClick(); };
        routingSheet.selectHost = [this](int index) {
            p.guide = index;
            tell("Routing hints for " + String(guides[index].host) + ".");
        };
        keysSheet.assign = [this](const Song& origin, const drums::Map& map) {
            if (origin != p.book.get()) {
                tell("The project changed. Reopen Custom keys for the current part.", true);
                return;
            }
            change([&](Song& s) {
                s.lane().kit = map;
                tell("Custom keys applied to " + String(s.lane().name) + ". MIDI out and files send " +
                     keysName(s.lane()) + ".");
            });
        };
        start.changed = [this] {
            problem = false;
            refresh();
        };
        start.ways.go = [this] { enter(start.ways, false); };
        start.play.onClick = [this] { listen(Listen::clip); };
        start.identify.onClick = [this] {
            if (p.running)
                run(true);
            else {
                stopPreview();
                identify();
            }
        };
        start.use.onClick = [this] {
            auto title = start.name.getText().trim();
            if (title.isEmpty()) {
                tell("Enter a part name first.", true);
                refresh();
                return;
            }
            auto s = view;
            s.lane().name = title.toStdString();
            const int item = start.voice.getSelectedId();
            useVoice(s.lane(), item);
            auto& lane = s.lane();
            const bool kit = lane.voice == Voice::drums;
            if (kit)
                lane.channel = 10;
            else if (lane.channel == 10)
                lane.channel = 1;
            std::string kitNote;
            if (auto read = lane.readThroughKit(0); !read.empty())
                kitNote = " " + read;
            start.clip.reset();
            p.skipWelcome = true;
            bool midi = lane.selected() && !lane.selected()->notes.empty();
            commit(std::move(s), String(midi ? "MIDI ready. Drop a WAV below the notes or choose Print sound to add "
                                               "instrument tone before generating."
                                             : "Source ready in A. Check the request and estimate before generating.") +
                                     String::fromUTF8(kitNote.c_str()));
            remember(item);
        };
        start.again.onClick = [this] {
            stopPreview();
            start.clip.reset();
            problem = false;
            history(false);
        };
        start.wire(
            [this] {
                p.skipWelcome = true;
                refresh();
            },
            open.onClick, account.onClick, example.onClick);
        add(activity, "Activity", 22, 698, 904, 48);
        add(sheet, "Panel", 0, 0, 1192, 820);
        sheet.setVisible(false);
        sheet.changed = [this] { refresh(); };
        // The account answers in its own time, so only what shows it follows: a refresh then would write the project
        // back over a field the player is typing in.
        sheet.linked = [this] {
            link();
            if (start.isVisible())
                start.sync(p.account->status().connected(), bool(p.running), problem ? status : String{});
        };
        pickerSheet.save = [this](const Song& original, Clip clip) {
            guard([&] {
                auto s = original;
                auto& l = s.lane();
                int from = l.pick >= 2 ? l.takes[l.pick - 2].from : standalone;
                bool landing = l.lands(l.pick);
                l.add(std::move(clip), "My cut", {}, 0, from, landing);
                listening = Listen::mix;
                commit(std::move(s), "Saved a new take. All source bars are intact. No request sent.", false,
                       &original);
            });
        };
        audioSheet.suggest = [this](const Song& original, String direction) {
            guard([&] {
                auto s = original;
                s.brief = (String(s.brief).trimEnd() + " " + direction).trimStart().toStdString();
                commit(std::move(s), "Added to your brief. Edit or undo before generating. No request sent.", false,
                       &original);
            });
        };
        accountSheet.view.told = [this](String message) { tell(message); };
        reviewSheet.use = [this](Song s) {
            guard([&] {
                allParts = false;
                listening = Listen::clip;
                const bool single = s.mode == Mode::transcribe;
                if (single)
                    start.clip.reset();
                commit(withKit(std::move(s), p.lastKit.get()),
                       single ? "Recording ready in A. Choose Transcribe to create a MIDI take."
                              : "Check the suggested parts. Mute any you want to leave out.",
                       false, &submitted);
            });
        };
        identifySheet.analyse = [this] { run(true); };
        addAndMakeVisible(wordmark);
        wordmark.onClick = [this] { showAbout(); };
        start.wordmark.onClick = [this] { showAbout(); };
        addChildComponent(about);
        about.onClosed = [this] {
            refresh();
            if (sheet.isVisible())
                sheet.grabKeyboardFocus();
            else if (auto& mark = start.isVisible() ? start.wordmark : wordmark; mark.isEnabled() && mark.isShowing())
                mark.grabKeyboardFocus();
        };
        view = p.book.get();
        receipt = view.receipt;
        p.notifyEditor = [this] { finishRequest(); };
        p.account->look();
        if (p.running)
            activity.follow(p.running);
        page = restoredPage(view);
        if (view.mode == Mode::vary)
            listening = Listen::mix;
        refresh();
        setResizable(true, true);
        getConstrainer()->setFixedAspectRatio(double(design.extent.width) / design.extent.height);
        setResizeLimits(834, 574, 2384, 1640);
        // Every zone starts at the editor's top-left corner, so what lies over the zones or above them is put first by
        // its own order rather than by where it sits.
        for (auto* c : getChildren())
            if (c->isAlwaysOnTop() || c == &start || c == &sheet || c == &about || c == &wordmark)
                c->setExplicitFocusOrder(1);
        int percent = 100;
        if (auto* display = Desktop::getInstance().getDisplays().getPrimaryDisplay())
            percent = hba::ui::openingPercent(
                design.extent, {int(display->userBounds.getWidth()), int(display->userBounds.getHeight())});
        auto extent = hba::ui::scaledExtent(design.extent, percent / 100.);
        setSize(extent.width, extent.height);
        if (p.completed)
            finishRequest();
        startTimerHz(24);
    }
    ~Editor() override {
        p.monitor.enabled = false;
        stopTimer();
        p.notifyEditor = {};
        stopPreview();
        popover.close();
        partPanel.setLookAndFeel(nullptr);
        cellWays.setLookAndFeel(nullptr);
        setLookAndFeel(nullptr);
    }
    AffineTransform designScale() const {
        return AffineTransform::scale(float(getWidth()) / design.extent.width,
                                      float(getHeight()) / design.extent.height);
    }
    void resized() override {
        if (!getWidth() || !getHeight())
            return;
        for (auto* child : getChildren())
            if (dynamic_cast<Zone*>(child))
                child->setBounds(getLocalBounds());
            else if (child->getComponentID().isNotEmpty() && child != &about)
                child->setTransform(designScale());
        popover.rescale(designScale());
        about.setBounds(getLocalBounds());
    }
    void paintOverChildren(Graphics& g) override {
        if (start.isVisible() || about.isVisible())
            return;
        if (recording.active() && !sheet.isVisible() && p.captureLane < view.count()) {
            g.addTransform(designScale());
            int slot = p.captureSlot;
            bool many = p.capture.multichannel();
            for (int i = arrangement.first(); i < arrangement.last(); ++i)
                if (many || i == p.captureLane)
                    for (int j = 0; j < 6; ++j)
                        if (index(j) == slot)
                            recording.paint(g, rows[i].cells[j].getBounds(), p.printTarget ? "Print" : slotName(slot),
                                            i);
            auto name = many ? String("MIDI inputs") : String(view.lanes[p.captureLane].name);
            recording.paint(g, roll.getBounds(),
                            (p.printTarget ? "Print   /   " + name : name) + "   /   " + slotName(slot));
            g.setColour(paper);
            auto timeBox = transport.at(transport.counter());
            g.fillRoundedRectangle(timeBox.toFloat(), 4);
            label(g,
                  recording.live      ? recording.timeLeft()
                  : p.standaloneApp() ? recording.waiting()
                                      : String("Waiting for downbeat"),
                  timeBox, 16, recording.colour(), true, Justification::centred);
            if (recording.live) {
                g.setColour(recording.colour());
                g.fillRect(float(timeBox.getX() + 3), float(timeBox.getBottom() + 3),
                           (timeBox.getWidth() - 6) * recording.trace.progress(), 2.f);
                // The song's clock gives way to the one being recorded to.
                auto grid = recording.trace.grid;
                auto clock = tempo.getBounds().getUnion(meter.getBounds()).expanded(2);
                g.setColour(ground);
                g.fillRect(clock);
                label(g, String(grid.bpm) + " BPM   /   " + String(grid.numerator) + "/" + String(grid.denominator),
                      clock, 14, ink, true, Justification::centred);
            }
            auto state = transport.at({22, 40, 1148, 37});
            g.setColour(ground);
            g.fillRect(state);
            label(g,
                  p.printTarget ? (recording.live ? "PRINTING" : "PRINT ARMED")
                                : (recording.live ? "RECORDING" : "ARMED"),
                  state.withWidth(118), 15, recording.colour(), true);
            label(g,
                  p.printTarget    ? "Recording instrument audio only. MIDI stays intact. Esc cancels."
                  : recording.live ? recording.guidance()
                                   : "Click the armed cell or press Esc to cancel and keep the current clip.",
                  state.withX(146).withWidth(630), 15, ink);
            label(g,
                  String(recording.trace.bars) + (recording.trace.bars == 1 ? " bar" : " bars") +
                      (recording.trace.audio ? "   /   Audio" : "   /   MIDI"),
                  state.withX(851).withWidth(309), 15, recording.colour(), true, Justification::centredRight);
            return;
        }
        if (!sheet.isVisible() && midiTick >= 0 && view.send != Send::off) {
            Graphics::ScopedSaveState save(g);
            g.addTransform(designScale());
            g.excludeClipRegion(popover.covers());
            for (int i = arrangement.first(); i < arrangement.last(); ++i) {
                auto& lane = view.lanes[i];
                if (view.send == Send::focus ? i != view.focus : !view.audible(i))
                    continue;
                if (!lane.selected() || midiTick >= lane.selected()->ticks())
                    continue;
                int column = lane.pick < 2 ? lane.pick : lane.pick - page;
                if (lane.pick >= 2 && (column < 2 || column >= 6))
                    continue;
                auto rect = rows[i].cells[column].getBounds();
                g.setColour(ink);
                g.fillRect(rect.getX() + 2, rect.getBottom() - 3,
                           (rect.getWidth() - 4) * midiTick / lane.selected()->ticks(), 3);
            }
        }
        if (sheet.isVisible() || roll.playhead < 0)
            return;
        g.addTransform(designScale());
        g.excludeClipRegion(popover.covers());
        for (int i = arrangement.first(); i < arrangement.last(); ++i) {
            auto* part = roll.playing(i);
            if (!part)
                continue;
            float progress = float(roll.playhead - part->offset) / part->clip->ticks();
            int j = part->slot < 2 ? part->slot : part->slot - page;
            if (part->slot >= 2 && (j < 2 || j >= 6))
                continue;
            auto& cell = rows[i].cells[j];
            auto box = cell.getBounds().toFloat();
            g.setColour(ink);
            g.drawRoundedRectangle(box.reduced(.6f), 4, 1.3f);
            float x = box.getX() + 9 + progress * (box.getWidth() - 18);
            g.setColour(cell.focused ? ground : ink);
            g.fillRect(x - 1, box.getY() + 19, 2.f, box.getHeight() - 21);
            g.fillRect(box.getX() + 9, box.getBottom() - 3, x - box.getX() - 9, 2.f);
        }
        g.reduceClipRegion(roll.getBounds());
        g.setOrigin(roll.getPosition());
        roll.marker(g);
    }
    // The drum keys a MIDI file of one lane, or of the band when lane is negative, is written with.
    String keysWritten(int lane) const {
        std::array<bool, maxLanes> in{};
        if (lane >= 0)
            in.at(size_t(lane)) = true;
        else
            for (const auto& part : timeline(view, listening == Listen::song ? Listen::song : Listen::mix))
                in.at(size_t(part.lane)) = true;
        StringArray parts;
        for (int i = 0; i < view.count(); ++i)
            if (const auto& l = view.lanes[size_t(i)]; in[size_t(i)] && l.voice == Voice::drums)
                parts.add(lane < 0 ? String(l.name) + " on " + keysName(l) : keysName(l));
        return parts.isEmpty() ? String{} : " with " + parts.joinIntoString(", ");
    }
    void paint(Graphics& g) override {
        g.fillAll(ground);
        g.addTransform(designScale());
        for (int y : {arrangement.at({}).getY() - 1, transport.at({}).getY() - 1, composer.at({}).getY() + 37,
                      statusLine.at({}).getY() - 1}) {
            g.setColour(line);
            g.fillRect(0, y, design.extent.width, 1);
        }
    }
    bool keyPressed(const KeyPress& k) override {
        if (about.isVisible())
            return about.keyPressed(k);
        if (sheet.isVisible())
            return sheet.keyPressed(k);
        if (!p.standaloneApp() && k.getKeyCode() == KeyPress::spaceKey)
            return false;
        if (k.getKeyCode() == KeyPress::escapeKey && recording.active()) {
            cancelRecording();
            return true;
        }
        if (p.running && k.getKeyCode() == KeyPress::escapeKey) {
            run();
            return true;
        }
        if (busy() && (!p.running || k.getKeyCode() != KeyPress::spaceKey || k.getModifiers().isCommandDown()))
            return false;
        if (start.isVisible() && !k.getModifiers().isCommandDown()) {
            if (!start.clip || k.getKeyCode() != KeyPress::spaceKey)
                return false;
            listen(Listen::clip);
            return true;
        }
        if (k.getModifiers().isCommandDown() && k.getKeyCode() == 'Z') {
            history(k.getModifiers().isShiftDown());
            return true;
        }
        if (k.getTextCharacter() == '[' && takeLeft.isEnabled()) {
            takeLeft.onClick();
            return true;
        }
        if (k.getTextCharacter() == ']' && takeRight.isEnabled()) {
            takeRight.onClick();
            return true;
        }
        if (k.getKeyCode() == KeyPress::spaceKey) {
            if (hearingPrint)
                sound.hear.onClick();
            else
                listen(listening);
            return true;
        }
        return false;
    }
    bool isInterestedInFileDrag(const StringArray& files) override {
        return !sheet.isVisible() && !about.isVisible() && !busy() && files.size() >= 1 && files.size() <= maxLanes;
    }
    void fileDragEnter(const StringArray& files, int, int) override {
        if (start.isVisible() && !start.clip && isInterestedInFileDrag(files)) {
            start.dropping = true;
            start.path = InputPath::file;
            refresh();
        }
    }
    Cell* pairing = nullptr;
    void hoverPrint(Cell* next) {
        if (pairing == next)
            return;
        if (pairing) {
            pairing->pairing = false;
            pairing->repaint();
        }
        pairing = next;
        if (pairing) {
            pairing->pairing = true;
            pairing->repaint();
        }
    }
    std::optional<std::pair<int, int>> printCell(const StringArray& files, int x, int y) const {
        if (start.isVisible() || files.size() != 1 || !File(files[0]).hasFileExtension(".wav"))
            return {};
        for (int i = 0; i < view.count(); ++i)
            for (int j = 0; j < 6; ++j) {
                auto& b = rows[i].cells[j];
                if (b.isVisible() && b.data && !b.data->notes.empty() && b.getBoundsInParent().contains(x, y))
                    return std::pair{i, j};
            }
        return {};
    }
    void fileDragMove(const StringArray& files, int x, int y) override {
        auto cell = printCell(files, x, y);
        hoverPrint(cell ? &rows[cell->first].cells[cell->second] : nullptr);
        const bool hover = sound.isVisible() && sound.pairs() && sound.getBoundsInParent().contains(x, y) &&
                           files.size() == 1 && File(files[0]).hasFileExtension(".wav");
        if (hover != sound.dropping) {
            sound.dropping = hover;
            sound.repaint();
        }
    }
    void fileDragExit(const StringArray&) override {
        hoverPrint(nullptr);
        sound.dropping = false;
        sound.repaint();
        start.dropping = false;
        start.repaint();
    }
    void filesDropped(const StringArray& files, int x, int y) override {
        hoverPrint(nullptr);
        start.dropping = false;
        sound.dropping = false;
        sound.repaint();
        if (!isInterestedInFileDrag(files))
            return;
        guard([&] {
            if (start.isVisible()) {
                if (start.clip && !File(files[0]).hasFileExtension(".afterbar"))
                    throw Error("Use Start over before importing another phrase.");
                start.path = InputPath::file;
                loadFiles(files, 0, 0);
                return;
            }
            if (popover.isOpen() && popped == Pop::cell) {
                popover.close();
                loadFiles(files, files.size() > 1 ? 0 : cellLane, cellSlot);
                return;
            }
            if (auto cell = printCell(files, x, y)) {
                attachWav(File(files[0]), view, cell->first, index(cell->second));
                return;
            }
            if (sound.isVisible() && sound.pairs() && sound.getBoundsInParent().contains(x, y)) {
                if (files.size() != 1 || !File(files[0]).hasFileExtension(".wav"))
                    throw Error("Drop one instrument WAV on the sound strip.");
                attachWav(File(files[0]), view);
                return;
            }
            for (int i = 0; i < view.count(); ++i)
                for (int j = 0; j < 2; ++j)
                    if (rows[i].cells[j].isVisible() && rows[i].cells[j].getBoundsInParent().contains(x, y)) {
                        loadFiles(files, i, j);
                        return;
                    }
            loadFiles(files, files.size() > 1 ? 0 : view.focus, view.lane().pick);
        });
    }

  private:
    int index(int j) const { return j < 2 ? j : j + page; }
    int barCount() const {
        int n = bars.getText().getIntValue();
        if (n < 1 || n > 64)
            throw Error("Set output length to 1 to 64 bars.");
        return n;
    }
    void history(bool redoAction) {
        stopPreview();
        if (redoAction)
            p.book.redo();
        else
            p.book.undo();
        p.updateHostDisplay(AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
        auto restored = p.book.get();
        receipt = restored.receipt;
        auto sent = syncOutput(restored);
        if (!sent)
            p.book.restore(restored);
        page = restoredPage(restored);
        if (restored.mode == Mode::vary)
            listening = Listen::mix;
        if (sent)
            tell(redoAction ? "Redone." : "Undone.");
        refresh();
    }
    void typed(int field = 1) {
        if (busy())
            return;
        std::unique_lock lock(p.stateLock);
        if (p.book.get() != view)
            return;
        auto s = view;
        try {
            s.grid = grid();
        } catch (const Error&) {
            return;
        }
        if (s.mode != Mode::transcribe && s.mode != Mode::extract && s.mode != Mode::vary) {
            int n = bars.getText().getIntValue();
            if (n < 1 || n > 64)
                return;
            s.bars = n;
        }
        s.brief = brief.getText().toStdString();
        auto& l = s.lane();
        if (l.pick >= 2 && title.getText().trim().isNotEmpty())
            l.takes[size_t(l.pick - 2)].name = title.getText().toStdString();
        if (s == view)
            return;
        if (p.standaloneApp() && s.send != Send::off && s.grid != view.grid && !syncOutput(s))
            destination.setSelectedId(1, dontSendNotification);
        view = s;
        updatePlan();
        auto& row = rows[view.focus];
        int j = view.lane().pick - page;
        if (view.lane().pick >= 2 && j >= 2 && j < 6)
            row.cells[j].setButtonText(title.getText());
        p.book.push(s, field, Time::currentTimeMillis());
        lock.unlock();
        if (sound.isVisible())
            sound.display(view.lane(), printUse);
        p.updateHostDisplay(AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
        undo.setEnabled(p.book.canUndo());
        redo.setEnabled(p.book.canRedo());
        repaint();
    }
    void updatePlan() {
        bool band = bandRequest();
        const auto actions = requests(view);
        const auto& origin = actions.main.origin;
        plan = route(origin, band, actions.main.extra);
        composer.offer(actions.main.extra);
        composer.say();
        const bool single = singleContinuation(), twice = review.getToggleState();
        const String dot = String::fromUTF8(" \xc2\xb7 ");
        auto fits = [this](TextButton& b, const String& text) {
            return GlyphArrangement::getStringWidth(style.getTextButtonFont(b, b.getHeight()), text) <=
                   float(b.getWidth() - 12);
        };
        auto audio = audioList(origin, plan);
        Route secondary;
        if (actions.other)
            secondary = route(actions.other->origin, band, actions.other->extra);
        const bool available = actions.other && secondary.issue.empty();
        const String price =
            available ? dot + dollars(forecast(actions.other->origin, band, twice, actions.other->extra)) : String{};
        const int before = actions.other ? actions.other->origin.lane().pick : standalone;
        const String retry = "Another after " + slotName(before);
        String other = single ? retry : String("Regenerate");
        if (single && !fits(again, other + price))
            other = "Another after " + stepName(before);
        const auto selected = view.lane().selected();
        printUse = plan.issue.empty() && plan.sends(view.focus, selected) ? InstrumentSound::Use::main
                                                                          : InstrumentSound::Use::none;
        const auto prior = available ? audioList(actions.other->origin, secondary) : AudioList{};
        const bool differs = available && prior.text != audio.text;
        if (!single && differs && prior.duration > 0)
            other = "Regen + audio";
        again.setVisible(!start.isVisible() && (!single || actions.other || p.recovered));
        again.setEnabled(!busy() && (available || p.recovered.has_value()));
        again.setTooltip(p.recovered ? "Open the paid result with its source project. Undo returns here. No charge."
                         : !secondary.issue.empty() ? String(secondary.issue)
                         : single ? "Another paid take of this step, written after " + slotName(before) +
                                        " with the current brief. Compare with [ and ]."
                                  : "Another paid take from the same input and brief. Compare with [ and ].");
        again.setButtonText(available       ? other + price
                            : p.recovered   ? "Recover take"
                            : actions.other ? other
                                            : "Regenerate");
        again.setTitle(single && actions.other && !p.recovered ? retry + price : again.getButtonText());
        again.setColour(TextButton::textColourOffId, hues[view.focus]);
        bool hasAudio = audio.text.isNotEmpty() || prior.text.isNotEmpty();
        requestAudio.setVisible(hasAudio && !start.isVisible());
        const String primary = composer.action();
        if (hasAudio) {
            String lines = (single ? primary : String("GENERATE")) + "\n" +
                           (!plan.issue.empty()    ? String(plan.issue)
                            : audio.text.isEmpty() ? String("No audio\n")
                                                   : audio.text);
            if (differs)
                lines += "\n" + (single ? retry : String("REGENERATE    /    Original request")) + "\n" +
                         (prior.text.isEmpty() ? String("No audio\n") : prior.text);
            const bool mapped = std::any_of(plan.audio.begin(), plan.audio.end(),
                                            [&](auto& a) { return mapsSpace(*a.source, view.mode, a.extra); });
            requestAudio.setButtonText(audio.text.isEmpty()
                                           ? (single ? "Another audio" : "Regen audio")
                                           : (mapped ? String("Sound map   /   ") : String("Audio   /   ")) +
                                                 String(audio.duration, 1) + " s" + (differs ? " *" : ""));
            requestAudio.setDescription(lines);
            requestAudio.setTooltip(
                single ? "Check the recordings for each button. * means the inputs differ."
                       : "Check audio inputs and quiet intervals. * means Regenerate uses different audio.");
        }
        const bool ready = plan.issue.empty();
        const String cost = dot + dollars(forecast(origin, band, twice, actions.main.extra));
        String send = bool(p.running)                  ? String("Cancel request")
                      : !ready                         ? String(plan.need)
                      : fits(generate, primary + cost) ? primary + cost
                                                       : composer.action(true) + cost;
        generate.setEnabled(p.capture.state() == State::idle && (bool(p.running) || ready));
        generate.setButtonText(send);
        generate.setTitle(!p.running && ready ? primary + cost : send);
        generate.setTooltip(bool(p.running) ? "Cancel this request with Escape. Charges may still apply."
                            : !ready        ? String(plan.issue)
                            : twice ? "Send the request to OpenAI GPT-6.3 Astra, and once more if no take is usable. "
                                      "The price is both calls at uncached input."
                                    : "Send the request to OpenAI GPT-6.3 Astra. One paid call, priced at uncached "
                                      "input.");
        generate.setDescription(composer.sentence.getTitle());
        generate.setColour(TextButton::buttonColourId, bool(p.running) ? line : ready ? hues[view.focus] : line);
        generate.setColour(TextButton::textColourOffId, !p.running && ready ? ground : ink);
    }
    void link() {
        const auto s = p.account->status();
        account.setButtonText(s.connected() ? "OpenAI" : "Connect");
        account.setTooltip("OpenAI API key and " + String(vaultName));
        account.setColour(TextButton::textColourOffId,
                          s.state == Account::State::saved || s.state == Account::State::ready ? accent : ink);
    }
    void refresh() {
        auto snapshot = p.book.get();
        if (snapshot != view && hearingPrint)
            stopPreview();
        view = std::move(snapshot);
        if (sheet.stale(view)) {
            sheet.setVisible(false);
            tell("The project changed. Reopen the sound controls for the new selection.", true);
        }
        if (start.clip && (view.count() != 1 || view.lane().a != start.clip))
            start.clip.reset();
        const bool onboarding = !p.recovered && !p.skipWelcome && (start.clip || untouched(view));
        if (start.isVisible() != onboarding) {
            for (auto* child : controls())
                if (child != &sheet && child != &start && child != &about)
                    child->setVisible(!onboarding);
            start.setVisible(onboarding);
        }
        int maxPage = 0;
        for (auto& lane : view.lanes)
            maxPage = std::max(maxPage, int(lane.takes.size()) - 4);
        page = std::clamp(page, 0, maxPage);
        bool free = !busy();
        auto& l = view.lane();
        auto c = l.selected();
        const bool midi = c && !c->notes.empty(), take = l.pick >= 2;
        const bool fixedLength = view.mode == Mode::transcribe || view.mode == Mode::extract || view.mode == Mode::vary;
        if (onboarding || !free || sheet.isVisible() || about.isVisible() ||
            (popped == Pop::cell && (cellLane >= view.count() || view.lanes[size_t(cellLane)].at(cellSlot))))
            popover.close();
        for (auto* child : controls())
            if (child != &about)
                child->setEnabled(free);
        recording.update(p.capture);
        if (recording.active()) {
            auto& t = recording.trace;
            if (!p.printTarget) {
                cellWays.ways.path = t.audio ? InputPath::audio : InputPath::midi;
                cellWays.ways.setBars(t.bars);
            }
            if (onboarding && p.firstBend) {
                start.path = t.audio ? InputPath::audio : InputPath::midi;
                start.ways.setBars(t.bars);
                start.bend.setSelectedId(p.firstBend, dontSendNotification);
                if (t.leadBars >= 0) {
                    start.tempo.setText(String(t.grid.bpm), false);
                    start.meter.setText(String(t.grid.numerator) + "/" + String(t.grid.denominator), false);
                }
            }
        }
        arrangement.showPage();
        addPart.setEnabled(free && view.count() < maxLanes);
        earlier.setEnabled(free && arrangement.first() > 0);
        later.setEnabled(free && arrangement.last() < view.count());
        destination.setSelectedId(1 + int(view.send), dontSendNotification);
        destination.setColour(ComboBox::outlineColourId, view.send == Send::off ? line : accent);
        composer.split.setEnabled(free && c && !c->audio.empty());
        link();
        auto harmony = l.arpSource >= 0 ? view.lanes[l.arpSource].selected() : Source{};
        const bool arpReady = free && harmony && !harmony->notes.empty() && !harmony->drums;
        division.setVisible(view.lane().arpSource >= 0);
        division.setEnabled(arpReady);
        for (auto& b : patterns) {
            b.setVisible(view.lane().arpSource >= 0);
            b.setEnabled(arpReady);
        }
        auto options = route(view, bandRequest()).recordings;
        reference.clear(dontSendNotification);
        reference.addItem("No extra recording", 1);
        int option = 1;
        for (auto [lane, slot] : options) {
            const auto& part = view.lanes[lane];
            int id = lane * 2 + slot + 2;
            reference.addItem("+ " + String(part.name) + " " + slotName(slot) + " audio", id);
            if (extra == part.at(slot))
                option = id;
        }
        if (option == 1)
            extra.reset();
        reference.setVisible(!options.empty());
        reference.setSelectedId(option, dontSendNotification);
        updatePlan();
        pick.setVisible(view.mode == Mode::vary);
        if (pick.isVisible()) {
            bool matches = false;
            if (c && midi && c->bars > 1 && c->bars <= variationBars && c->notes.size() <= 256)
                for (int slot = 0; slot < 2 + int(l.takes.size()); ++slot) {
                    auto candidate = l.at(slot);
                    if (candidate && candidate != c && samePerformance(*c, *candidate) &&
                        c->notes != candidate->notes) {
                        matches = true;
                        break;
                    }
                }
            pick.setEnabled(free && matches && view.audible(view.focus) && l.takes.size() < takeLimit);
            pick.setTooltip(l.takes.size() >= takeLimit ? "Save and clear a take to make room."
                            : matches
                                ? "Combine bars from matching takes. No API call."
                                : "Needs two matching takes at least two bars long. Select MIDI and write 3 takes.");
        }
        undo.setEnabled(free && p.book.canUndo());
        redo.setEnabled(free && p.book.canRedo());
        prev.setEnabled(free && page > 0);
        next.setEnabled(free && std::any_of(view.lanes.begin(), view.lanes.end(),
                                            [&](auto& row) { return int(row.takes.size()) > page + 4; }));
        const auto steps = l.chain(l.pick);
        for (int i = 0; i < view.count(); ++i) {
            auto& r = rows[i];
            auto& lane = view.lanes[i];
            r.title.setButtonText(lane.name);
            r.title.setTooltip(String(lane.name) +
                               (lane.character.empty() ? String{} : "   /   " + String(lane.character)));
            r.title.setColour(TextButton::textColourOffId, i == view.focus ? hues[i] : view.audible(i) ? ink : quiet);
            r.mute.setToggleState(lane.mute, dontSendNotification);
            r.solo.setToggleState(lane.solo, dontSendNotification);
            for (int j = 0; j < 6; ++j) {
                auto& b = r.cells[j];
                int slot = index(j);
                b.data = lane.at(slot);
                b.chosen = slot == lane.pick;
                b.focused = b.chosen && view.focus == i;
                b.audible = view.audible(i);
                b.onLine =
                    i == view.focus && slot != l.pick && std::find(steps.begin(), steps.end(), slot) != steps.end();
                b.origin = b.data ? origin(lane, slot) : String{};
                b.setDescription(
                    b.origin +
                    (b.onLine ? (b.origin.isEmpty() ? "" : ", ") + String("leads to ") + slotName(l.pick) : String{}));
                b.setButtonText(b.data                               ? (j < 2 ? (b.data->audio.empty()   ? "MIDI"
                                                                                 : b.data->right.empty() ? "Audio"
                                                                                                         : "Stereo")
                                                                              : String(lane.takes[slot - 2].name))
                                : j < 2                              ? String(j ? "+  Landing" : "+  Source")
                                : slot == int(lane.takes.size()) + 2 ? String("+   New take")
                                                                     : String{});
                b.setEnabled(free && (slot < 2 || b.data || slot == int(lane.takes.size()) + 2));
                b.setTooltip(b.data ? slotName(slot) + "   /   " + b.getButtonText() + "   /   " +
                                          String(b.data->grid.bpm) + " BPM   /   " + String(b.data->bars) +
                                          (b.data->bars == 1 ? " bar" : " bars")
                                    : "Select a lane to start a new idea");
                if (b.data && !b.data->notes.empty()) {
                    String print = !b.data->sound                   ? "Drop a WAV here to attach instrument sound"
                                   : b.data->use == SoundUse::local ? "Print / Local only"
                                   : b.data->use == SoundUse::last  ? "Print / Last bar"
                                                                    : "Full print";
                    b.setTooltip(b.getTooltip() + "   /   " + print);
                }
                if (!b.data && j < 2)
                    b.setTooltip("Record or import into " + String(lane.name) + " " + slotName(slot) +
                                 ", or drop a file here");
                b.repaint();
            }
        }
        showCapture();
        if (popover.isOpen()) {
            if (popped == Pop::part) {
                partPanel.show(view);
                popover.place(arrangement.partOf(view.focus));
            } else if (view.focus == cellLane && view.lane().pick == cellSlot)
                cellWays.show(recording, view.count());
            else
                popover.close();
        }
        auto set = [](TextEditor& e, String value) {
            if (e.getText() != value)
                e.setText(value, false);
        };
        // A and B are named by their slot; a part's name is changed with the part.
        set(title, take ? String(l.takes[size_t(l.pick - 2)].name) : String(l.pick ? "Landing" : "Source"));
        title.setReadOnly(!take);
        title.setColour(TextEditor::textColourId, take ? ink : muted);
        title.applyColourToAllText(take ? ink : muted);
        title.setTooltip(take ? "Rename this take" : "");
        set(tempo, String(view.grid.bpm));
        set(meter, String(view.grid.numerator) + "/" + String(view.grid.denominator));
        set(brief, view.brief);
        set(bars, fixedLength ? (plan.bars ? String(plan.bars) : String{}) : String(view.bars));
        bars.setEnabled(free && !fixedLength);
        kitLink.setVisible(!onboarding && l.voice == Voice::drums && !recording.active());
        checkKeys.setVisible(false);
        if (kitLink.isVisible()) {
            bool check = false;
            if (c) {
                try {
                    outputNotes(*c, l.kit, [](Note) {});
                } catch (const Error&) {
                    check = true;
                }
            }
            const int custom = customCount(l.kit);
            kitLink.setButtonText("plays " + kitName(l.kit.kit) + (custom ? ", " + String(custom) + " custom" : ""));
            kitLink.setColour(TextButton::textColourOffId, hues[view.focus]);
            kitLink.setTooltip(String(l.name) + " sends " + keysName(l) +
                               " on MIDI out, clip drag and export. Click to choose the kit or set custom keys.");
            transport.placeKit(check);
        }
        for (int i = 0; i < int(std::size(modes)); ++i)
            modes[i].setToggleState(Mode(i) == view.mode, dontSendNotification);
        takeLeft.setEnabled(free && l.pick > 2);
        takeRight.setEnabled(free && !l.takes.empty() && l.pick < int(l.takes.size()) + 1);
        transport.offer(clipCommands());
        exportMidi.setTooltip("Drag into a DAW or click to save a MIDI file" + keysWritten(view.focus) + ".");
        const bool audition = free || bool(p.running);
        const auto sections = l.context(l.pick);
        const bool sequence = take && sections.size() > 1;
        bool song = false;
        for (int i = 0; i < view.count(); ++i) {
            const auto& track = view.lanes[i];
            if (view.audible(i) && track.pick >= 2 && track.chain(track.pick).size() > 1)
                song = true;
        }
        const bool scope[] = {bool(c), sequence, !timeline(view, Listen::mix).empty(), song};
        for (int i = 0; i < 4; ++i)
            scopes[i].setEnabled(audition && scope[i]);
        idea.setEnabled(free && take && !l.takes[l.pick - 2].idea.empty());
        if (free && ((listening == Listen::song && !song) || (listening == Listen::context && !sequence)))
            listening = Listen::clip;
        bandMidiButton.setButtonText(listening == Listen::song ? "Drag full song" : "Drag all MIDI");
        bandMidiButton.setTooltip("Drag one Type 1 MIDI file with separate tracks" + keysWritten(-1) +
                                  ". Click to save.");
        bandMidiButton.setColour(TextButton::buttonColourId, accent.withAlpha(.15f));
        bandMidiButton.setColour(TextButton::textColourOffId, accent);
        play.setEnabled(audition && !timeline(view, listening).empty());
        for (int i = 0; i < 4; ++i)
            scopes[i].setToggleState(Listen(i) == listening, dontSendNotification);
        roll.display(view, listening);
        StringArray printed;
        if (listening != Listen::clip)
            for (const auto& part : roll.sections())
                if (part.clip->alignedPrint())
                    printed.add("Track " + String(part.lane + 1) + " " + String(view.lanes[part.lane].name) + " " +
                                slotName(part.slot));
        prints.setVisible(!printed.isEmpty() && !recording.active());
        prints.setEnabled(audition);
        sound.setVisible(!onboarding && !recording.active() && (midi || prints.isVisible()));
        if (!onboarding)
            sound.display(l, printUse);
        rollView.resized();
        if (!printed.isEmpty()) {
            prints.setButtonText(prints.getToggleState()
                                     ? String(printed.size()) + (printed.size() == 1 ? " print on" : " prints on")
                                     : "Prints off");
            auto detail = "Play the full local recording instead of the MIDI guide for " +
                          printed.joinIntoString(", ") +
                          ". This does not change MIDI out, exports or the audio sent to OpenAI.";
            prints.setTooltip(detail);
            prints.setDescription(detail);
        }
        rewind.setEnabled(audition && !roll.sections().empty());
        loop.setEnabled(audition && !roll.sections().empty());
        p.monitor.enabled = sheet.showing(printSheet) || (onboarding && !start.clip && start.path != InputPath::file &&
                                                          !recording.active() && !sheet.isVisible());
        if (onboarding) {
            for (auto* child : controls())
                if (child != &start && child != &sheet && child != &about)
                    child->setVisible(false);
            start.setEnabled(true);
            start.hostIndex = p.guide;
            start.sync(p.account->status().connected(), bool(p.running), problem ? status : String{});
            if (!sheet.isVisible())
                start.toFront(false);
        }
        if (p.standaloneApp())
            showClick();
        brief.setVisible(!onboarding && !p.running);
        activity.setVisible(bool(p.running));
        if (p.running) {
            const bool cancelling = activity.cancelled();
            hold(activity, onboarding ? static_cast<Component&>(*this) : composer);
            activity.setBounds(onboarding ? Rectangle<int>{252, 731, 846, 52} : composer.at(Composer::activityArea()));
            activity.setEnabled(true);
            activity.toFront(false);
            if (cancelling) {
                auto& button = onboarding ? start.identify : generate;
                button.setButtonText("Cancelling...");
                button.setEnabled(false);
            }
        }
        if (sheet.isVisible()) {
            for (auto* c : controls())
                if (c != &sheet)
                    c->setEnabled(false);
            sheet.toFront(false);
        } else {
            wordmark.setEnabled(true);
            start.wordmark.setEnabled(true);
        }
        if (about.isVisible()) {
            for (auto* c : controls())
                c->setEnabled(c == &about || c->isAlwaysOnTop());
            about.toFront(false);
            if (about.isShowing() && !about.hasKeyboardFocus(true))
                about.grabKeyboardFocus();
        }
        repaint();
    }
    void startPreview(Timeline path, Listen what, int tick, bool usePrints) {
        // Only the listening copy changes. The roll and MIDI output follow the original notes.
        if (usePrints && what != Listen::clip)
            for (auto& part : path)
                if (part.clip->alignedPrint())
                    part.clip = part.clip->sound;
        p.preview.start(path, p.sampleRate.load(), tick);
    }
    void seek(int tick) {
        if (p.capture.state() != State::idle)
            return;
        guard([&] {
            if (hearingPrint)
                stopPreview();
            startPreview(roll.sections(), listening, tick, prints.getToggleState());
            tell(p.standaloneApp() ? "Click the bar ruler to jump. Space stops the preview."
                                   : "Click the bar ruler to jump. Click Stop to finish.");
        });
    }
    void listen(Listen what) {
        guard([&] {
            if (hearingPrint)
                stopPreview();
            else if (p.preview.position >= 0 && listening == what) {
                stopPreview();
                tell("Preview stopped.");
                return;
            }
            startPreview(timeline(view, what), what, 0, prints.getToggleState());
            listening = what;
            tell(what == Listen::song
                     ? "Playing the audible arrangement. Each section starts together on the next boundary."
                 : what == Listen::mix
                     ? "Playing the selected clips together. Shorter parts end at their own boundaries."
                 : what == Listen::context ? "Playing the chain in order."
                                           : "Playing the selected clip.");
        });
    }
    // Changes what Play plays. While it plays, the new scope carries on from the same position.
    void scope(Listen what) {
        // A stop the audio thread has not yet heard still shows its last position.
        const int tick = hearingPrint || !p.preview.ready() ? -1 : p.preview.position.load();
        listening = what;
        refresh();
        if (tick >= 0 && !roll.sections().empty())
            seek(tick % roll.ticks());
    }
    // The selected clip's commands, in the order its line shows them.
    std::vector<ClipCommand> clipCommands() {
        const bool free = !busy();
        const auto& l = view.lane();
        const auto c = l.selected();
        const auto sections = l.context(l.pick);
        const bool sequence =
            l.pick >= 2 && sections.size() > 1 &&
            std::all_of(sections.begin(), sections.end(), [&](int slot) { return !l.at(slot)->notes.empty(); });
        return {{"Use as A", free && c && l.pick != 0,
                 [this] {
                     change([](Song& s) {
                         auto& lane = s.lane();
                         lane.a = lane.selected();
                         lane.pick = 0;
                     });
                 }},
                {"Join", free && sequence,
                 [this] {
                     listening = Listen::clip;
                     change([](Song& s) {
                         auto& lane = s.lane();
                         std::vector<const Clip*> parts;
                         for (int slot : lane.context(lane.pick))
                             parts.push_back(lane.at(slot).get());
                         lane.add(joined(parts), "Joined", {}, 0, standalone);
                     });
                 }},
                {"Clear", free && bool(c),
                 [this] {
                     change([](Song& s) {
                         auto& lane = s.lane();
                         if (lane.pick == 0)
                             lane.a.reset();
                         else if (lane.pick == 1)
                             lane.b.reset();
                         else
                             lane.eraseTake();
                     });
                 }},
                {String::fromUTF8("Save MIDI\u2026"), free && c && !c->notes.empty(), [this] { exportFile(false); }}};
    }
    // A right-click on a filled cell selects its clip and offers that clip's commands.
    PopupMenu clipMenu(int lane, int slot) {
        if (view.focus != lane || view.lane().pick != slot)
            choose(lane, slot);
        if (view.focus != lane || view.lane().pick != slot)
            return {};
        auto menu = Transport::commandMenu(clipCommands());
        // A take is replaced by writing another. A source or landing is replaced by what comes in over it.
        if (slot < 2) {
            menu.addSeparator();
            menu.addItem(String::fromUTF8("Record or import over it\u2026"), !busy() && bool(view.lane().selected()),
                         false, [this, lane, slot] { openWays(lane, slot); });
        }
        return menu;
    }
    void adjust(int pitch, int tick, int duration, int velocity) {
        if (busy() || sheet.isVisible())
            return;
        guard([&] {
            Song s = view;
            auto& l = s.lane();
            if (!l.selected() || l.selected()->notes.empty() || roll.selected < 0)
                return;
            auto clip = *l.selected();
            bool hadSound = bool(clip.sound);
            clip.sound.reset();
            clip.use = SoundUse::local;
            auto& n = clip.notes.at(roll.selected);
            n.pitch += pitch;
            n.tick += tick;
            n.length += duration;
            n.velocity += velocity;
            if (n.pitch < 0 || n.pitch > 127 || n.tick < 0 || n.length < 1 || n.length + n.tick > clip.ticks() ||
                n.velocity < 1 || n.velocity > 127)
                throw Error("Edit exceeds the MIDI or clip range.");
            auto moved = n;
            std::stable_sort(clip.notes.begin(), clip.notes.end(), [](auto a, auto b) { return a.tick < b.tick; });
            std::array<int, 128> ends{};
            for (auto event : clip.notes) {
                if (ends[event.pitch] > event.tick)
                    throw Error("Two notes of the same pitch would overlap.");
                ends[event.pitch] = event.tick + event.length;
            }
            const int idx = int(clip.findNote(moved) - clip.notes.cbegin());
            if (l.pick < 2)
                l.add(std::move(clip), "Edit", {}, 0, standalone);
            else
                l.takes[l.pick - 2].clip = std::make_shared<Clip>(std::move(clip));
            const bool sent = commit(std::move(s));
            roll.selected = idx;
            if (sent) {
                roll.inspect();
                if (hadSound)
                    tell("Notes changed. Print the edited clip to match its new performance. Undo restores the "
                         "previous pairing.");
            }
        });
    }
    Grid grid(bool imported = false) const {
        const auto sig = imported ? start.meter.getText() : meter.getText(),
                   bpm = imported ? start.tempo.getText() : tempo.getText();
        Grid value{bpm.getDoubleValue(), sig.upToFirstOccurrenceOf("/", false, false).getIntValue(),
                   sig.fromFirstOccurrenceOf("/", false, false).getIntValue()};
        if (!value.valid() || sig != String(value.numerator) + "/" + String(value.denominator) ||
            bpm.length() - bpm.removeCharacters(".").length() > 1)
            throw std::runtime_error("Enter 20 to 400 BPM and a meter such as 4/4 or 6/8.");
        return value;
    }
    static MemoryBlock read(const File& file, int maxMB) {
        MemoryBlock block;
        if (file.getSize() <= 0 || file.getSize() > maxMB * 1024 * 1024 || !file.loadFileAsData(block))
            throw Error("Unreadable, empty or oversized file.");
        return block;
    }
    static Clip loadWave(const File& file, Grid grid) {
        if (!file.hasFileExtension(".wav"))
            throw Error("Use MIDI, WAV or an Afterbar project.");
        Clip clip{grid};
        auto loaded = hba::host::loadAudioFile(file, {.maxFrames = maxFrames + 1});
        if (!loaded.ok())
            throw std::runtime_error(loaded.error);
        clip.sampleRate = loaded.audio.sampleRate;
        if (clip.sampleRate > 192000)
            throw Error("Use WAV at 8 to 192 kHz.");
        clip.audio = std::move(loaded.audio.channels.front());
        if (loaded.audio.channels.back() != clip.audio)
            clip.right = std::move(loaded.audio.channels.back());
        const double samples = clip.sampleRate * 60 / clip.grid.bpm * clip.grid.ticks() / resolution;
        clip.bars = int(std::round(clip.audio.size() / samples));
        if (clip.audio.size() > maxFrames || clip.audio.size() > maxSeconds * clip.sampleRate || clip.bars > 128)
            throw std::runtime_error("Use up to 150 seconds, 18 million frames and 128 bars.");
        if (clip.bars < 1 || std::abs(clip.audio.size() - clip.bars * samples) > 1)
            throw std::runtime_error("Set file BPM and meter first. WAV must be whole bars starting at beat one.");
        return clip;
    }
    void attachWav(const File& file, const Song& original, int lane = -1, int slot = -1) {
        if (busy() || original != p.book.get() || sheet.isVisible())
            throw Error("Selection changed. Select the MIDI and load its sound again.");
        auto s = original;
        if (lane >= 0) {
            s.focus = lane;
            s.lane().pick = slot;
        }
        auto c = s.lane().selected();
        if (!c || c->notes.empty())
            throw Error("Select MIDI to attach a recording.");
        auto audio = std::make_shared<Clip>(loadWave(file, c->grid));
        s.lane().setSound(audio, SoundUse::local);
        commit(std::move(s), "WAV attached locally. Hear it, then choose how much to include with the MIDI.", false,
               &original);
    }
    void loadFiles(const StringArray& files, int first, int slot) {
        if (busy())
            throw Error("Finish capture or generation before importing.");
        if (files.size() == 1 && File(files[0]).hasFileExtension(".afterbar")) {
            auto bytes = read(File(files[0]), projectMiB);
            auto loaded = readSong({static_cast<const std::uint8_t*>(bytes.getData()), bytes.getSize()});
            if (p.standaloneApp())
                loaded.send = Send::off;
            p.skipWelcome = true;
            previous.reset();
            allParts = false;
            extra.reset();
            receipt = loaded.receipt;
            commit(std::move(loaded), "Opened project.");
            return;
        }
        if (slot > 1)
            throw Error("Drop the file on a source A or landing B.");
        Song s = view;
        s.grid = grid(start.isVisible());
        std::vector<TrackFile> parts;
        for (const auto& path : files) {
            File file(path);
            if (file.hasFileExtension(".mid;.midi")) {
                auto bytes = read(file, 4);
                auto data = splitMidi({static_cast<const std::uint8_t*>(bytes.getData()), bytes.getSize()}, s.grid);
                if (data.size() > 1)
                    first = 0;
                parts.insert(parts.end(), data.begin(), data.end());
            } else {
                auto clip = loadWave(file, s.grid);
                parts.push_back({std::make_shared<Clip>(std::move(clip)), 0, {}});
            }
            if (first + int(parts.size()) > maxLanes)
                throw Error("Too many parts. Drop up to 16 files starting on the first lane.");
        }
        if (start.isVisible()) {
            listening = Listen::clip;
            for (auto& part : parts)
                if (!part.clip->bends.empty()) {
                    auto c = std::make_shared<Clip>(*part.clip);
                    c->bendRange = start.bend.getSelectedId();
                    part.clip = c;
                }
            if (parts.size() == 1) {
                auto& part = parts.front();
                commit(start.review(part.clip, part.name, part.channel), "Review your phrase.");
                return;
            }
            s.lanes.clear();
            for (size_t i = 0; i < parts.size(); ++i) {
                auto& part = parts[i];
                auto name = part.name;
                if (name.empty() && i < files.size())
                    name = File(files[int(i)]).getFileNameWithoutExtension().substring(0, 24).toStdString();
                if (name.empty())
                    name = "Part " + std::to_string(i + 1);
                s.addPart(name, Voice::poly);
                if (part.clip->drums)
                    becomeDrums(s.lanes.back());
                s.lanes.back().bendRange = start.bend.getSelectedId();
            }
            s.mode = std::all_of(parts.begin(), parts.end(), [](auto& part) { return !part.clip->audio.empty(); })
                         ? Mode::transcribe
                         : Mode::continuation;
            allParts = true;
        }
        while (first + int(parts.size()) > s.count())
            s.addPart("Part " + std::to_string(s.count() + 1), Voice::poly);
        s.focus = first;
        std::string kitNote;
        for (auto& track : parts) {
            auto& l = s.lanes[first++];
            if (!track.clip->bends.empty() && l.bendRange != track.clip->bendRange) {
                auto imported = std::make_shared<Clip>(*track.clip);
                imported->bendRange = l.bendRange;
                track.clip = std::move(imported);
            }
            (slot ? l.b : l.a) = track.clip;
            l.pick = slot;
            if (track.channel && parts.size() > 1)
                l.channel = track.channel;
            if (!track.name.empty() && parts.size() > 1)
                l.name = track.name;
            if (track.clip->drums)
                becomeDrums(l);
            else
                l.setVoice(l.voice);
            if (auto read = l.readThroughKit(slot, parts.size() > 1); !read.empty())
                kitNote += " " + read;
        }
        s.grid = s.lane().selected()->grid;
        listening = Listen::clip;
        commit(std::move(s), "Imported " + String(parts.size()) + (parts.size() == 1 ? " part. " : " parts. ") +
                                 "Check the lane names, clock, voices and export channels." +
                                 String::fromUTF8(kitNote.c_str()));
    }
    // A part that music turns into drums plays the kit chosen last, as a new drum part does, and is read through it.
    void becomeDrums(Lane& lane) {
        if (lane.voice != Voice::drums)
            lane.kit.kit = p.lastKit.get();
        lane.setVoice(Voice::drums);
    }
    void browse(bool project) {
        chooser = std::make_unique<FileChooser>(project ? "Open project" : "Import into selected slot", File{},
                                                project ? "*.afterbar" : "*.mid;*.midi;*.wav");
        chooser->launchAsync(FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles |
                                 (project ? 0 : FileBrowserComponent::canSelectMultipleItems),
                             [this](const FileChooser& dialog) {
                                 StringArray paths;
                                 for (auto& file : dialog.getResults())
                                     paths.add(file.getFullPathName());
                                 if (!paths.isEmpty())
                                     filesDropped(paths, 0, 0);
                             });
    }
    void write(Bytes bytes, String name, String suffix, String keys = {}) {
        File dir = File::getSpecialLocation(File::userMusicDirectory);
        chooser = std::make_unique<FileChooser>(
            "Save Afterbar file", dir.getChildFile(File::createLegalFileName("Afterbar " + name) + suffix),
            "*" + suffix);
        chooser->launchAsync(FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting,
                             [this, bytes = std::move(bytes), suffix, keys](const FileChooser& dialog) {
                                 auto file = dialog.getResult();
                                 if (file == File{})
                                     return;
                                 if (!file.hasFileExtension(suffix) ||
                                     !file.replaceWithData(bytes.data(), bytes.size())) {
                                     tell("Could not save. Check the destination and " + suffix + " extension.", true);
                                     return;
                                 }
                                 tell("Saved " + file.getFileName() + (keys.isEmpty() ? String{} : keys + "."));
                             });
    }
    void exportFile(bool all) {
        guard([&] {
            if (all)
                write(bandMidi(view, listening == Listen::song), listening == Listen::song ? "Song" : "Band", ".mid",
                      keysWritten(-1));
            else if (auto clip = view.lane().selected())
                write(laneMidi(view.lane(), *clip), view.lane().name, ".mid", keysWritten(view.focus));
            else
                throw Error("Select a MIDI clip to export.");
        });
    }
    void dragMidiFile(Component* origin, int i, int slot) {
        guard([&] {
            String name = "Band";
            Bytes data;
            if (i < 0) {
                if (listening == Listen::song)
                    name = "Song";
                data = bandMidi(view, listening == Listen::song);
            } else {
                const auto& lane = view.lanes[i];
                auto clip = lane.at(slot);
                if (!clip || clip->notes.empty())
                    throw Error("Only MIDI clips can be dragged out.");
                name = String(lane.name) + " " +
                       (slot >= 2   ? String(lane.takes[slot - 2].name)
                        : slot == 1 ? "B"
                                    : "A");
                data = laneMidi(lane, *clip);
            }
            auto file = hba::host::writeTempMidiFile("Afterbar", File::createLegalFileName(name) + ".mid", data);
            if (!file.existsAsFile() || !hba::host::dragExternalFile(file, origin))
                throw Error("Could not start MIDI drag.");
            const auto keys = keysWritten(i);
            tell("Dragging " + file.getFileName() + (keys.isEmpty() ? String{} : keys + "."));
        });
    }
    void cancelRecording() {
        p.cancelCapture = true;
        collect();
    }
    // Arms a recording of bars into the selected cell, or of every part's own MIDI channel when many, or a print of
    // the selected clip's instrument.
    void record(int bars, bool audio, bool many, bool print = false) {
        if (p.capture.state() != State::idle) {
            cancelRecording();
            return;
        }
        guard([&] {
            if (bars < 1 || bars > 128)
                throw Error("Record 1 to 128 bars.");
            stopPreview();
            if (p.standaloneApp() && view.send != Send::off)
                throw Error("Switch MIDI out to Off before recording.");
            p.captureLane = view.focus;
            p.captureSlot = view.lane().pick;
            std::lock_guard lock(p.stateLock);
            if (p.book.get() != view)
                throw Error("Project changed. Check the destination before recording.");
            p.captureRevision = p.stateRevision;
            p.cancelCapture = false;
            p.firstBend = start.isVisible() ? start.bend.getSelectedId() : 0;
            std::array<int, maxLanes> channels{};
            if (!print && many)
                for (int i = 0; i < view.count(); ++i)
                    channels[i] = view.lanes[i].channel;
            auto target = print ? view.lane().selected() : Source{};
            if (print && (!target || target->notes.empty()))
                throw Error("Select a MIDI clip to print.");
            const auto countIn =
                p.standaloneApp() ? std::optional{target ? target->grid : grid(start.isVisible())} : std::nullopt;
            p.capture.arm(bars, print || audio, p.sampleRate, channels, countIn, p.click.settings.load().bars);
            p.printTarget = target;
            tell(target    ? "Print armed. Play the instrument into Afterbar from beat one. Escape cancels."
                 : countIn ? "Press Esc to cancel recording."
                           : "Capture starts on the next downbeat. Press Esc to cancel.");
        });
    }
    void receiveCapture() {
        Song s = p.book.get();
        const int slot = p.captureSlot;
        int filled = 0;
        std::string kitNote;
        auto place = [&](int i, Clip clip) {
            auto& lane = s.lanes.at(i);
            if (!filled || i == p.captureLane)
                s.focus = i;
            s.grid = clip.grid;
            lane.pick = slot;
            if (clip.drums)
                becomeDrums(lane);
            if (!clip.notes.empty())
                clip.drums = lane.voice == Voice::drums;
            if (!clip.bends.empty())
                clip.bendRange = lane.bendRange;
            (slot ? lane.b : lane.a) = std::make_shared<Clip>(std::move(clip));
            if (auto read = lane.readThroughKit(slot, p.capture.multichannel()); !read.empty())
                kitNote += " " + read;
            ++filled;
        };
        bool audio = false;
        if (p.capture.multichannel()) {
            auto parts = p.capture.takeBand();
            for (int i = 0; i < view.count(); ++i)
                if (!parts[i].notes.empty())
                    place(i, std::move(parts[i]));
        } else {
            auto clip = p.capture.take();
            audio = !clip.audio.empty();
            if (audio && p.capture.inputPeak() <= silenceThreshold)
                throw Error(
                    p.standaloneApp()
                        ? "No audio received. Choose an input in Audio/MIDI Settings and untick Mute audio input."
                        : "No audio reached Afterbar. Place it after the sound source or check input monitoring. "
                          "Previous clip kept.");
            if (p.printTarget) {
                if (s.focus != p.captureLane || slot != s.lane().pick || s.lane().selected() != p.printTarget)
                    throw Error("Selection changed during the print. The original clip is intact.");
                s.lane().setSound(std::make_shared<Clip>(std::move(clip)), SoundUse::local);
                commit(std::move(s), "Sound printed locally. Hear it, then choose how much to include with the MIDI.",
                       true);
                return;
            }
            if (audio || !clip.notes.empty()) {
                if (p.firstBend && start.isVisible()) {
                    if (!audio)
                        clip.bendRange = p.firstBend;
                    listening = Listen::clip;
                    commit(start.review(std::make_shared<Clip>(std::move(clip))), "Review the captured phrase.", true);
                    return;
                }
                place(p.captureLane, std::move(clip));
            }
        }
        if (!filled)
            throw Error(p.standaloneApp() ? "No notes received. Enable a MIDI input in Audio/MIDI Settings."
                                          : "No MIDI notes reached Afterbar. For an instrument's sound, select Audio "
                                            "and place Afterbar after it.");
        listening = Listen::clip;
        const auto barsRecorded = s.lane().selected()->bars;
        String message =
            "Captured " + String(barsRecorded) + (barsRecorded == 1 ? " bar" : " bars") + " in " + (slot ? "B" : "A");
        if (audio)
            message += slot ? ". Play the clip to check the bridge landing."
                            : ". Play the clip to listen. Choose Transcribe for one part or Split mix for several.";
        else
            message += " across " + String(filled) + (filled == 1 ? " lane." : " lanes.");
        commit(std::move(s), message + String::fromUTF8(kitNote.c_str()), true);
    }
    void collect() {
        auto state = p.capture.state();
        if (p.cancelCapture.load()) {
            if (p.capture.reset()) {
                p.cancelCapture = false;
                p.printTarget.reset();
                tell("Capture cancelled.");
                refresh();
            }
            return;
        }
        if (state == State::writing || state == State::idle || state == State::waiting || state == State::recording)
            return;
        if (state == State::ready) {
            guard([this] { receiveCapture(); });
            p.printTarget.reset();
            return;
        }
        if (!p.capture.reset())
            return;
        p.printTarget.reset();
        problem = true;
        switch (state) {
        case State::missingClock:
            status = p.standaloneApp() ? "Audio device rate changed. Arm again."
                                       : "Capture needs host BPM, PPQ, bar position and meter.";
            break;
        case State::tooLong:
            status = "Audio exceeds 150 seconds or 18 million samples. Use fewer bars.";
            break;
        case State::overflow:
            status = "Capture exceeds 16384 notes or pitch wheel events.";
            break;
        case State::channels:
            status = "Check input routing. Incoming MIDI channels must match each part's channel.";
            break;
        case State::resolutionLoss:
            status = "Two hits on one pitch coincide at 960 PPQ. Capture cancelled.";
            break;
        default:
            status = "Transport jumped, changed or stopped. Capture a continuous phrase.";
            break;
        }
        setDescription(status);
        refresh();
    }
    void run(bool analyse = false, bool repeat = false) {
        if (p.running) {
            const bool sent = p.running->stage != Stage::preparing;
            activity.cancel();
            tell(sent ? "Cancelling. Charges may still apply." : "Cancelling.");
            refresh();
            return;
        }
        guard([&] {
            if (!p.account->status().canSend()) {
                sheet.open(accountSheet, view);
                return;
            }
            auto work = std::make_shared<Work>();
            work->analyse = analyse;
            stopPreview();
            submitted = view;
            submitted.grid = grid();
            submitted.brief = brief.getText().toStdString();
            if (!analyse && submitted.mode != Mode::transcribe && submitted.mode != Mode::extract &&
                submitted.mode != Mode::vary)
                submitted.bars = barCount();
            auto actions = requests(submitted);
            if (repeat && !actions.other)
                throw Error("Inputs changed. Make a new request.");
            {
                std::lock_guard lock(p.stateLock);
                if (p.book.get() != view)
                    throw Error("Project changed. Check the audio selection before generating.");
                p.book.push(submitted);
            }
            work->job = repeat ? std::move(*actions.other) : std::move(actions.main);
            String task = analyse                        ? "Identifying instruments"
                          : submitted.mode == Mode::vary ? "Writing three variations"
                          : singleContinuation()         ? (repeat ? "Another take after " : "Continuing from ") +
                                                               slotName(work->job.origin.lane().pick)
                          : repeat                       ? "Regenerating a take"
                          : submitted.mode == Mode::extract || submitted.mode == Mode::transcribe ? "Transcribing audio"
                          : submitted.mode == Mode::bridge                                        ? "Writing a bridge"
                          : submitted.mode == Mode::continuation ? "Continuing the phrase"
                          : submitted.mode == Mode::replace      ? "Reworking the selection"
                          : allParts                             ? "Writing the arrangement"
                                                                 : "Writing a new part";
            work->submitted = submitted;
            work->title = task;
            p.begin(work, review.getToggleState());
            activity.follow(work);
            receipt.clear();
            tell(analyse ? "Identifying the selected recording. Review the proposed parts before applying."
                         : "Composing with GPT-6.3 Astra. The existing takes stay in place until the score passes "
                           "validation.");
        });
    }
    void finishRequest() {
        activity.follow({});
        auto work = std::move(p.completed);
        guard([&] {
            receipt = work->receipt();
            if (work->error.isNotEmpty()) {
                if (work->keyFailed)
                    sheet.open(accountSheet, view);
                tell(work->error, true);
                return;
            }
            auto& result = work->result;
            auto& bill = work->bill;
            submitted = work->submitted;
            stopPreview();
            if (work->analyse) {
                if (submitted != p.book.get())
                    throw Error("Project changed before instrument review.");
                tell("Review the suggested instrumentation before transcribing.");
                reviewSheet.open(std::move(result), bill.metered ? dollars(bill.total()) : String("Cost unavailable"),
                                 !start.isVisible());
                return;
            }
            if (p.book.get() != result) {
                tell("The host recalled a different project after generation.", true);
                return;
            }
            previous = Previous{work->job, result};
            allParts = work->job.band;
            if (!singleContinuation() || extra != work->job.origin.lane().selected())
                extra = work->job.extra;
            bool chained = result.mode == Mode::continuation || result.mode == Mode::bridge;
            page = restoredPage(result);
            listening = result.mode == Mode::vary ? Listen::mix
                        : allParts                ? (chained ? Listen::song : Listen::mix)
                        : chained                 ? Listen::context
                                                  : Listen::clip;
            refresh();
            if (!bill.warning.empty())
                tell(bill.warning, true);
            else if (singleContinuation() && !p.recovered && again.isVisible() && again.isEnabled())
                tell("Compare with [ and ]. Continue writes after this take. Another writes this step again.");
            else if (view.mode == Mode::vary)
                tell(!pick.isEnabled()
                         ? "Three takes ready. Turn on Loop and play the Mix. Compare with [ and ]."
                         : "Three takes ready. Loop the Mix to compare with [ and ]. Pick bars combines them locally.");
            else
                tell(String(bill.calls.size() == 2 ? "Two API calls including review. " : "One API call. ") +
                     (view.mode == Mode::transcribe || view.mode == Mode::extract
                          ? "Check pitches, releases and drum hits by ear."
                          : "New take ready. Print its sound below the notes to use the instrument tone next time."));
        });
    }
    void timerCallback() override {
        if (p.running)
            activity.tick();
        sheet.collect();
        if (sheet.showing(printSheet))
            printSheet.inputLevel(std::max(p.monitor.left.takePeak(), p.monitor.right.takePeak()));
        collect();
        if (recording.active()) {
            recording.update(p.capture);
            showCapture();
            if (recording.live && !problem)
                status = "Click REC or press Esc to cancel. The current clip stays in place until recording finishes.";
            repaint();
        }
        if (p.outputMuted.exchange(false))
            tell("Project restored with MIDI out off. Check the selected clips, channel assignments and drum map.",
                 true);
        if (p.stateError.exchange(false))
            tell("Could not restore the host project. Current session kept.", true);
        if (!busy() && p.book.get() != view)
            refresh();
        if (p.standaloneApp() && !sheet.isVisible() && visibleClick != p.click.settings.load())
            showClick();
        const bool ready = p.preview.ready();
        int now = p.preview.position.load();
        if (hearingPrint) {
            if (ready)
                sound.tick(now);
            if (ready && now < 0) {
                hearingPrint = false;
                tell("Print finished. Choose Last bar or Full print to pair audio with the MIDI in requests.");
            }
            now = -1;
        }
        if (start.isVisible())
            start.tick(now);
        int host = p.output.position.load();
        if (host != midiTick) {
            midiTick = host;
            repaint();
        }
        if (p.output.overflow.load() && !reportedOverflow) {
            reportedOverflow = true;
            tell("MIDI out stopped. Too many simultaneous events. Reduce density and re-enable output.", true);
        }
        if (!p.output.overflow.load())
            reportedOverflow = false;
        if (p.output.missingClock.load() && !clockWarning) {
            clockWarning = true;
            tell(p.standaloneApp() ? "MIDI out needs an audio device running at 8 kHz or higher."
                                   : "Waiting for MIDI out. Start host playback with a valid position and tempo.",
                 true);
        }
        if (!p.output.missingClock.load())
            clockWarning = false;
        if (roll.playhead != now) {
            if ((roll.playhead < 0) != (now < 0))
                transport.playing(now >= 0);
            roll.playhead = now;
            repaint();
            if (now < 0 && status.startsWith("Playing"))
                tell("Preview finished. Click the ruler to audition a section.");
        }
    }
};
juce::AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }
} // namespace afterbar
