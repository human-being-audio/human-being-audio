// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Account.h"
#include "AnalysisSheets.h"
#include "AudioSheet.h"
#include "KitEditor.h"
#include "PartSheet.h"
#include "PickerSheet.h"
#include "PrintSheet.h"
#include "RoutingSheet.h"
#include "About.h"
#include "Activity.h"
#include "FirstPhrase.h"
#include "Recording.h"
#include "Compose.h"
#include "Lineage.h"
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
    void drawButtonBackground(Graphics& g, Button& button, const Colour& bg, bool over, bool down) override {
        g.setColour(bg.brighter(down ? 0.22f : over ? 0.1f : 0.f).withMultipliedAlpha(button.isEnabled() ? 1.f : 0.6f));
        g.fillRoundedRectangle(button.getLocalBounds().toFloat(), 4);
        if (button.hasKeyboardFocus(true)) {
            g.setColour(ink);
            g.drawRoundedRectangle(button.getLocalBounds().toFloat().reduced(1), 4, 1);
        }
    }
};

class Cell final : public ExportButton {
  public:
    Source data;
    Colour hue;
    bool chosen = false, focused = false, audible = true, pairing = false, onLine = false;
    String origin;
    void paintButton(Graphics& g, bool over, bool down) override {
        auto area = getLocalBounds().toFloat();
        const bool lit = chosen && data;
        const bool solid = lit && focused;
        auto bg = solid ? hue : lit ? paper.interpolatedWith(hue, .17f) : paper;
        if (!audible && !focused)
            bg = bg.interpolatedWith(ground, .5f);
        const auto fill = down ? bg.darker(.12f) : over ? bg.brighter(.11f) : bg;
        g.setColour(fill);
        g.fillRoundedRectangle(area, 4);
        if (pairing) {
            g.setColour(accent);
            g.drawRoundedRectangle(area.reduced(1), 4, 2);
            label(g, data->sound ? "Swap print" : "Attach sound", getLocalBounds(), 14, solid ? ground : accent, true,
                  Justification::centred);
            return;
        }
        if (solid) {
            g.setColour(ground.withAlpha(.80f));
            g.drawRoundedRectangle(area.reduced(2.2f), 3, 1.2f);
        }
        if (onLine) {
            g.setColour(hue);
            g.fillRoundedRectangle(0.f, 3.f, 2.f, area.getHeight() - 6.f, 1.f);
        }
        if (lit || focused || hasKeyboardFocus(true)) {
            g.setColour(hasKeyboardFocus(true) ? ink : hue.withAlpha(audible ? .9f : .55f));
            g.drawRoundedRectangle(area.reduced(.95f), 4, solid ? 2.f : 1.7f);
        }
        if (!data) {
            label(g, getButtonText(), getLocalBounds(), 13, focused || over ? hue : quiet, focused,
                  Justification::centred);
            return;
        }
        Colour fg = solid ? ground : lit || onLine ? hue : muted;
        if (!audible && !solid)
            fg = fg.withAlpha(.6f);
        if (lit) {
            g.setColour(fg);
            g.drawLine(8, 11, 11, 14, 1.7f);
            g.drawLine(11, 14, 16, 8, 1.7f);
        }
        if (data->sound) {
            g.setColour(solid ? fg : data->use == SoundUse::local ? muted : accent);
            int x = getWidth() - 53;
            for (int h : {2, 4, 7, 3, 5, 2}) {
                g.drawVerticalLine(x, 11.f - h, 11.f + h);
                x += 2;
            }
        }
        label(g, getButtonText(), {lit ? 22 : 9, 2, getWidth() - (lit ? 60 : 47) - (data->sound ? 17 : 0), 18}, 13, fg,
              lit);
        label(g, String(data->bars) + " b", {getWidth() - 39, 2, 31, 18}, 12, lit ? fg : quiet, solid,
              Justification::centredRight);
        g.setColour(solid ? ground.withAlpha(.82f) : hue.withAlpha((lit ? .96f : .58f) * (audible ? 1.f : .38f)));
        auto box = getLocalBounds().reduced(9, 0).withTrimmedTop(getHeight() > 36 ? 22 : 19).withTrimmedBottom(5);
        if (!data->audio.empty())
            wave(g, *data, box);
        else {
            int hi = 0, lo = 127;
            for (auto n : data->notes) {
                hi = std::max(n.pitch, hi);
                lo = std::min(n.pitch, lo);
            }
            float scale = float(box.getWidth()) / data->ticks();
            for (auto n : data->notes) {
                float x = box.getX() + n.tick * scale;
                float y = box.getY() + (hi - n.pitch) * float(box.getHeight() - 2) / std::max(1, hi - lo);
                g.fillRect(x, y, std::max(1.6f, n.length * scale - .4f), 1.65f);
            }
        }
        paintOrigin(g, getLocalBounds(), origin, fill,
                    (solid           ? ground.withAlpha(.8f)
                     : lit || onLine ? hue
                                     : quiet)
                        .withMultipliedAlpha(audible ? 1.f : .6f));
    }
};
using Error = std::runtime_error;
static String dollars(double amount) { return "$" + String(amount, 4); }
class Editor final : public AudioProcessorEditor, public Timer, public FileDragAndDropTarget {
    struct Row {
        TextButton title, mute, solo;
        ComboBox channel;
        Cell cells[6];
    };
    Processor& p;
    Style style;
    Song view;
    Row rows[maxLanes];
    Sheet sheet;
    AccountPage accountSheet{sheet, *p.account};
    PickerSheet pickerSheet{sheet, p};
    AudioSheet audioSheet{sheet, p.services};
    KeysSheet keysSheet{sheet};
    PrintSheet printSheet{sheet};
    RoutingSheet routingSheet{sheet};
    PartSheet partSheet{sheet};
    IdentifySheet identifySheet{sheet};
    ReviewSheet reviewSheet{sheet};
    Recording recording;
    FirstPhrase start{recording, p.monitor, p.lastKit};
    TextButton takeLeft, takeRight, addPart, editPart, earlier, later, account, detect, patterns[3];
    TextButton checkKeys, routing;
    KitLink kitLink;
    ComboBox destination, bendRange, click, lead;
    ClickSettings visibleClick;
    Rectangle<int> counter() const {
        return p.standaloneApp() ? Rectangle<int>{494, 325, 207, 32} : Rectangle<int>{588, 325, 281, 32};
    }
    void showClick(bool onboarding) {
        auto& parent = onboarding ? static_cast<Component&>(start) : static_cast<Component&>(*this);
        for (auto* c : {&click, &lead}) {
            if (c->getParentComponent() == &parent)
                continue;
            parent.addChildComponent(c);
            c->setTransform(onboarding ? AffineTransform{} : designScale());
        }
        const auto settings = p.click.settings.load();
        visibleClick = settings;
        bool inputPage = !start.clip && start.path != InputPath::file;
        bool capturePage = onboarding && inputPage;
        lead.setVisible(!onboarding || capturePage);
        click.setVisible(!onboarding || inputPage || bool(start.clip));
        lead.setEnabled(!recording.active());
        click.setEnabled(true);
        lead.setItemEnabled(1, settings.mode != ClickSettings::count);
        click.setItemEnabled(2, settings.bars > 0);
        lead.setSelectedId(settings.bars + 1, dontSendNotification);
        click.setSelectedId(int(settings.mode) + 1, dontSendNotification);
        click.setColour(ComboBox::outlineColourId, settings.mode == ClickSettings::off ? line : accent);
        click.setColour(ComboBox::textColourId, settings.mode == ClickSettings::off ? ink : accent);
        click.setBounds(!onboarding   ? Rectangle<int>{711, 327, 110, 28}
                        : capturePage ? Rectangle<int>{585, 609, 126, 54}
                                      : Rectangle<int>{530, 10, 126, 34});
        lead.setBounds(capturePage ? Rectangle<int>{721, 609, 123, 54} : Rectangle<int>{826, 327, 104, 28});
        if (onboarding) {
            start.hearClick = settings.mode != ClickSettings::off;
            start.repaint();
        }
    }
    ComboBox division;
    Roll roll;
    InstrumentSound sound;
    bool hearingPrint = false;
    void stopPreview() {
        p.preview.stop();
        hearingPrint = false;
        sound.tick(-1);
    }
    TextButton fresh, open, save, example, undo, redo, prev, next, load, arm, promote, clear, join, play, context, mix,
        songPlay, rewind, loop, prints, idea, modes[7], pick, review, generate;
    ComboBox input, reference;
    VoiceMenu voice;
    TextButton focusOnly, ensemble;
    bool allParts = false;
    Source extra;
    ExportButton exportMidi, bandMidiButton;
    TextEditor brief, bars, tempo, meter, length, title;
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
    double estimate = 0;
    Route plan;
    InstrumentSound::Use printUse = InstrumentSound::Use::none;
    Listen listening = Listen::context;
    Activity activity;
    Song submitted;
    struct Previous {
        Generation request;
        Song result;
    };
    std::optional<Previous> previous;
    TextButton again, requestAudio;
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
    static constexpr int width = 1148;
    static constexpr hba::ui::EditorDesign design{1192, 820};
    static String mode(int i) {
        return StringArray{"Continue", "Bridge", "New part", "Transcribe", "Replace", "Split mix", "Vary"}[i];
    }
    bool busy() const { return bool(p.running) || p.capture.state() != State::idle; }
    void add(Component& c, String id, int x, int y, int w, int h = 28) {
        c.setName(id);
        c.setComponentID(id);
        addAndMakeVisible(c);
        c.setBounds(x, y, w, h);
    }
    void button(TextButton& b, String id, int x, int y, int w, std::function<void()> action, int h = 28) {
        add(b, id, x, y, w, h);
        b.setButtonText(id);
        b.onClick = std::move(action);
        b.setMouseCursor(MouseCursor::PointingHandCursor);
    }
    void field(TextEditor& c, String id, int x, int y, int w, String hint, int limit, String allowed = {}, int h = 28) {
        add(c, id, x, y, w, h);
        c.setFont(font(15));
        c.setIndents(8, (h - 16) / 2);
        c.setTextToShowWhenEmpty(hint, quiet);
        c.setInputRestrictions(limit, allowed);
        c.setSelectAllWhenFocused(true);
    }
    void menu(ComboBox& c, String id, int x, int y, int w, StringArray list) {
        add(c, id, x, y, w);
        c.addItemList(list, 1);
        c.setSelectedId(1, dontSendNotification);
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
    int firstPart() const { return view.focus / 5 * 5; }
    int lastPart() const { return std::min(view.count(), firstPart() + 5); }
    int rowHeight() const { return view.count() >= 5 ? 38 : 47; }
    void layoutRows() {
        const int h = rowHeight();
        for (int i = 0; i < maxLanes; ++i) {
            auto& row = rows[i];
            int y = 84 + h * (i % 5);
            auto place = [&](Component& c, int top, int height) {
                c.setVisible(i >= firstPart() && i < lastPart());
                c.setBounds(c.getX(), y + top, c.getWidth(), height);
            };
            place(row.title, 0, h - 20);
            place(row.solo, (h - 26) / 2, 22);
            place(row.mute, (h - 26) / 2, 22);
            place(row.channel, (h - 32) / 2, 28);
            for (auto& cell : row.cells)
                place(cell, 0, h - 4);
        }
    }
    void setupGrid() {
        for (int i = 0; i < maxLanes; ++i) {
            auto& row = rows[i];
            int y = 84 + i * 47;
            String id = String(i + 1) + " ";
            button(row.title, id + "lane", 27, y + 1, 72, [this, i] { choose(i, view.lanes[i].pick); }, 24);
            row.title.setColour(TextButton::buttonColourId, ground);
            button(
                row.mute, id + "Mute", 102, y + 10, 23,
                [this, i] { change([&](Song& s) { s.lanes[i].mute = !s.lanes[i].mute; }); }, 22);
            button(
                row.solo, id + "Solo", 128, y + 10, 23,
                [this, i] { change([&](Song& s) { s.lanes[i].solo = !s.lanes[i].solo; }); }, 22);
            row.mute.setButtonText("M");
            row.solo.setButtonText("S");
            StringArray choices;
            for (int j = 1; j <= 16; ++j)
                choices.add(String(j));
            menu(row.channel, id + "channel", 158, y + 7, 55, choices);
            row.channel.onChange = [this, i] {
                change([&](Song& s) { s.lanes[i].channel = rows[i].channel.getSelectedId(); });
            };
            row.channel.setTooltip("MIDI export channel. Choose distinct channels for a band file.");
            for (int j = 0; j < 6; ++j) {
                auto& cell = row.cells[j];
                button(
                    cell,
                    id + (j == 0   ? String("A")
                          : j == 1 ? String("B")
                                   : "Take " + String(j - 1)),
                    226 + 158 * j, y, 154,
                    [this, i, j] {
                        int slot = index(j);
                        if (slot >= 2 && !view.lanes[i].at(slot)) {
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
                    },
                    43);
                cell.hue = hues[i];
                cell.drag = [this, i, j] { dragMidiFile(&rows[i].cells[j], i, index(j)); };
                cell.setBufferedToImage(true);
            }
        }
    }

  public:
    explicit Editor(Processor& owner) : AudioProcessorEditor(owner), p(owner) {
        setLookAndFeel(&style);
        if (p.book.get().lane().selected())
            status = "Select a take to compare it. Drag a MIDI clip to the DAW or click its export button to save.";

        button(fresh, "New", 191, 12, 55, [this] {
            start.clip.reset();
            p.skipWelcome = false;
            allParts = false;
            previous.reset();
            extra.reset();
            receipt.clear();
            commit(newSong(p.lastKit.get()), "Empty project. Undo restores the previous arrangement.");
        });
        button(open, "Open", 249, 12, 55, [this] { browse(true); });
        button(save, "Save", 307, 12, 55, [this] { guard([this] { write(saveSong(view), "Session", ".afterbar"); }); });
        button(example, "Load example", 370, 12, 103, [this] {
            listening = Listen::context;
            commit(withKit(exampleSong(), p.lastKit.get()),
                   "Example loaded. Play context to hear the seven-bar bridge, or listen to the mix.");
        });
        example.setButtonText("Try example");
        button(undo, "Undo", 492, 12, 53, [this] { history(false); });
        button(redo, "Redo", 549, 12, 53, [this] { history(true); });
        button(account, "OpenAI", 1034, 12, 78, [this] { sheet.open(accountSheet, view); });
        button(detect, "Identify parts", 927, 12, 102, [this] {
            if (!p.account->status().canSend()) {
                sheet.open(accountSheet, view);
                return;
            }
            auto clip = view.lane().selected();
            double seconds = clip->audio.size() / clip->sampleRate;
            identifySheet.open(view, dollars(Usage{int(500 + 230 * seconds), 0, 0, 700}.usd()));
        });
        detect.setTooltip(
            "Select an audio cell. Identify possible instruments and their sound before splitting the mix.");
        button(
            earlier, "Previous parts", 112, 56, 22,
            [this] {
                auto i = firstPart() - 5;
                choose(i, view.lanes[i].pick);
            },
            23);
        button(
            later, "Next parts", 137, 56, 22,
            [this] {
                auto i = firstPart() + 5;
                choose(i, view.lanes[i].pick);
            },
            23);
        earlier.setButtonText("<");
        later.setButtonText(">");
        button(
            prev, "Previous takes", 1108, 56, 28,
            [this] {
                --page;
                refresh();
            },
            23);
        button(
            next, "Next takes", 1140, 56, 28,
            [this] {
                ++page;
                refresh();
            },
            23);
        prev.setButtonText("<");
        next.setButtonText(">");
        setupGrid();
        button(addPart, "Add part", 624, 12, 85, [this] { partSheet.add(view); });
        addPart.setButtonText("+  Part");
        addPart.setColour(TextButton::textColourOffId, accent);
        button(editPart, "Edit part", 713, 12, 78, [this] { partSheet.edit(view); });
        menu(destination, "MIDI out", 797, 12, 125,
             {"MIDI out   /   Off", "MIDI out   /   Focus", "MIDI out   /   All"});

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
        destination.setTooltip("Focus loops one part. All sends every audible MIDI part. Open Help for routing.");
        button(routing, "Routing", 1117, 12, 53, [this] { routingSheet.help(p.guide); });
        routing.setButtonText("Help");
        routing.setTooltip("Audio and MIDI routing for your DAW.");
        add(kitLink, "Kit", 375, 363, 201);
        kitLink.onClick = [this] { voice.open(kitLink); };
        kitLink.setMouseCursor(MouseCursor::PointingHandCursor);
        button(checkKeys, "Check keys", 580, 363, 96, [this] { sheet.open(keysSheet, view); });
        checkKeys.setColour(TextButton::buttonColourId, Colour(0xffff907c).withAlpha(.14f));
        checkKeys.setColour(TextButton::textColourOffId, Colour(0xffffa190));
        checkKeys.setTooltip("A hit in this clip has no key, or two hits share one. Open Custom keys to fix it.");
        menu(division, "Arp rate", 685, 587, 108, {"1/16", "1/8", "1/8 triplet", "1/32"});
        division.setTooltip("Note spacing for the next local pattern. A quarter note is 960 ticks.");
        for (int i = 0; i < 3; ++i) {
            auto name = StringArray{"Up", "Down", "Bounce"}[i];
            button(patterns[i], name, 799 + 88 * i, 587, 83, [this, i, name] {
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
                    tell("Arp written locally from the selected chords. Play mix to compare. No API call.");
                });
            });
            patterns[i].setColour(TextButton::textColourOffId, hues[4]);
            patterns[i].setTooltip("Create a new MIDI take locally with the selected chord notes. No API call.");
        }
        button(takeLeft, "Previous take", 22, 281, 26, [this] { choose(view.focus, view.lane().pick - 1); });
        button(takeRight, "Next take", 187, 281, 26, [this] { choose(view.focus, std::max(2, view.lane().pick + 1)); });
        takeLeft.setButtonText("<");
        takeRight.setButtonText(">");
        takeLeft.setTooltip("Previous take   [     Keeps the current playback position.");
        takeRight.setTooltip("Next take   ]     Keeps the current playback position.");
        field(title, "Name", 52, 281, 131, "Name", 30);
        title.onTextChange = [this] { typed(); };
        button(load, "Import", 226, 281, 73, [this] { browse(false); });
        menu(input, "Input", 310, 281, 87, {"MIDI", "Audio", "MIDI x4"});
        field(length, "Capture bars", 404, 281, 43, "bars", 3, "0123456789");
        length.setText("4", false);
        button(arm, "Arm", 485, 281, 58, [this] { record(); });
        field(tempo, "Tempo", 549, 281, 56, "BPM", 7, "0123456789.");
        field(meter, "Meter", 649, 281, 47, "4/4", 5, "0123456789/");
        tempo.onTextChange = meter.onTextChange = [this] { typed(); };
        add(bendRange, "Bend range", 704, 281, 116);
        for (int range = 1; range <= 96; ++range)
            if (validBendRange(range))
                bendRange.addItem(String::fromUTF8("Bend  ±") + String(range) + " st", range);
        bendRange.setTooltip("Match this part to the instrument pitch-bend range in semitones. Set before MIDI "
                             "import or recording. Changing it later rescales MIDI output.");
        bendRange.onChange = [this] {
            change([&](Song& s) {
                s.lane().bendRange = bendRange.getSelectedId();
                tell(String::fromUTF8("Set the receiving instrument to ±") + String(s.lane().bendRange) +
                     " semitones. MIDI files and host output use this range.");
            });
        };
        button(promote, "Use as A", 826, 281, 73, [this] {
            change([](Song& s) {
                auto& l = s.lane();
                l.a = l.selected();
                l.pick = 0;
            });
        });
        button(join, "Join", 905, 281, 45, [this] {
            listening = Listen::clip;
            change([](Song& s) {
                auto& l = s.lane();
                std::vector<const Clip*> sections;
                for (int slot : l.context(l.pick))
                    sections.push_back(l.at(slot).get());
                l.add(joined(sections), "Joined", {}, 0, standalone);
            });
        });
        button(clear, "Clear", 956, 281, 49, [this] {
            change([](Song& s) {
                auto& l = s.lane();
                if (l.pick == 0)
                    l.a.reset();
                else if (l.pick == 1)
                    l.b.reset();
                else {
                    l.eraseTake();
                }
            });
        });
        add(voice, "Voice", 1011, 281, 159);
        addVoices(voice);
        voice.setTooltip("Polyphonic and Mono guide the voicing. A drum kit sets the keys MIDI out, clip drag and "
                         "export send.");
        voice.customKeys = [this] { sheet.open(keysSheet, view); };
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
        button(rewind, "Rewind", 430, 327, 78, [this] { seek(0); });
        rewind.setTooltip("Play from the start of this view. Click the bar ruler to start anywhere.");
        button(loop, "Loop", 512, 327, 61, [this] { p.preview.looping = loop.getToggleState(); });
        loop.setClickingTogglesState(true);
        loop.setToggleState(p.preview.looping, dontSendNotification);
        loop.setTooltip("Repeat this whole preview, including any source and landing.");
        button(play, "Play clip", 22, 327, 90, [this] { listen(Listen::clip); });
        button(context, "Play context", 116, 327, 119, [this] { listen(Listen::context); });
        button(mix, "Play mix", 239, 327, 85, [this] { listen(Listen::mix); });
        button(songPlay, "Play song", 328, 327, 92, [this] { listen(Listen::song); });
        button(prints, "Use prints", 1037, 363, 133, [this] {
            guard([&] {
                bool enable = !prints.getToggleState();
                int tick = p.preview.position.load();
                if (!hearingPrint && tick >= 0)
                    startPreview(roll.sections(), listening, tick, enable);
                prints.setToggleState(enable, dontSendNotification);
                tell(enable ? "Previewing full-length prints. Audio sharing stays as set on each clip."
                            : "Previewing MIDI with guide sounds. Audio sharing stays as set on each clip.");
            });
        });
        prints.setToggleState(true, dontSendNotification);
        mix.setTooltip(
            "Hear the selected clips together. Switch between full-length prints and guide sounds above the roll.");
        prints.setToggleable(true);
        play.setTooltip("Hear the MIDI with a guide sound, or listen to a selected recording.");
        songPlay.setTooltip(
            "Play A, the selected takes and the bridge landing for all audible lanes. Short parts leave space.");
        input.setTooltip("Multichannel MIDI uses the OUT assignments. Select Audio to capture one stem.");
        button(exportMidi, "Export", 883, 327, 139, [this] { exportFile(false); });
        button(bandMidiButton, "Band MIDI", 1027, 327, 143, [this] { exportFile(true); });
        exportMidi.setButtonText("Drag clip MIDI");
        bandMidiButton.setButtonText("Drag all MIDI");
        exportMidi.drag = [this] { dragMidiFile(&exportMidi, view.focus, view.lane().pick); };
        bandMidiButton.drag = [this] { dragMidiFile(&bandMidiButton, -1, 0); };
        for (auto* b : {&exportMidi, &bandMidiButton}) {
            b->setTooltip("Drag into a DAW or click to save a MIDI file.");
            b->setColour(TextButton::textColourOffId, accent);
        }
        for (auto* b : {&play, &mix, &context, &songPlay}) {
            b->setColour(TextButton::buttonOnColourId, panel);
            b->setColour(TextButton::textColourOnId, accent);
        }
        add(sound, "Instrument sound", 22, 536, width, 46);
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
            record(bars);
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
        add(roll, "Piano roll", 22, 397, width, 185);
        roll.setBufferedToImage(true);
        roll.seek = [this](int tick) { seek(tick); };
        roll.setWantsKeyboardFocus(true);
        roll.describe = [this](String msg) { tell(msg); };
        roll.edit = [this](int n, int t, int d, int v) { adjust(n, t, d, v); };
        button(
            idea, "Use idea", 1068, 588, 102,
            [this] {
                change([](Song& s) {
                    auto& l = s.lane();
                    s.brief = l.takes[l.pick - 2].idea;
                });
            },
            24);
        button(pick, "Pick bars", 609, 629, 145, [this] {
            stopPreview();
            pickerSheet.open(view, prints.getToggleState());
        });
        pick.setColour(TextButton::buttonColourId, accent.withAlpha(.17f));
        pick.setColour(TextButton::textColourOffId, accent);
        for (int i = 0; i < int(std::size(modes)); ++i)
            button(
                modes[i], mode(i), 22 + i * 83, 628, 80,
                [this, i] {
                    change([&](Song& s) {
                        if (s.mode != Mode::transcribe && s.mode != Mode::extract && s.mode != Mode::vary)
                            s.bars = barCount();
                        s.mode = Mode(i);
                    });
                },
                30);
        for (auto& b : modes)
            b.setToggleable(true);
        modes[int(Mode::vary)].setTooltip(
            "Generate three versions of a MIDI phrase. Keep timing, dynamics and bends, then pick the best bars.");
        button(focusOnly, "Focus", 608, 629, 63, [this] {
            allParts = false;
            refresh();
        });
        button(ensemble, "All parts", 674, 629, 81, [this] {
            allParts = true;
            refresh();
        });
        focusOnly.setTooltip("Generate a new take on the highlighted row, with the other audible parts as context.");
        ensemble.setTooltip(
            "One request for all eligible unmuted parts, including other pages. Solo to target a group.");
        menu(reference, "Audio reference", 941, 666, 229, {"No extra recording"});
        reference.setTooltip("Include another recording with this request, or select No extra recording to clear it.");
        reference.onChange = [this] {
            int id = reference.getSelectedId() - 2;
            extra = id < 0 ? Source{} : view.lanes.at(id / 2).at(id % 2);
            refresh();
        };
        field(bars, "Output bars", 765, 629, 42, "bars", 2, "0123456789");
        bars.onTextChange = [this] { typed(); };
        button(review, "Review", 850, 629, 110, [this] { refresh(); });
        review.setTooltip(
            "Allow a second paid call with the same inputs only if no usable take survives local checks.");
        review.setClickingTogglesState(true);
        field(brief, "Brief", 22, 703, 904, "Describe the groove, harmony or change you want to hear...", 500, {}, 38);
        brief.setMultiLine(true, true);
        brief.setFont(font(14));
        brief.setIndents(9, 4);
        brief.setSelectAllWhenFocused(false);
        brief.onTextChange = [this] { typed(); };
        button(requestAudio, "Request audio", 22, 748, 164,
               [this] { audioSheet.open(view, requestAudio.getDescription(), plan); });
        requestAudio.setColour(TextButton::textColourOffId, accent);
        button(again, "Regenerate", 972, 629, 198, [this] {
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
        });

        button(generate, "Generate", 942, 698, 228, [this] { run(); }, 48);
        generate.setColour(TextButton::buttonColourId, accent);
        generate.setColour(TextButton::textColourOffId, ground);
        add(start, "First phrase", 0, 0, 1192, 820);
        start.setVisible(false);
        start.standalone = p.standaloneApp();
        if (start.standalone) {
            start.path = InputPath::file;
            menu(click, "Click", 711, 327, 110, {"Click off", "Count only", "Soft click", "Click on"});
            menu(lead, "Count-in", 826, 327, 104, {"Start now", "Count 1 bar", "Count 2 bars"});
            click.setTooltip("Metronome for the count-in, recording, preview and MIDI out. Count only goes quiet when "
                             "recording starts. Use headphones with a mic.");
            lead.setTooltip(
                "Wait this many bars after Arm. Start now skips the count-in. Choose Click off for a silent count.");
            click.onChange = lead.onChange = [this] {
                ClickSettings settings{ClickSettings::Mode(click.getSelectedId() - 1), lead.getSelectedId() - 1};
                if (settings.valid())
                    p.click.settings = settings;
                showClick(start.isVisible());
            };
            play.setBounds(22, 327, 72, 28);
            context.setBounds(98, 327, 99, 28);
            mix.setBounds(201, 327, 70, 28);
            songPlay.setBounds(275, 327, 80, 28);
            rewind.setBounds(363, 327, 65, 28);
            loop.setBounds(432, 327, 52, 28);
            exportMidi.setBounds(941, 327, 112, 28);
            bandMidiButton.setBounds(1058, 327, 112, 28);
        }
        start.routing.onClick = routing.onClick;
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
        partSheet.kitChosen = [this](drums::Kit kit) { remember(voiceItem(Voice::drums, kit)); };
        start.changed = [this] {
            problem = false;
            refresh();
        };
        start.primary.onClick = [this] {
            if (start.path == InputPath::file) {
                browse(false);
                return;
            }
            input.setSelectedId(start.path == InputPath::audio ? 2 : 1, dontSendNotification);
            length.setText(String(start.length.getSelectedId()), false);
            record();
        };
        start.play.onClick = [this] { listen(Listen::clip); };
        start.identify.onClick = [this] {
            if (p.running)
                run(true);
            else {
                stopPreview();
                detect.onClick();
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
        partSheet.commit = [this](Song s) {
            allParts = false;
            listening = Listen::mix;
            if (s.mode == Mode::extract && s.focus == 0)
                listening = Listen::clip;
            auto message = s.mode == Mode::extract
                               ? "Check the parts and mute any unwanted rows before transcribing."
                               : "Layout updated. Use All parts to write the ensemble or choose a single part.";
            commit(std::move(s), message);
        };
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
            if (child->getComponentID().isNotEmpty() && child != &about)
                child->setTransform(designScale());
        about.setBounds(getLocalBounds());
    }
    void paintOverChildren(Graphics& g) override {
        if (start.isVisible() || about.isVisible())
            return;
        if (recording.active() && !sheet.isVisible() && p.captureLane < view.count()) {
            g.addTransform(designScale());
            int slot = p.captureSlot;
            bool many = p.capture.multichannel();
            for (int i = firstPart(); i < lastPart(); ++i)
                if (many || i == p.captureLane)
                    for (int j = 0; j < 6; ++j)
                        if (index(j) == slot)
                            recording.paint(g, rows[i].cells[j].getBounds(), p.printTarget ? "Print" : slotName(slot),
                                            i);
            auto name = many ? String("MIDI inputs") : String(view.lanes[p.captureLane].name);
            recording.paint(g, roll.getBounds(),
                            (p.printTarget ? "Print   /   " + name : name) + "   /   " + slotName(slot));
            g.setColour(paper);
            auto timeBox = counter();
            g.fillRoundedRectangle(timeBox.toFloat(), 4);
            label(g,
                  recording.live      ? recording.timeLeft()
                  : p.standaloneApp() ? recording.waiting()
                                      : String("Waiting for downbeat"),
                  timeBox, 16, recording.colour(), true, Justification::centred);
            if (recording.live) {
                g.setColour(recording.colour());
                g.fillRect(float(timeBox.getX() + 3), 354.f, (timeBox.getWidth() - 6) * recording.trace.progress(),
                           2.f);
                auto grid = recording.trace.grid;
                g.setColour(ground);
                g.fillRect(568, 278, 175, 34);
                label(g, String(grid.bpm) + " BPM     /     " + String(grid.numerator) + "/" + String(grid.denominator),
                      {570, 280, 171, 29}, 16, ink, true, Justification::centred);
            }
            g.setColour(ground);
            g.fillRect(22, 358, 1148, 37);
            label(g,
                  p.printTarget ? (recording.live ? "PRINTING" : "PRINT ARMED")
                                : (recording.live ? "RECORDING" : "ARMED"),
                  {22, 358, 118, 37}, 15, recording.colour(), true);
            label(g,
                  p.printTarget    ? "Recording instrument audio only. MIDI stays intact. Esc cancels."
                  : recording.live ? recording.guidance()
                                   : "Click Armed to cancel and keep the current clip.",
                  {146, 358, 630, 37}, 15, ink);
            label(g,
                  String(recording.trace.bars) + (recording.trace.bars == 1 ? " bar" : " bars") +
                      (recording.trace.audio ? "   /   Audio" : "   /   MIDI"),
                  {851, 358, 309, 37}, 15, recording.colour(), true, Justification::centredRight);
            return;
        }
        if (!sheet.isVisible() && midiTick >= 0 && view.send != Send::off) {
            Graphics::ScopedSaveState save(g);
            g.addTransform(designScale());
            for (int i = firstPart(); i < lastPart(); ++i) {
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
        for (int i = firstPart(); i < lastPart(); ++i) {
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
    String requestLine(float width = 1.e6f) const {
        if (!plan.issue.empty())
            return plan.issue;
        auto& lane = view.lane();
        const auto type = font(14, true);
        auto room = [&](const String& rest) { return width - GlyphArrangement::getStringWidth(type, rest); };
        if (view.mode == Mode::continuation) {
            const String length = "   " + String(plan.bars) + (plan.bars == 1 ? " bar" : " bars");
            if (allParts) {
                StringArray parts;
                for (int i : plan.targets)
                    parts.add(String(view.lanes[i].name) + " " + slotName(plan.from[i]));
                return listText(parts, type, room(length + " each")) + length + " each";
            }
            StringArray steps;
            for (int slot : lane.chain(plan.from[view.focus]))
                steps.add(slotName(slot));
            steps.add("new take");
            const String name = String(lane.name) + "   ";
            return name + chainText(steps, type, room(name + length)) + length;
        }
        StringArray names;
        for (int i : plan.targets)
            names.add(view.lanes[i].name);
        auto tracks =
            names.size() > 5 ? String(names.size()) + " audible parts across all pages" : names.joinIntoString(" + ");
        if (view.mode == Mode::extract)
            return "Experimental    /    " + String(view.lanes[plan.mixLane].name) + " " +
                   slotName(plan.from[plan.mixLane]) + " only    >    " + tracks +
                   "    /    Solo to isolate outputs. Verify by ear.";
        if (view.mode == Mode::vary && singleKey(*lane.selected()))
            return String(lane.name) + " " + slotName(lane.pick) +
                   "    /    One key    >    Three lines from your rhythm. Timing, velocity and bends locked.";
        if (view.mode == Mode::vary)
            return String(lane.name) + " " + slotName(lane.pick) +
                   "    >    Close    /    Lift    /    Twist       Timing, velocity and bends locked.";
        if (allParts)
            return mode(int(view.mode)) + "    /    " + tracks + "    /    " + String(plan.bars) +
                   (plan.bars == 1 ? " bar per part" : " bars per part");
        auto origin = slotName(plan.from[view.focus]);
        String name(lane.name);
        String dest = name + " " + slotName(int(lane.takes.size()) + 2);
        switch (view.mode) {
        case Mode::bridge:
            return name + " " + origin + "    >    " + dest + "    >    B landing";
        case Mode::transcribe:
            return name + " " + origin + " audio    >    " + dest + "    /    Check timing and pitch by ear.";
        case Mode::replace:
            return "Rework " + name + " " + origin + "    >    " + dest + "    /    Original kept.";
        case Mode::part: {
            StringArray sources;
            for (int i = 0; i < view.count(); ++i)
                if (view.lanes[i].at(plan.from[i]))
                    sources.add(String(view.lanes[i].name) + " " + slotName(plan.from[i]));
            return (sources.isEmpty() ? String("Your brief") : sources.joinIntoString(" + ")) + "    >    " + dest +
                   (lane.a ? String{} : "    /    Also fills source A.");
        }
        default:
            return {};
        }
    }
    String caption() const {
        auto& lane = view.lane();
        auto c = lane.selected();
        const Take* take = lane.pick >= 2 ? &lane.takes[lane.pick - 2] : nullptr;
        String caption = String(lane.name) + "   /   " + slotName(lane.pick);
        if (take)
            caption += "   /   " + String(take->name);
        if (c)
            caption += "   /   " + (c->notes.empty() ? String(c->right.empty() ? "Mono audio" : "Stereo audio")
                                                     : noteCount(c->notes.size()));
        if (c && !c->bends.empty())
            caption += String::fromUTF8("   /   Bend ±") + String(lane.bendRange) + " st";
        if (take && take->dollars > 0)
            caption += "   /   " + dollars(take->dollars);
        return caption;
    }
    static int separator() { return GlyphArrangement::getStringWidthInt(font(14, true), "   /   "); }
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
        for (int y : {51, 317, 619, 782}) {
            g.setColour(line);
            g.fillRect(0, y, design.extent.width, 1);
        }
        auto head = [&](String text, int x, int w) { label(g, text, {x, 52, w, 32}, 12, muted, true); };
        auto& focus = view.lane();
        g.setColour(hues[view.focus].withAlpha(.07f));
        g.fillRoundedRectangle(21, 83 + rowHeight() * (view.focus % 5), 195, rowHeight() - 2, 4);
        const auto steps = focus.chain(focus.pick);
        auto onLine = [&](int slot) { return std::find(steps.begin(), steps.end(), slot) != steps.end(); };
        auto column = [&](int slot) { return slot < 2 ? slot : slot - page; };
        auto shown = [&](int slot) { return slot < 2 || (column(slot) >= 2 && column(slot) < 6); };
        for (int slot : steps)
            if (slot != focus.pick && shown(slot)) {
                g.setColour(hues[view.focus].withAlpha(.5f));
                g.fillRect(227 + column(slot) * 158, 78, 152, 1);
            }
        if (shown(focus.pick)) {
            g.setColour(hues[view.focus]);
            g.fillRoundedRectangle(227 + column(focus.pick) * 158, 78, 152, 2, 1);
        }
        head("PARTS   " + String(firstPart() + 1) + "-" + String(lastPart()) + " / " + String(view.count()), 22, 103);
        head("OUT", 165, 42);
        for (int slot = 0; slot < 2; ++slot) {
            const String heading = slot == 0 ? "A    /    SOURCE" : "B    /    LANDING";
            if (onLine(slot) && slot != focus.pick)
                label(g, heading, {233 + slot * 158, 52, 143, 32}, 12, hues[view.focus], true);
            else
                head(heading, 233 + slot * 158, 143);
        }
        for (int j = 0; j < 4; ++j) {
            const int slot = page + j + 2;
            auto heading = "TAKE    " + String(slot - 1).paddedLeft('0', 2);
            const Rectangle<int> box{549 + j * 158, 52, j < 3 ? 143 : 80, 32};
            if (focus.pick == slot && steps.size() > 1) {
                StringArray names;
                for (int step : steps)
                    names.add(stepName(step));
                label(g, chainText(names, font(11, true), float(box.getWidth())), box, 11, hues[view.focus], true);
            } else if (focus.pick == slot)
                label(g, heading + "  /  EDIT", box.withWidth(103), 11, hues[view.focus], true);
            else if (onLine(slot))
                label(g, heading, box.withWidth(98), 12, hues[view.focus], true);
            else
                head(heading, 549 + j * 158, 98);
        }
        for (int i = firstPart(); i < lastPart(); ++i) {
            g.setColour(hues[i].withAlpha(view.focus == i ? 1.f : .3f));
            g.fillRect(22, 88 + (i % 5) * rowHeight(), view.focus == i ? 3 : 1, rowHeight() - 12);
            auto& track = view.lanes[i];
            String value = !track.selected() ? "EMPTY"
                           : track.pick == 0 ? "A"
                           : track.pick == 1 ? "B"
                                             : "TAKE  " + String(track.pick - 1).paddedLeft('0', 2);
            label(g, value, {27, 62 + (i % 5 + 1) * rowHeight(), 72, 17}, 11,
                  view.focus == i   ? hues[i]
                  : view.audible(i) ? muted
                                    : quiet,
                  view.focus == i, Justification::centred);
        }
        if (recording.active() && p.printTarget)
            label(g,
                  "Print audio   /   " + String(recording.trace.bars) + (recording.trace.bars == 1 ? " bar" : " bars"),
                  {310, 281, 167, 28}, 15, recording.colour(), true, Justification::centred);
        else
            label(g, "bars", {452, 281, 32, 28}, 13, muted);
        label(g, "BPM", {610, 281, 36, 28}, 12, muted);
        auto& lane = view.lane();
        auto c = lane.selected();
        const Take* take = lane.pick >= 2 ? &lane.takes[lane.pick - 2] : nullptr;
        auto hue = hues[view.focus];
        bool playing = roll.playhead >= 0;
        auto& path = roll.sections();
        auto grid = path.empty() ? view.grid : path.front().clip->grid;
        int beat = grid.ticks() / grid.numerator;
        int tick = std::max(0, roll.playhead);
        auto digits = [](int value, int width = 2) { return String(value).paddedLeft('0', width); };
        auto position = digits(1 + tick / grid.ticks()) + " . " + digits(1 + tick % grid.ticks() / beat) + " . " +
                        digits(tick % beat, 3);
        g.setColour(paper);
        auto timeBox = counter();
        g.fillRoundedRectangle(timeBox.toFloat(), 4);
        int x = timeBox.getX() + 12;
        g.setColour(playing ? accent : quiet);
        if (playing) {
            Path arrow;
            arrow.addTriangle(float(x), 335, float(x), 347, float(x + 9), 341);
            g.fillPath(arrow);
        } else
            g.fillRect(x, 337, 8, 8);
        label(g, position, {x + 18, 325, 126, 32}, p.standaloneApp() ? 16 : 18, playing ? accent : ink, true);
        label(g,
              path.empty() ? "NO CLIP"
                           : String(roll.ticks() / grid.ticks()) + (roll.ticks() == grid.ticks() ? " BAR" : " BARS"),
              timeBox.withTrimmedRight(10).removeFromRight(65), 12, muted, true, Justification::centredRight);
        label(g, "EDITING", {22, 360, 62, 34}, 11, muted, true);
        const int captionEnd = kitLink.isVisible() ? kitLink.getX() - separator() : 589;
        label(g, caption(), {87, 360, captionEnd - 87, 34}, 14, hue, true);
        if (kitLink.isVisible())
            label(g, "/", {captionEnd, 360, separator(), 34}, 14, hue, true, Justification::centred);
        auto scope = StringArray{"Clip", "Context", "Mix", "Song"}[int(listening)];
        StringArray now;
        for (int i = 0; i < view.count(); ++i)
            if (auto* seg = roll.playing(i))
                now.add(String(view.lanes[i].name) + " " + slotName(seg->slot));
        label(g, playing ? "PLAYING" : "PREVIEW", {597, 360, 65, 34}, 11, playing ? accent : muted, true);
        label(g,
              scope + "   /   " +
                  (playing ? (now.isEmpty() ? "Rest"
                              : now.size() > 4
                                  ? String(now.size()) + " parts   /   " +
                                        (roll.playing(view.focus)
                                             ? String(lane.name) + " " + slotName(roll.playing(view.focus)->slot)
                                             : "Focused part resting")
                                  : now.joinIntoString("   +   "))
                           : (path.empty() ? String("Choose a clip to listen")
                                           : String("Click the ruler to play from any beat"))),
              {664, 360, prints.isVisible() ? 365 : 506, 34}, 13, playing ? ink : muted, playing);
        bool hasIdea = take && !take->idea.empty();
        String hint;
        switch (view.mode) {
        case Mode::continuation:
            if (p.recovered)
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
        if (view.lane().arpSource >= 0 && !hasIdea)
            hint = patterns[0].isEnabled()
                       ? "Build an arp locally from " + String(view.lanes[view.lane().arpSource].name) + " " +
                             slotName(view.lanes[view.lane().arpSource].pick) + " or generate below."
                       : "Select pitched MIDI on " + String(view.lanes[view.lane().arpSource].name) +
                             " for local patterns.";
        if (hasIdea || hint.isNotEmpty())
            label(g, hasIdea ? "NEXT IDEA" : "WORKFLOW", {22, 582, 94, 37}, 12, quiet, true);
        label(g, hasIdea ? String(take->idea) : hint, {117, 582, view.lane().arpSource >= 0 ? 563 : 940, 37}, 15,
              hasIdea ? ink : muted);
        if (view.mode == Mode::extract)
            label(g, "Audible outputs", {608, 628, 147, 30}, 14, hues[view.focus], true, Justification::centred);
        label(g, "bars", {812, 628, 39, 30}, 14, muted);
        g.setColour((plan.issue.empty() ? hue : hues[0]).withAlpha(.065f));
        g.fillRoundedRectangle(22, 666, 1148, 28, 4);
        label(g, plan.issue.empty() ? "REQUEST" : "NEEDS INPUT", {33, 666, 97, 28}, 11,
              plan.issue.empty() ? hue : hues[0], true);
        const Rectangle<int> request{132, 666, reference.isVisible() ? 800 : 1025, 28};
        label(g, requestLine(float(request.getWidth())), request, 14, plan.issue.empty() ? ink : hues[0], true);

        label(
            g,
            String(requestAudio.isVisible() ? "OpenAI   /   " : "Generation sends context to OpenAI GPT-6.3 Astra. ") +
                (review.getToggleState() ? "Up to two paid calls." : "One paid call."),
            requestAudio.isVisible() ? Rectangle<int>{197, 744, 313, 36} : Rectangle<int>{22, 744, 510, 36}, 13, muted);
        label(g, receipt, {515, 744, 439, 36}, 13, ink, false, Justification::centredRight);

        label(g, plan.issue.empty() ? "Est. " + dollars(estimate) + " USD" : String("No request"), {952, 744, 218, 36},
              14, accent, true, Justification::centredRight);
        g.setColour(recording.active() ? recording.colour() : problem ? Colour(0xffff907c) : accent);
        g.fillEllipse(23, 798, 6, 6);
        label(g, status, {40, 783, 1128, 37}, 14, problem ? Colour(0xffffa190) : ink);
    }
    bool keyPressed(const KeyPress& k) override {
        if (about.isVisible())
            return about.keyPressed(k);
        if (sheet.isVisible())
            return sheet.keyPressed(k);
        if (!p.standaloneApp() && k.getKeyCode() == KeyPress::spaceKey)
            return false;
        if (k.getKeyCode() == KeyPress::escapeKey && recording.active()) {
            record();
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
        const bool hover = sound.isVisible() && sound.getBoundsInParent().contains(x, y) && files.size() == 1 &&
                           File(files[0]).hasFileExtension(".wav");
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
            if (auto cell = printCell(files, x, y)) {
                attachWav(File(files[0]), view, cell->first, index(cell->second));
                return;
            }
            if (sound.isVisible() && sound.getBoundsInParent().contains(x, y)) {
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
    void typed() {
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
        if (title.getText().trim().isNotEmpty())
            (l.pick >= 2 ? l.takes[l.pick - 2].name : l.name) = title.getText().toStdString();
        if (s == view)
            return;
        if (p.standaloneApp() && s.send != Send::off && s.grid != view.grid && !syncOutput(s))
            destination.setSelectedId(1, dontSendNotification);
        view = s;
        updatePlan();
        auto& row = rows[view.focus];
        row.title.setButtonText(view.lane().name);
        int j = view.lane().pick - page;
        if (view.lane().pick >= 2 && j >= 2 && j < 6)
            row.cells[j].setButtonText(title.getText());
        p.book.push(s, 1, Time::currentTimeMillis());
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
        const bool single = singleContinuation();
        const String primary = "Continue from " + slotName(origin.lane().pick);
        auto audio = audioList(origin, plan);
        Route secondary;
        if (actions.other)
            secondary = route(actions.other->origin, band, actions.other->extra);
        const bool available = actions.other && secondary.issue.empty();
        const String price =
            available
                ? "   " + dollars(forecast(actions.other->origin, band, review.getToggleState(), actions.other->extra))
                : String{};
        const int before = actions.other ? actions.other->origin.lane().pick : standalone;
        const String retry = "Another after " + slotName(before);
        String other = single ? retry : String("Regenerate");
        if (single && GlyphArrangement::getStringWidth(style.getTextButtonFont(again, again.getHeight()),
                                                       other + price) > float(again.getWidth() - 12))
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
        estimate = forecast(origin, band, review.getToggleState(), actions.main.extra);
        String name = band || view.mode == Mode::extract
                          ? String(plan.targets.size()) + (plan.targets.size() == 1 ? " part" : " parts")
                          : String(view.lane().name);
        String action = view.mode == Mode::part      ? "Write"
                        : view.mode == Mode::extract ? "Split into"
                                                     : mode(int(view.mode));
        if (view.mode == Mode::extract && plan.targets.size() == 1) {
            action = "Transcribe";
            name = view.lanes[plan.targets.front()].name;
        }
        generate.setEnabled(p.capture.state() == State::idle && (bool(p.running) || plan.issue.empty()));
        generate.setButtonText(bool(p.running)                ? "Cancel request"
                               : view.mode == Mode::vary      ? "Write 3 takes"
                               : single && plan.issue.empty() ? primary
                               : plan.issue.empty()           ? action + " " + name
                                                              : "Generate");
        generate.setTitle(generate.getButtonText());
        generate.setTooltip(bool(p.running) ? "Cancel this request with Escape. Charges may still apply."
                                            : "Send the selected music to OpenAI. The estimate uses uncached input.");
        generate.setDescription(requestLine());
        generate.setColour(TextButton::buttonColourId, bool(p.running)      ? line
                                                       : plan.issue.empty() ? hues[view.focus]
                                                                            : line);
        generate.setColour(TextButton::textColourOffId, !p.running && plan.issue.empty() ? ground : ink);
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
            for (auto* child : getChildren())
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
        for (auto* child : getChildren())
            if (child != &about)
                child->setEnabled(free);
        arm.setEnabled(!p.running && (l.pick <= 1 || p.capture.state() != State::idle));
        recording.update(p.capture);
        if (recording.active()) {
            auto& t = recording.trace;
            if (!p.printTarget) {
                input.setSelectedId(p.capture.multichannel() ? 3 : t.audio ? 2 : 1, dontSendNotification);
                length.setText(String(t.bars), false);
            }
            if (onboarding && p.firstBend) {
                start.path = t.audio ? InputPath::audio : InputPath::midi;
                start.length.setSelectedId(t.bars, dontSendNotification);
                start.bend.setSelectedId(p.firstBend, dontSendNotification);
                if (t.leadBars >= 0) {
                    start.tempo.setText(String(t.grid.bpm), false);
                    start.meter.setText(String(t.grid.numerator) + "/" + String(t.grid.denominator), false);
                }
            }
        }
        input.setVisible(!onboarding && !(recording.active() && p.printTarget));
        length.setVisible(input.isVisible());
        recording.button(arm, true);
        layoutRows();
        addPart.setEnabled(free && view.count() < maxLanes);
        earlier.setEnabled(free && firstPart() > 0);
        later.setEnabled(free && lastPart() < view.count());
        destination.setSelectedId(1 + int(view.send), dontSendNotification);
        destination.setColour(ComboBox::outlineColourId, view.send == Send::off ? line : accent);
        detect.setEnabled(free && c && !c->audio.empty());
        link();
        input.changeItemText(3, "MIDI x" + String(view.count()));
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
        for (auto* b : {&focusOnly, &ensemble}) {
            b->setEnabled(free);
            b->setVisible(view.mode != Mode::extract && view.mode != Mode::vary);
            b->setToggleable(true);
            b->setToggleState(b == &ensemble ? allParts : !allParts, dontSendNotification);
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
            r.channel.setSelectedId(lane.channel, dontSendNotification);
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
                b.repaint();
            }
        }
        auto set = [](TextEditor& e, String value) {
            if (e.getText() != value)
                e.setText(value, false);
        };
        set(title, take ? l.takes[l.pick - 2].name : l.name);
        title.setTooltip(take ? "Rename the selected take" : "Rename the lane");
        set(tempo, String(view.grid.bpm));
        set(meter, String(view.grid.numerator) + "/" + String(view.grid.denominator));
        set(brief, view.brief);
        set(bars, fixedLength ? (plan.bars ? String(plan.bars) : String{}) : String(view.bars));
        bars.setEnabled(free && !fixedLength);
        bendRange.setSelectedId(l.bendRange, dontSendNotification);
        bendRange.setColour(ComboBox::outlineColourId, c && !c->bends.empty() ? hues[view.focus] : line);
        voice.setSelectedId(voiceItem(l), dontSendNotification);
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
            const int link = kitLink.bestWidth(), more = check ? checkKeys.getWidth() + 6 : 0;
            const int x = 87 +
                          std::min(GlyphArrangement::getStringWidthInt(font(14, true), caption()),
                                   589 - 87 - separator() - link - more) +
                          separator();
            kitLink.setBounds(x, 363, link, 28);
            checkKeys.setTopLeftPosition(x + link + 6, 363);
            checkKeys.setVisible(check);
        }
        for (int i = 0; i < int(std::size(modes)); ++i)
            modes[i].setToggleState(Mode(i) == view.mode, dontSendNotification);
        review.setButtonText(review.getToggleState() ? "Review on" : "Review off");
        load.setEnabled(free && !take);
        promote.setEnabled(free && c && l.pick != 0);
        clear.setEnabled(free && bool(c));
        takeLeft.setEnabled(free && l.pick > 2);
        takeRight.setEnabled(free && !l.takes.empty() && l.pick < int(l.takes.size()) + 1);
        exportMidi.setEnabled(free && midi);
        exportMidi.setTooltip("Drag into a DAW or click to save a MIDI file" + keysWritten(view.focus) + ".");
        const bool audition = free || bool(p.running);
        play.setEnabled(audition && bool(c));
        const auto sections = l.context(l.pick);
        const bool sequence = take && sections.size() > 1;
        bool song = false;
        for (int i = 0; i < view.count(); ++i) {
            const auto& track = view.lanes[i];
            if (view.audible(i) && track.pick >= 2 && track.chain(track.pick).size() > 1)
                song = true;
        }
        songPlay.setEnabled(audition && song);
        mix.setEnabled(audition && !timeline(view, Listen::mix).empty());
        context.setEnabled(audition && sequence);
        join.setEnabled(free && sequence && std::all_of(sections.begin(), sections.end(), [&](int slot) {
                            return !l.at(slot)->notes.empty();
                        }));
        idea.setEnabled(free && take && !l.takes[l.pick - 2].idea.empty());
        if (free && ((listening == Listen::song && !song) || (listening == Listen::context && !sequence)))
            listening = Listen::clip;
        bandMidiButton.setButtonText(listening == Listen::song ? "Drag full song" : "Drag all MIDI");
        bandMidiButton.setTooltip("Drag one Type 1 MIDI file with separate tracks" + keysWritten(-1) +
                                  ". Click to save.");
        bandMidiButton.setColour(TextButton::buttonColourId, accent.withAlpha(.15f));
        sound.setVisible(!onboarding && midi && !recording.active());
        if (!onboarding)
            sound.display(l, printUse);
        roll.setBounds(22, 397, width, sound.isVisible() ? 136 : 185);
        roll.display(view, listening);
        StringArray printed;
        if (listening != Listen::clip)
            for (const auto& part : roll.sections())
                if (part.clip->alignedPrint())
                    printed.add("Track " + String(part.lane + 1) + " " + String(view.lanes[part.lane].name) + " " +
                                slotName(part.slot));
        prints.setVisible(!printed.isEmpty() && !recording.active());
        prints.setEnabled(audition);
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
        play.setToggleState(listening == Listen::clip && bool(c), dontSendNotification);
        context.setToggleState(listening == Listen::context && sequence, dontSendNotification);
        mix.setToggleState(listening == Listen::mix, dontSendNotification);
        songPlay.setToggleState(listening == Listen::song, dontSendNotification);
        p.monitor.enabled = sheet.showing(printSheet) || (onboarding && !start.clip && start.path != InputPath::file &&
                                                          !recording.active() && !sheet.isVisible());
        if (onboarding) {
            for (auto* child : getChildren())
                if (child != &start && child != &sheet && child != &about)
                    child->setVisible(false);
            start.setEnabled(true);
            start.hostIndex = p.guide;
            start.sync(p.account->status().connected(), bool(p.running), problem ? status : String{});
            if (!sheet.isVisible())
                start.toFront(false);
        }
        if (p.standaloneApp())
            showClick(onboarding);
        brief.setVisible(!onboarding && !p.running);
        activity.setVisible(bool(p.running));
        if (p.running) {
            const bool cancelling = activity.cancelled();
            activity.setBounds(onboarding ? Rectangle<int>{252, 731, 846, 52} : Rectangle<int>{22, 698, 904, 48});
            activity.setEnabled(true);
            activity.toFront(false);
            if (cancelling) {
                auto& button = onboarding ? start.identify : generate;
                button.setButtonText("Cancelling...");
                button.setEnabled(false);
            }
        }
        if (sheet.isVisible()) {
            for (auto* c : getChildren())
                if (c != &sheet)
                    c->setEnabled(false);
            sheet.toFront(false);
        } else {
            wordmark.setEnabled(true);
            start.wordmark.setEnabled(true);
        }
        if (about.isVisible()) {
            for (auto* c : getChildren())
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
                 : what == Listen::context ? "Playing the complete phrase in order."
                                           : "Playing the selected clip.");
        });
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
    void record(int printBars = 0) {
        if (p.capture.state() != State::idle) {
            p.cancelCapture = true;
            collect();
            return;
        }
        guard([&] {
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
            if (!printBars && input.getSelectedId() == 3)
                for (int i = 0; i < view.count(); ++i)
                    channels[i] = view.lanes[i].channel;
            auto target = printBars ? view.lane().selected() : Source{};
            if (printBars && (!target || target->notes.empty()))
                throw Error("Select a MIDI clip to print.");
            const auto countIn =
                p.standaloneApp() ? std::optional{target ? target->grid : grid(start.isVisible())} : std::nullopt;
            p.capture.arm(printBars ? printBars : length.getText().getIntValue(),
                          printBars || input.getSelectedId() == 2, p.sampleRate, channels, countIn,
                          p.click.settings.load().bars);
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
            message += slot ? ". Play clip to check the bridge landing."
                            : ". Play clip to listen. Choose Transcribe for one part or Split mix for several.";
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
            status = "Check input routing. Incoming MIDI channels must match OUT.";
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
                tell(
                    !pick.isEnabled()
                        ? "Three takes ready. Turn on Loop and Play mix. Compare with [ and ]."
                        : "Three takes ready. Loop Play mix to compare with [ and ]. Pick bars combines them locally.");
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
            recording.button(arm, true);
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
            showClick(start.isVisible());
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
                for (auto* b : {&play, &mix, &context, &songPlay}) {
                    b->setColour(TextButton::buttonOnColourId, now < 0 ? panel : accent);
                    b->setColour(TextButton::textColourOnId, now < 0 ? accent : ground);
                }
            roll.playhead = now;
            repaint();
            if (now < 0 && status.startsWith("Playing"))
                tell("Preview finished. Click the ruler to audition a section.");
            play.setButtonText(now >= 0 && listening == Listen::clip ? "Stop clip" : "Play clip");
            context.setButtonText(now >= 0 && listening == Listen::context ? "Stop context" : "Play context");
            songPlay.setButtonText(now >= 0 && listening == Listen::song ? "Stop song" : "Play song");
            mix.setButtonText(now >= 0 && listening == Listen::mix ? "Stop mix" : "Play mix");
        }
    }
};
juce::AudioProcessorEditor* Processor::createEditor() { return new Editor(*this); }
} // namespace afterbar
