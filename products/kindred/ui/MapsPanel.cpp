// SPDX-License-Identifier: AGPL-3.0-or-later
#include "MapsPanel.h"
#include <cmath>

namespace kd::ui {
namespace {
constexpr int x = 270, y = 194;
const Rect sheet{x, y, 996, 636};
Text number(Id n) { return Text(static_cast<juce::int64>(n)); }
std::pair<Text, Text> progressLabels(const ScanState& scan) {
    Text phase, value;
    switch (scan.stage) {
    case kd::Stage::discover:
        phase = "Finding sounds";
        value = number(scan.done) + " found";
        break;
    case kd::Stage::analyze:
        phase = "Analysing audio";
        value = number(scan.done) + " of " + number(scan.count);
        break;
    case kd::Stage::arrange:
        phase = "Mapping neighbours";
        value = number(scan.count) + " sounds";
        break;
    case kd::Stage::save:
        phase = "Saving map";
        value = number(scan.count) + " sounds";
        break;
    case kd::Stage::qualify:
        phase = "Checking one-shots";
        value = number(scan.done) + " checked";
        break;
    case kd::Stage::opening:
        phase = "Opening saved map";
        break;
    }
    return {phase, value};
}
void bead(Canvas& g, XY p, float radius, Colour c) {
    const auto light = p.translated(-.33f * radius, -.4f * radius);
    juce::ColourGradient fill(c.brighter(.94f), light.x, light.y, c.darker(.56f), p.x + radius, p.y + radius, true);
    fill.addColour(.44, c);
    g.setGradientFill(fill);
    g.fillEllipse(p.x - radius, p.y - radius, 2 * radius, 2 * radius);
    g.setColour(ink.withAlpha(.64f));
    g.fillEllipse(light.x - radius * .21f, light.y - radius * .21f, radius * .42f, radius * .42f);
}
} // namespace
// The count drives the settled dots. Wall time moves only the wave and travelling lights.
void drawFormation(Canvas& g, Rect r, const ScanState& scan, float seconds, bool reduced) {
    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(r.toNearestInt());
    g.addTransform(juce::AffineTransform::translation(r.getX(), r.getY()));
    const float t = reduced ? 0.f : seconds;
    const float w = r.getWidth(), h = r.getHeight();
    const float portion = scan.stage == kd::Stage::analyze && scan.count
                              ? static_cast<float>(scan.done) / static_cast<float>(scan.count)
                          : scan.stage == kd::Stage::discover ? 0.f
                                                              : 1.f;
    wash(g, {0, 0, w, h}, inset, Colour(0xff1b1931u));
    glow(g, {w * .5f, h * .1f}, h, iris.withAlpha(.09f));
    for (int j = 0; j < 16; ++j) {
        const float depth = static_cast<float>(j) / 15;
        juce::Path wave;
        for (int i = 0; i <= 128; ++i) {
            const float u = static_cast<float>(i) / 128;
            const auto v =
                h * (.63f + .4f * depth) + std::sin(u * 13 + t + depth * 2) * 12 + std::sin(u * 21 - t * .7f) * 6;
            if (!i)
                wave.startNewSubPath(0, v);
            else
                wave.lineTo(u * w, v);
        }
        g.setColour(iris.withAlpha(.07f + .20f * depth));
        g.strokePath(wave, juce::PathStrokeType(1.1f));
    }
    const std::array colours{iris, paintFor(Region::claps), lit, paintFor(Region::kicks), paintFor(Region::toms)};
    for (int i = 0; i < 5; ++i) {
        const float k = static_cast<float>(i);
        const auto c = colours[static_cast<Id>(i)];
        const auto centre = XY{w * (.16f + k * .17f), h * (.33f + .12f * std::sin(k * 1.7f + t * .42f))};
        glow(g, centre, 83, c.withAlpha(.105f));
        for (int j = 0; j < 26; ++j) {
            const float n = static_cast<float>(j);
            const float a = n * 2.39996f + k + t * .055f;
            const float radius = std::sqrt(n) * 11.f;
            const auto p = centre.translated(std::cos(a) * radius, std::sin(a) * radius);
            if (n < portion * 26.f)
                bead(g, p, 6.f, c);
            else {
                g.setColour(c.withAlpha(.25f));
                g.drawEllipse(p.x - 5, p.y - 5, 10, 10, 1);
            }
        }
        if (!reduced && portion < 1) {
            const float travel = std::fmod(t * .55f + k * .31f, 1.f);
            const auto u = w * .5f + (centre.x - w * .5f) * travel;
            const auto v = h - 34 + (centre.y - h + 34) * travel;
            const XY pt{u + std::sin(travel * juce::MathConstants<float>::pi) * (k - 2) * 38, v};
            glow(g, pt, 19, c.withAlpha(.65f));
            bead(g, pt, 6, c);
        }
    }
    symbol(g, Shape::map, {w * .5f - 16, h - 43, 32, 32}, iris);
}

MapsPanel::MapsPanel(Browser& b)
    : browser(b), worker([maps = b.maps()](const Request& job) {
          auto result = std::make_shared<Result>();
          result->serial = job.serial;
          try {
              if (job.task == Task::rename) {
                  maps.rename(job.id, job.title);
                  result->renamed = true;
              } else if (job.task == Task::remove)
                  maps.remove(job.id);
              result->checkedFolders = job.task == Task::folders;
              if (!result->checkedFolders)
                  result->maps = maps.list();
              for (const auto& path : job.paths)
                  if (!path.isDirectory()) {
                      result->error = path.existsAsFile()
                                          ? "Maps use folders. Drop a single sound outside this panel to open it."
                                          : "Folder unavailable. Reconnect it and try again.";
                      break;
                  }
          } catch (const std::exception& e) {
              result->error = Text::fromUTF8(e.what());
          }
          return result;
      }) {
    setComponentID("mapsPanel");
    setTitle("Sound maps");
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setWantsKeyboardFocus(true);
    auto button = [this](Action& a, Text id, Text title, int l, int t, int w, std::function<void()> fn,
                         bool primary = false) {
        a.setup(
            *this, id, title,
            [&a, primary](Canvas& g, Rect r, bool hot) {
                panel(g, r.reduced(1), 9, primary ? (hot ? ink : iris) : (hot ? soft : raised), primary ? iris : line);
                text(g, a.getButtonText(), r, 16, primary ? black : ink, primary ? bold : medium, Align::centred);
            },
            std::move(fn));
        a.setBounds(x + l, y + t, w, 46);
    };
    dismiss.setup(
        *this, "closeMaps", "Close maps",
        [](Canvas& g, Rect r, bool hot) {
            if (hot)
                panel(g, r, 9, soft);
            symbol(g, Shape::close, r.withSizeKeepingCentre(22, 22), ink);
        },
        [this] { close(); });
    dismiss.setBounds(x + 926, y + 20, 46, 46);
    button(
        create, "newMap", "New map", 32, 556, 291,
        [this] {
            select({});
            if (isShowing())
                name.grabKeyboardFocus();
        },
        true);
    button(add, "mapAdd", "Add folders", 814, 203, 140, [this] { choose(); });
    button(save, "mapSave", "Rename", 826, 126, 128, [this] { request(Task::rename); });
    button(open, "mapOpen", "Open map", 782, 556, 172, [this] { run(false); }, true);
    button(refresh, "mapRefresh", "Refresh", 646, 556, 122, [this] { run(true); });
    button(copy, "mapCopy", "Use folders", 496, 556, 136, [this] {
        select({{}, selected.name + " copy", selected.roots});
        if (isShowing()) {
            name.grabKeyboardFocus();
            name.selectAll();
        }
    });
    button(remove, "mapRemove", "Remove", 386, 556, 96, [this] {
        if (confirm)
            request(Task::remove);
        else {
            confirm = true;
            buttons();
        }
    });
    button(cancel, "cancelScan", "Cancel", 32, 556, 118, [this] {
        browser.cancel();
        close();
    });
    button(minimize, "minimizeScan", "Run in background", 730, 556, 232, [this] { close(); }, true);
    for (auto* pane : {&left, &right}) {
        pane->setViewedComponent(pane == &left ? &list : &sources, false);
        pane->setScrollBarsShown(true, false);
        pane->setScrollBarThickness(8);
        pane->getVerticalScrollBar().setColour(juce::ScrollBar::thumbColourId, muted.withAlpha(.58f));
        addAndMakeVisible(pane);
    }
    left.setBounds(x + 26, y + 110, 308, 429);
    right.setBounds(x + 386, y + 262, 576, 224);
    name.setComponentID("mapName");
    name.setTitle("Map name");
    name.setTextToShowWhenEmpty("Name your map", muted);
    name.setFont(font(21, medium));
    name.setJustification(Align::centredLeft);
    name.setIndents(13, 0);
    name.setInputRestrictions(72);
    name.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    name.setColour(juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    name.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    name.setColour(juce::TextEditor::textColourId, ink);
    name.setBounds(x + 386, y + 126, 426, 46);
    name.onTextChange = [this] {
        confirm = false;
        error.clear();
        buttons();
    };
    name.onReturnKey = [this] {
        if (save.isVisible() && save.isEnabled())
            request(Task::rename);
        else if (open.isEnabled())
            run(false);
    };
    name.onEscapeKey = [this] { close(); };
    addChildComponent(name);
}
void MapsPanel::request(Task task) {
    error.clear();
    pending = true;
    worker.request({task, selected.id, name.getText().trim(), ++serial, dropped});
    buttons();
}
void MapsPanel::show(std::vector<juce::File> paths) {
    dropped = std::move(paths);
    loading = browser.scanning();
    began = juce::Time::getMillisecondCounterHiRes();
    setVisible(true);
    toFront(false);
    if (isShowing())
        grabKeyboardFocus();
    if (!loading && !pending) {
        selected.id = browser.session().mapId;
        request(Task::list);
    }
    redraw();
    if (loading && isShowing())
        minimize.grabKeyboardFocus();
}
void MapsPanel::close() {
    setVisible(false);
    if (onDismiss)
        onDismiss();
}
void MapsPanel::updateProgress() {
    const auto scan = browser.progress();
    const bool changed = scan != lastProgress;
    if (changed && scan) {
        lastProgress = scan;
        const auto [phase, value] = progressLabels(*scan);
        setDescription((scan->name + " " + phase + " " + value).trim());
    }
    if (changed || !browser.session().reduceMotion)
        repaint();
}
void MapsPanel::poll() {
    if (!isVisible() && !pending)
        return;
    if (loading) {
        if (!browser.scanning()) {
            if (browser.notice().isEmpty())
                close();
            else {
                loading = false;
                error = browser.notice();
                redraw();
            }
        } else
            updateProgress();
    } else if (pending) {
        const auto result = worker.latest();
        if (!result || result->serial != serial)
            return;
        pending = false;
        auto paths = std::exchange(dropped, {});
        if (!result->checkedFolders && (result->error.isEmpty() || !paths.empty())) {
            saved = result->maps;
            auto found = std::find_if(saved.begin(), saved.end(), [&](const auto& m) { return selected.id == m.id; });
            if (result->renamed && found != saved.end() && found->id == browser.session().mapId)
                browser.openMap(found->id);
            fillList();
            if (found != saved.end())
                select(*found);
            else
                select(saved.empty() ? MapInfo{} : saved.front());
        }
        if (result->error.isNotEmpty()) {
            error = result->error;
            buttons();
            return;
        }
        if (!paths.empty()) {
            if (selected.id.isNotEmpty() || !result->checkedFolders)
                select({});
            addFolders(paths);
        }
    }
}
void MapsPanel::fillList() {
    rows.clear();
    int topRow = 0;
    for (const auto& item : saved) {
        auto& row = *rows.emplace_back(std::make_unique<Action>());
        row.setup(
            list, "chooseMap" + number(rows.size()), item.name + ", " + number(item.count) + " sounds",
            [this, item](Canvas& g, Rect r, bool hot) {
                const bool chosen = selected.id == item.id;
                const bool active = browser.session().mapId == item.id;
                const auto c = chosen ? iris : muted;
                panel(g, r.reduced(2), 11,
                      chosen ? Colour(0xff302d49u)
                      : hot  ? soft
                             : inset,
                      chosen ? iris.withAlpha(.52f) : line);
                symbol(g, Shape::map, {16, 24, 24, 24}, c);
                text(g, sampleLabel(item.name, 206, 18, medium), {54, 10, 206, 27}, 18, ink, medium);
                text(g, number(item.count) + " sounds", {54, 36, 220, 25}, 15, muted);
                if (active) {
                    g.setColour(lit);
                    g.fillEllipse(r.getRight() - 27, 32, 8, 8);
                }
            },
            [this, item] { select(item); });
        row.setBounds(0, topRow, 296, 72);
        topRow += 78;
    }
    list.setSize(296, std::max(1, topRow));
}
void MapsPanel::fillSources() {
    folders.clear();
    int pos = 0;
    for (const auto& root : selected.roots) {
        auto& row = *folders.emplace_back(std::make_unique<Action>());
        const bool edit = selected.id.isEmpty();
        row.setup(
            sources, "source" + number(folders.size()), (edit ? "Remove " : "") + root.getFullPathName(),
            [root, edit](Canvas& g, Rect r, bool hot) {
                panel(g, r.reduced(1), 9, hot && edit ? soft : inset, line);
                symbol(g, Shape::folder, {16, 21, 23, 23}, iris);
                text(g, sampleLabel(root.getFileName(), 442, 18, medium), {54, 7, 442, 26}, 18, ink, medium);
                text(g, sampleLabel(root.getFullPathName(), 442, 14), {54, 33, 442, 22}, 14, muted);
                if (edit)
                    symbol(g, Shape::close, {520, 21, 21, 21}, muted);
            },
            [this, root] {
                if (selected.id.isNotEmpty())
                    return;
                juce::MessageManager::callAsync([safe = SafePointer<MapsPanel>(this), root] {
                    if (auto* p = safe.getComponent(); p && p->selected.id.isEmpty()) {
                        std::erase(p->selected.roots, root);
                        p->redraw();
                    }
                });
            });
        if (!edit) {
            row.setWantsKeyboardFocus(false);
            row.setMouseCursor(juce::MouseCursor::NormalCursor);
        }
        row.setBounds(0, pos, 564, 64);
        pos += 72;
    }
    sources.setSize(564, std::max(pos, 1));
}
void MapsPanel::select(MapInfo next) {
    selected = std::move(next);
    error.clear();
    confirm = false;
    name.setText(selected.name, false);
    right.setViewPosition(0, 0);
    redraw();
}
void MapsPanel::redraw() {
    fillSources();
    buttons();
    for (Id n = 0; n < rows.size(); ++n) {
        const auto& m = saved[n];
        rows[n]->label(m.name + ", " + number(m.count) + " sounds" + (selected.id == m.id ? ", selected" : "") +
                       (browser.session().mapId == m.id ? ", active" : ""));
    }
    list.repaint();
}
void MapsPanel::buttons() {
    const bool editing = selected.id.isEmpty();
    const auto value = name.getText().trim();
    const bool changed = !editing && value != selected.name;
    for (auto* c : getChildren()) {
        c->setVisible(!loading);
        c->setEnabled(!pending);
    }
    dismiss.setVisible(true);
    dismiss.setEnabled(!pending);
    cancel.setVisible(loading);
    minimize.setVisible(loading);
    if (!loading) {
        lastProgress.reset();
        setDescription(note());
        const bool damaged = !editing && selected.roots.empty();
        name.setEnabled(!pending && !damaged);
        for (auto* a : {&save, &remove, &refresh, &copy})
            a->setVisible(!editing);
        remove.label(confirm ? "Confirm" : "Remove");
        remove.setEnabled(!pending && (damaged || selected.id != browser.session().mapId));
        save.setEnabled(!pending && !damaged && changed && value.isNotEmpty());
        add.setVisible(editing);
        open.label(editing ? "Build map" : "Open map");
        open.setEnabled(!pending && !changed && value.isNotEmpty() && !selected.roots.empty());
        refresh.setEnabled(!pending && !damaged && !changed);
        copy.setEnabled(!pending && !damaged && !changed);
    }
    repaint();
}
void MapsPanel::choose() {
    dialog = std::make_unique<juce::FileChooser>("Choose sample folders",
                                                 juce::File::getSpecialLocation(juce::File::userMusicDirectory));
    using Picker = juce::FileBrowserComponent;
    dialog->launchAsync(Picker::openMode | Picker::canSelectDirectories | Picker::canSelectMultipleItems,
                        [safe = SafePointer<MapsPanel>(this)](const auto& chooser) {
                            if (auto* p = safe.getComponent()) {
                                const auto paths = chooser.getResults();
                                p->drop({paths.begin(), paths.end()});
                            }
                        });
}
void MapsPanel::drop(const std::vector<juce::File>& paths) {
    if (loading || pending || paths.empty())
        return;
    dropped = paths;
    request(Task::folders);
}
void MapsPanel::addFolders(const std::vector<juce::File>& paths) {
    error.clear();
    for (const auto& path : paths) {
        if (std::ranges::any_of(selected.roots,
                                [&](const auto& r) { return path == r || r.isAChildOf(path) || path.isAChildOf(r); })) {
            error = "Overlapping folder skipped. Each location only needs adding once.";
            continue;
        }
        selected.roots.push_back(path);
        if (name.isEmpty())
            name.setText(path.getFileName(), false);
    }
    redraw();
}
void MapsPanel::run(bool rescan) {
    if (pending || loading)
        return;
    if (selected.id.isNotEmpty() && !rescan) {
        browser.openMap(selected.id);
        close();
        return;
    }
    if (rescan)
        browser.refreshMap(selected.id);
    else
        browser.createMap(name.getText().trim(), selected.roots);
    loading = true;
    began = juce::Time::getMillisecondCounterHiRes();
    buttons();
    if (isShowing())
        minimize.grabKeyboardFocus();
}
void MapsPanel::mouseDown(const juce::MouseEvent& e) {
    if (!pending && !sheet.contains(e.position))
        close();
}
bool MapsPanel::keyPressed(const juce::KeyPress& k) {
    if (k != juce::KeyPress::escapeKey)
        return false;
    close();
    return true;
}
void MapsPanel::paint(Canvas& g) {
    g.fillAll(black.withAlpha(.78f));
    panel(g, sheet, 20, rail, line, 1.5f);
    const auto rect = [](float a, float b, float w, float h) { return Rect{x + a, y + b, w, h}; };
    if (loading) {
        const auto scan = browser.progress();
        if (!scan)
            return;
        const Text title = scan->name.isEmpty() ? "Sound map" : scan->name;
        text(g, sampleLabel(title, 820, 28, bold), rect(34, 15, 840, 56), 28, ink, bold);
        drawFormation(g, rect(1, 90, 994, 330), *scan,
                      static_cast<float>((juce::Time::getMillisecondCounterHiRes() - began) * .001),
                      browser.session().reduceMotion);
        const auto [phase, value] = progressLabels(*scan);
        text(g, phase, rect(34, 443, 500, 44), 23, ink, medium);
        text(g, value, rect(538, 443, 420, 44), 22, iris, medium, Align::centredRight);
        if (scan->count && scan->stage == kd::Stage::analyze) {
            auto track = rect(34, 500, 926, 5);
            panel(g, track, 2, line);
            panel(g,
                  track.withWidth(track.getWidth() * static_cast<float>(scan->done) / static_cast<float>(scan->count)),
                  2, iris);
        }
        return;
    }
    text(g, "Sound maps", rect(34, 15, 300, 56), 29, ink, bold);
    rule(g, x + 1, y + 83, 994);
    g.setColour(line);
    g.fillRect(x + 354, y + 84, 1, 550);
    if (saved.empty())
        text(g, pending ? "Reading maps…" : "No saved maps", rect(32, 118, 288, 38), 18, muted, medium, Align::centred);
    panel(g, name.getBounds().toFloat(), 9, inset, name.hasKeyboardFocus(true) ? iris : line, 1.5f);
    caption(g, selected.id.isEmpty() ? "NEW MAP" : "MAP NAME", rect(387, 93, 562, 27), iris);
    caption(g, "SOURCE FOLDERS", rect(387, 207, 410, 35), muted);
    if (selected.roots.empty()) {
        panel(g, rect(386, 268, 562, 182), 14, inset, line);
        symbol(g, Shape::folder, rect(646, 309, 42, 42), iris);
        text(g, selected.id.isEmpty() ? "Add a folder or drop it here" : "This map record is damaged",
             rect(390, 360, 554, 36), 19, ink, medium, Align::centred);
    }
    text(g, sampleLabel(note(), 566, 15), rect(387, 492, 566, 35), 15, error.isNotEmpty() || confirm ? warning : muted);
}
Text MapsPanel::note() const {
    return error.isNotEmpty() ? error
           : confirm          ? "Remove this map? The original audio and cached analyses stay."
           : selected.id.isNotEmpty() && selected.roots.empty()
               ? "Remove this record, then create a new map from its folders."
           : selected.id.isEmpty() ? "Existing analyses are reused. Refresh to check for changes."
                                   : "Open uses the local index. Refresh checks the original folders.";
}
} // namespace kd::ui
