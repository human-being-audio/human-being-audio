// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Editor.h"
#include "Guide.h"
#include "MapsPanel.h"
#include "KitPage.h"
#include "Header.h"
#include "Legend.h"
#include "SoundList.h"
#include "Stage.h"
#include "KindredData.h"
#include <hba/host/about_page.h>
#include <hba/host/audio_files.h>
#include <hba/ui/editor_size.h>
#include <algorithm>

namespace kd {
using namespace ui;
namespace {
constexpr hba::ui::EditorDesign design{1404, 936};

struct TipStyle final : juce::LookAndFeel_V4 {
    static juce::TextLayout layout(const Text& tip) {
        juce::AttributedString content;
        content.setLineSpacing(2);
        content.setWordWrap(juce::AttributedString::byWord);
        content.append(tip, font(type::small), ink);
        juce::TextLayout result;
        result.createLayout(content, 320);
        return result;
    }
    juce::Rectangle<int> getTooltipBounds(const Text& tip, juce::Point<int> pos, juce::Rectangle<int> parent) override {
        const auto lines = layout(tip);
        const auto w = juce::roundToInt(std::ceil(lines.getWidth())) + 24;
        const auto h = juce::roundToInt(std::ceil(lines.getHeight())) + 16;
        const int x = pos.x + 18 + w < parent.getRight() ? pos.x + 18 : pos.x - 18 - w;
        const int y = pos.y + 24 + h < parent.getBottom() ? pos.y + 24 : pos.y - 18 - h;
        return juce::Rectangle<int>(x, y, w, h).constrainedWithin(parent.reduced(6));
    }
    void drawTooltip(Canvas& g, const Text& tip, int w, int h) override {
        const Rect r{0, 0, static_cast<float>(w), static_cast<float>(h)};
        card(g, r);
        layout(tip).draw(g, r.reduced(12, 8));
    }
};
} // namespace

hba::host::StudioAboutConfig aboutKindred() {
    // The logotype's view box is 1400.5 by 334: the mark's square and the name beside it.
    auto config = hba::host::kitAboutConfig(1400.5f / 334.f);
    config.wordmarkData = KindredData::kindredlogotypeondark_svg;
    config.wordmarkSize = static_cast<std::size_t>(KindredData::kindredlogotypeondark_svgSize);
    config.monogramData = KindredData::kindredtile_svg; // the app icon's tile, as every kit product's About
    config.monogramSize = static_cast<std::size_t>(KindredData::kindredtile_svgSize);
    config.headline = "A map of the sounds on your computer";
    config.body = "Pin a sound and hear its closest kin, by the whole sound or by its attack, body or tail.";
    config.accessibilitySuffix = ". Local sample map and one-shot browser.";
    return config;
}

struct Editor::View final : juce::Component, private juce::Timer, juce::FileDragAndDropTarget {
    Editor& owner;
    Processor& host;
    Browser& browser;
    Highlight state;
    Header bar;
    ui::Stage stage;
    Rail list;
    Legend legend;
    Light light;
    KitPage kit;
    Guide guide;
    MapsPanel maps;
    hba::host::StudioAboutPage about{aboutKindred()};
    Segments switcher, kitSections;
    Action plus, minus, fit, notice, choose, midi;
    TipStyle tipStyle;
    juce::TooltipWindow tooltips;
    bool dropping = false, editing = false;
    std::uint64_t rev = 0;
    Text status;
    double lastTick = 0;
    View(Editor& e, Processor& p)
        : owner(e), host(p), browser(p.browser()), bar(p, browser), stage(browser, state), list(browser, state),
          legend(browser), kit(browser, p.sampler), guide(browser), maps(browser), tooltips(&e, 680) {
        tooltips.setOpaque(false);
        tooltips.setLookAndFeel(&tipStyle);
        setOpaque(true);
        setFocusContainerType(FocusContainerType::focusContainer);
        addAndMakeVisible(bar);
        addAndMakeVisible(stage);
        addAndMakeVisible(list);
        addAndMakeVisible(legend);
        addChildComponent(kit);
        list.onHover = [this](Id i) { stage.hover(i); };
        stage.onHover = [this](Id prior) { list.refreshPlayback(prior); };
        maps.onDismiss = [this] {
            enable(true);
            focusStage();
        };
        bar.open = guide.choose = [this] { openFolder(); };
        bar.help = [this] { show(false); };
        bar.about = guide.about = [this] {
            setVisible(false);
            about.open();
        };
        about.onClosed = [this] {
            setVisible(true);
            focusStage();
        };
        list.showInfo = [this] { show(true); };
        guide.onDismiss = [this] {
            enable(true);
            focusStage();
        };
        bar.leave = [this] { focusStage(); };
        owner.addChildComponent(about);

        const Text hint = browser.standalone() ? " Press M to switch views." : "";
        switcher.setup(
            {{"Map", "Explore the whole library." + hint, {}},
             {"Nearby", "Compare eight matches around your pin." + hint, {}},
             {"Kit", "Play a six-pad kit with General MIDI notes.", {}}},
            [this](int n) {
                if (n == 2)
                    browser.showKit();
                else
                    browser.view(n == 1);
            },
            true);
        addAndMakeVisible(switcher);
        kitSections.setup({{"Pads", "Kit grid with locks and swaps.", {}},
                           {"Sample", "Set start, end, loop and duration.", {}},
                           {"Envelope", "Shape the amplitude directly over the sound.", {}}},
                          [this](int i) { kit.expand(i); });
        kit.onExpand = [this](int i) { kitSections.select(i); };
        kitSections.useTools();
        addChildComponent(kitSections);
        midi.setup(
            *this, "midiTarget", "MIDI destination",
            [this](Canvas& g, Rect r, bool hot) {
                const bool armed = browser.session().kitMidi;
                if (hot)
                    panel(g, r, 3, hoverWash);
                const float used = caps(g, "MIDI", r.withTrimmedLeft(12));
                text(g, armed ? "Kit" : "Map", r.withTrimmedLeft(24 + used), type::body, ink, medium);
                symbol(g, Shape::loop, {r.getRight() - 28, r.getCentreY() - 8, 16, 16}, hot ? ink : tertiary);
            },
            [this] { browser.routeMidi(!browser.session().kitMidi); });
        auto control = [this](Action& a, Shape which, Text key, Text title, std::function<void()> fn) {
            a.setup(
                *this, key, title, [which](Canvas& g, Rect r, bool hot) { textButton(g, r, {}, hot, false, which); },
                std::move(fn));
        };
        control(plus, Shape::plus, "zoomIn", "Zoom in  (+)", [this] { stage.zoom(1.4f); });
        control(minus, Shape::minus, "zoomOut", "Zoom out  (-)", [this] { stage.zoom(1.f / 1.4f); });
        control(fit, Shape::fit, "fit", browser.standalone() ? "Fit map  (0)" : "Fit map", [this] { stage.fit(); });
        notice.setup(
            *this, "notice", "Dismiss",
            [this](Canvas& g, Rect r, bool hot) {
                card(g, r);
                text(g, status, r.reduced(16, 0).withTrimmedRight(89), type::body, ink);
                text(g, noticeAction(), r.removeFromRight(85), type::body, hot ? ink : secondary, medium,
                     Align::centred);
            },
            [this] {
                if (browser.scanning())
                    browser.cancel();
                else if (browser.canCheckShots())
                    browser.checkShots();
                else if (browser.canRebuild())
                    browser.rebuild();
                else
                    browser.clearNotice();
            });
        choose.setup(
            *this, "choose", "Sound maps",
            [](Canvas& g, Rect r, bool hot) { primaryButton(g, r, "Sound maps", hot, false); }, bar.open);
        addChildComponent(guide);
        addChildComponent(maps);
        setSize(ui::width, ui::height);
        refresh();
        startTimerHz(60);
    }
    ~View() override {
        stopTimer();
        browser.anticipate(none);
        tooltips.setLookAndFeel(nullptr);
    }
    void openFolder(std::vector<juce::File> folders = {}) {
        enable(false);
        maps.show(std::move(folders));
    }
    void focusStage() {
        if (!isShowing())
            return;
        if (kit.isVisible())
            kit.focusPad();
        else
            stage.grabKeyboardFocus();
    }
    void show(bool info) {
        enable(false);
        guide.show(info);
    }
    void enable(bool active) {
        for (auto* c : getChildren())
            if (c != &guide && c != &maps)
                c->setEnabled(active);
        if (active)
            refresh();
    }

    void refresh() {
        rev = browser.revision();
        const bool loaded = browser.library() != nullptr;
        const bool building = (loaded || browser.hasKit()) && browser.session().kit.open;
        const bool map = !building && !browser.session().nearby;
        stage.setVisible(!building);
        list.setVisible(!building);
        kit.setVisible(building);
        kitSections.setVisible(building);
        if (building)
            kit.refresh();
        stage.refresh();
        bar.refresh();
        list.refresh();
        legend.setVisible(map && loaded);
        if (legend.isVisible())
            legend.refresh();
        switcher.select(building ? 2 : map ? 0 : 1);
        switcher.setVisible(loaded || browser.hasKit());
        const auto& session = browser.session();
        midi.setVisible(loaded && (building || session.kitMidi ||
                                   std::any_of(session.kit.hashes.begin(), session.kit.hashes.end(),
                                               [](const Text& h) { return h.isNotEmpty(); })));
        midi.label(session.kitMidi ? "MIDI plays the kit. Switch to pin and nearby sounds."
                                   : "MIDI plays the map. Switch to the drum kit.");
        midi.repaint();
        midi.setTopLeftPosition(building ? 510 : 16, building ? 96 : top + 10);
        for (auto* a : {&plus, &minus, &fit})
            a->setVisible(map && loaded);
        plus.setEnabled(browser.session().zoom < 64);
        minus.setEnabled(browser.session().zoom > 1);
        choose.setVisible(!loaded && !building && !browser.scanning());
        aim(true);
        report();
    }
    // The light follows the pinned sound's family and fades to it.
    void aim(bool animate) {
        const auto* pinned = browser.sound(browser.selected());
        light.aim(pinned && !browser.session().highContrast ? paintFor(pinned) : ink,
                  animate && !browser.session().reduceMotion && isShowing());
        shine();
    }
    void shine() {
        const auto c = light.now();
        bar.setLight(c);
        list.setLight(c);
        switcher.setLight(c);
        kitSections.setLight(c);
        switcher.setMotion(!browser.session().reduceMotion);
        kitSections.setMotion(!browser.session().reduceMotion);
    }
    Text noticeAction() const {
        return browser.scanning()        ? "Cancel"
               : browser.canCheckShots() ? "Check"
               : browser.canRebuild()    ? "Rebuild"
                                         : "Dismiss";
    }
    void report() {
        const auto progress = browser.progress();
        const auto message = progress ? Header::describe(*progress) : browser.notice();
        if (status != message) {
            status = message;
            notice.label(message + " " + noticeAction());
            notice.repaint();
        }
        notice.setVisible(message.isNotEmpty());
    }
    int fastTicks{};
    void timerCallback() override {
        // Shorten only the handoff from a local map open to the first
        // complete drawing. Keep steady-state animation at 60 Hz.
        const auto opening = browser.progress();
        const bool loading = (opening && opening->stage == kd::Stage::opening) ||
                             (stage.isVisible() && browser.library() && !stage.ready());
        if (!loading)
            fastTicks = 0;
        const int interval = loading && fastTicks < 100 ? 5 : 1000 / 60;
        if (interval == 5)
            ++fastTicks;
        if (getTimerInterval() != interval)
            startTimer(interval);
        maps.poll();
        const auto now = juce::Time::getMillisecondCounterHiRes();
        const auto seconds = lastTick > 0 ? (now - lastTick) / 1000. : 0.;
        lastTick = now;
        if (light.step(seconds))
            shine();
        if (browser.revision() != rev)
            refresh();
        if (bar.poll() || host.error().isNotEmpty())
            report();
        if (editing != bar.editing()) {
            editing = !editing;
            bar.repaint();
        }
        if (kit.isVisible()) {
            kit.poll();
            return;
        }
        stage.poll();
        const auto p = host.engine.playback();
        const auto id = browser.playing();
        const float pos = id == none ? -1.f : p.position;
        if (id != state.playing || pos != state.progress) {
            const auto prior = state.playing;
            state.playing = id;
            state.progress = pos;
            stage.refreshPlayback(prior);
            list.refreshPlayback(prior);
        }
    }
    void paint(Canvas& g) override { g.fillAll(ground); }
    void paintOverChildren(Canvas& g) override {
        if (!dropping)
            return;
        auto box = getLocalBounds().toFloat().reduced(15);
        g.fillAll(ground.withAlpha(.8f));
        panel(g, box, 4, juce::Colours::transparentBlack, hairlineStrong);
        text(g, "Drop to map these sounds", box, type::title, ink, bold, Align::centred, -.02f);
    }
    void resized() override {
        bar.setBounds(0, 0, ui::width, top);
        stage.setBounds(0, top, split, ui::height - top);
        list.setBounds(split, top, ui::width - split, ui::height - top);
        switcher.setBounds(Header::tabsX, 0, juce::roundToInt(switcher.naturalWidth(28)), top);
        midi.setBounds(kit.isVisible() ? 510 : 16, kit.isVisible() ? 96 : top + 10, 150, 40);
        kitSections.setBounds(28, 93, 449, 49);
        kit.setBounds(0, 160, ui::width, ui::height - 160);
        const auto foot = top + juce::roundToInt(ui::Stage::mapArea().getBottom());
        legend.setBounds(12, foot, split - 12 - 112, juce::roundToInt(Legend::height));
        minus.setBounds(split - 106, foot + 4, 32, 32);
        plus.setBounds(split - 74, foot + 4, 32, 32);
        fit.setBounds(split - 42, foot + 4, 32, 32);
        notice.setBounds(split / 2 - 300, foot - 60, 600, 44);
        choose.setBounds(juce::roundToInt(centerX) - 80, top + juce::roundToInt(centerY) + 10, 160, 40);
        guide.setBounds(getLocalBounds());
        maps.setBounds(getLocalBounds());
    }

    bool isInterestedInFileDrag(const juce::StringArray& paths) override {
        return !browser.scanning() && !paths.isEmpty() && !guide.isVisible();
    }
    void fileDragEnter(const juce::StringArray&, int, int) override {
        dropping = true;
        repaint();
    }
    void fileDragExit(const juce::StringArray&) override {
        dropping = false;
        repaint();
    }
    void filesDropped(const juce::StringArray& paths, int, int) override {
        dropping = false;
        repaint();
        if (!isInterestedInFileDrag(paths))
            return;
        if (!maps.isVisible() && paths.size() == 1 && hba::host::isAudioFile(paths[0].toStdString())) {
            browser.open(juce::File(paths[0]));
            return;
        }
        std::vector<juce::File> roots;
        for (const auto& path : paths)
            roots.emplace_back(path);
        if (maps.isVisible())
            maps.drop(roots);
        else
            openFolder(std::move(roots));
    }

    bool handle(const juce::KeyPress& k) {
        if (about.isVisible())
            return about.keyPressed(k);
        if (maps.isVisible())
            return maps.keyPressed(k);
        if (guide.isVisible())
            return guide.keyPressed(k);
        const auto code = k.getKeyCode();
        const auto mods = k.getModifiers();
        if (mods.isCommandDown() && code == 'F') {
            bar.find();
            return true;
        }
        if (bar.editing())
            return false;
        const auto* focused = juce::Component::getCurrentlyFocusedComponent();
        if (dynamic_cast<const juce::TextEditor*>(focused) && isParentOf(focused))
            return false;
        if (!browser.standalone() && (mods.isCommandDown() || code == 'M' || code == 'L' ||
                                      (code >= '0' && code <= '9') || code == juce::KeyPress::spaceKey))
            return false;
        if (mods.isCommandDown() && code == 'O') {
            openFolder();
            return true;
        }
        if (mods.isCommandDown() && code == 'Z') {
            if (kit.isVisible())
                kit.stepHistory(mods.isShiftDown());
            else
                browser.history(mods.isShiftDown() ? 1 : -1);
            return true;
        }
        if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
            return false;
        if (kit.isVisible() && code != juce::KeyPress::escapeKey && code != 'M' && code != '/' &&
            k.getTextCharacter() != '?') {
            if (!browser.standalone())
                return false;
            if (code == juce::KeyPress::spaceKey)
                kit.toggleBeat();
            else if (code == 'N')
                kit.newKit();
            else if (code == 'S')
                kit.swapSelected();
            else
                return false;
            return true;
        }
        if (code == juce::KeyPress::escapeKey) {
            kit.cancelPreview();
            browser.stop();
            if (!browser.session().query.isEmpty())
                bar.clear();
        } else if (k.getTextCharacter() == '?')
            show(false);
        else if (code == '/')
            bar.find();
        else if (code == 'M')
            browser.view(!browser.session().nearby);
        else if (code == 'L' && browser.sound(browser.selected())) {
            constexpr auto n = static_cast<int>(matchOrder.size());
            const auto current = matchIndex(browser.session().match);
            browser.focus(matchOrder[static_cast<Id>((current + (mods.isShiftDown() ? n - 1 : 1)) % n)]);
        } else if (code == '[' || code == ']')
            browser.history(code == '[' ? -1 : 1);
        else if (code == 'F' && browser.sound(browser.selected()))
            browser.star(browser.selected(), !browser.starred(browser.selected()));
        else if (code >= '1' && code <= '8')
            browser.playSlot(code - '0');
        else if (code == juce::KeyPress::spaceKey)
            browser.playSlot(0);
        else if (code == '0')
            stage.fit();
        else if (code == '=' || code == '+')
            stage.zoom(1.4f);
        else if (code == '-')
            stage.zoom(1.f / 1.4f);
        else
            return stage.keyPressed(k);
        return true;
    }
};

Editor::Editor(Processor& p) : juce::AudioProcessorEditor(p), view(std::make_unique<View>(*this, p)) {
    setName("Kindred");
    setTitle("Kindred sample map");
    setWantsKeyboardFocus(true);
    addAndMakeVisible(*view);
    setResizable(true, true);
    setResizeLimits(983, 655, 2808, 1872);
    getConstrainer()->setFixedAspectRatio(1.5);
    auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    const auto area = display ? display->userBounds.toNearestInt() : juce::Rectangle<int>(0, 0, 1350, 728);
    const hba::ui::EditorExtent work{area.getWidth(), area.getHeight()};
    const auto s = p.session();
    auto open = hba::ui::scaledExtent(design.extent, hba::ui::openingPercent(design.extent, work) / 100.);
    if (s.width >= 983 && s.height >= 655 && hba::ui::fitsWorkArea({s.width, s.height}, work))
        open = {s.width, s.height};
    setSize(open.width, open.height);
}
Editor::~Editor() = default;
void Editor::resized() {
    if (!view)
        return;
    view->setTransform(juce::AffineTransform::scale(static_cast<float>(getWidth()) / ui::width,
                                                    static_cast<float>(getHeight()) / ui::height));
    view->about.setBounds(getLocalBounds());
    view->browser.resize(getWidth(), getHeight());
}
bool Editor::keyPressed(const juce::KeyPress& k) { return view->handle(k); }
} // namespace kd
