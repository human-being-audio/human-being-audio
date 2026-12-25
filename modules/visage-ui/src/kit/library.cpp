// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/anim.h>
#include <hba/kit/controls.h>
#include <hba/kit/field.h>
#include <hba/kit/library.h>
#include <hba/kit/text.h>
#include <hba/ui/touch_router.h>

#include <hba/dsp/stft.h>

#include <algorithm>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

namespace hba::kit {

namespace {

// Fingerprints outlive the editor: reopening the window does not re-render them.
class PrintCache {
  public:
    static PrintCache& instance() {
        static PrintCache cache;
        return cache;
    }
    bool get(std::uint64_t key, Print& out) {
        const std::lock_guard lock(mutex_);
        const auto it = prints_.find(key);
        if (it == prints_.end())
            return false;
        out = it->second;
        return true;
    }
    void put(std::uint64_t key, const Print& print) {
        const std::lock_guard lock(mutex_);
        prints_[key] = print;
    }

  private:
    std::mutex mutex_;
    std::map<std::uint64_t, Print> prints_;
};

// Every open library's fingerprints still to draw: queued, being measured, or measured and not yet collected.
std::atomic<int> unshownPrints_{0};

struct Entry {
    int index = 0; // position in the model's preset list
    std::string name, category, searchTerms;
    std::string remark;
    bool warns = false;
    std::optional<std::uint64_t> pendingKey;
    bool hasPrint = false;
    bool favourite = false;
    bool owned = false; // one of the player's own preset files
    Print print{};
};

std::string folded(std::string_view s) {
    std::string out;
    for (char c : s)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

// A favourite is remembered by category and name, so a user preset named like a factory one is its own.
std::string favouriteKey(const Entry& e) { return e.category + "/" + e.name; }

// Match each word independently across name, category and any extra terms from the product.
bool matches(const Entry& e, const std::string& search) {
    const std::string hay = folded(e.name + " " + e.category + " " + e.searchTerms + " " + e.remark);
    std::size_t at = 0;
    while (at < search.size()) {
        const std::size_t end = std::min(search.find(' ', at), search.size());
        if (end > at && hay.find(search.substr(at, end - at)) == std::string::npos)
            return false;
        at = end + 1;
    }
    return true;
}

// A five-pointed star, filled or drawn as an outline.
void star(visage::Canvas& canvas, float cx, float cy, float r, bool filled, float thickness, float w, float h) {
    visage::Path path;
    for (int i = 0; i < 10; ++i) {
        const float a = -1.5707963f + static_cast<float>(i) * 0.6283185f;
        const float rr = i % 2 == 0 ? r : r * 0.45f;
        if (i == 0)
            path.moveTo(cx + rr * std::cos(a), cy + rr * std::sin(a));
        else
            path.lineTo(cx + rr * std::cos(a), cy + rr * std::sin(a));
    }
    path.close();
    if (filled)
        canvas.fill(path, 0.0f, 0.0f, w, h);
    else
        canvas.stroke(path, 0.0f, 0.0f, w, h, thickness);
}

class Grid final : public Panel {
  public:
    static constexpr int kColumns = 4;
    static constexpr float kRowHeight = 30.0f;
    // One preset a row in a narrow window.
    int columns() const { return context_.narrow ? 1 : kColumns; }
    // A finger apart with fingers.
    float rowHeight() const {
        return context_.touch ? std::max(px(kRowHeight), hba::ui::TouchRouter::kSquare) : px(kRowHeight);
    }

    Grid(Context& ctx, std::function<unsigned(float)> printColour) : Panel(ctx), printColour_(std::move(printColour)) {
        setName("Presets");
        setAcceptsKeystrokes(true);
    }

    std::function<void(int entry)> onToggleFavourite;
    std::function<void(int entry)> onPicked;
    std::function<void(int entry, visage::Point at)> onMenu; // right-clicked, where
    std::function<bool()> onRename, onTrash; // F2, and Delete or Backspace: false when there is nothing to act on

    int selected = -1;

    void setEntries(std::vector<Entry>* all, std::vector<int> shown) {
        all_ = all;
        shown_ = std::move(shown);
        scroll_.snap(0.0f);
        hover_ = -1;
        finger_.drop(); // a finger still down pressed a preset of the list before
        redraw();
    }

    // Keeps the current preset in view (e.g. after stepping presets from the top bar).
    void reveal(int entry) {
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            if (shown_[i] != entry)
                continue;
            const float row = static_cast<float>(static_cast<int>(i) / columns());
            const float visible = std::floor(height() / rowHeight());
            if (row < scroll_.target)
                scroll_.target = row;
            else if (row > scroll_.target + visible - 1.0f)
                scroll_.target = row - visible + 1.0f;
        }
    }

    void tick() override {
        if (scroll_.step(context_.dt, 0.24f, 0.92f, 0.002f) || dirty_) {
            dirty_ = false;
            redraw();
        }
    }

    void markDirty() { dirty_ = true; }

    void draw(visage::Canvas& canvas) override {
        if (all_ == nullptr)
            return;
        const Theme& t = context_.theme;
        const float cw = (width() - px(24.0f) * static_cast<float>(columns() - 1)) / static_cast<float>(columns());
        const float rh = rowHeight();
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            const int col = static_cast<int>(i) % columns(), row = static_cast<int>(i) / columns();
            const float x = static_cast<float>(col) * (cw + px(24.0f));
            const float y = (static_cast<float>(row) - scroll_.value) * rh;
            if (y < -rh || y > height())
                continue;
            const Entry& e = (*all_)[static_cast<std::size_t>(shown_[i])];
            const bool isCurrent = shown_[i] == selected;
            const bool hot = static_cast<int>(i) == hover_;
            // Rows ease out at the top and bottom edges instead of being cut.
            const float fade = smoothstep(std::min(y + rh, height() - y) / (rh * 0.9f));
            if (isCurrent || hot) {
                canvas.setColor(t.inkA((isCurrent ? 0.075f : 0.04f) * fade));
                canvas.roundedRectangle(x - px(10.0f), y + px(2.0f), cw + px(12.0f), rh - px(4.0f), px(4.0f));
            }
            if (isCurrent) {
                canvas.setColor(t.accentA(fade));
                canvas.rectangle(x - px(10.0f), y + px(2.0f), px(2.0f), rh - px(4.0f));
            }
            char num[8];
            std::snprintf(num, sizeof num, "%03d", e.index + 1);
            tabular(canvas, context_, num, x, y, rh, 10.5f, 0.38f * fade);
            // The remark sits right of the name, before the star; the name gives way to it.
            const float nameRight = cw - px(76.0f);
            float remarkW = 0.0f;
            if (!e.remark.empty()) {
                remarkW = std::min(capsWidth(context_, e.remark, 8.5f), (nameRight - px(34.0f)) * 0.5f);
                caps(canvas, context_, e.remark, x + nameRight - remarkW, y, rh, (e.warns ? 0.9f : 0.42f) * fade, 8.5f,
                     visage::Font::kLeft, remarkW, e.warns ? t.alert : kInk);
            }
            const float nameW = nameRight - px(34.0f) - (remarkW > 0.0f ? remarkW + px(8.0f) : 0.0f);
            text(canvas, context_, fitText(context_, e.name, nameW, 12.5f), x + px(34.0f), y, nameW, rh, 12.5f,
                 (isCurrent ? 1.0f : (hot ? 0.95f : 0.8f)) * fade, isCurrent ? Weight::medium : Weight::regular);
            // The star: always there for a favourite and for fingers, which cannot hover; offered on hover otherwise.
            if (e.favourite || hot || context_.touch) {
                const bool overStar = hot && starHover_;
                canvas.setColor(e.favourite ? t.accentA(fade) : t.inkA((overStar ? 0.8f : 0.32f) * fade));
                star(canvas, x + cw - px(64.0f), y + rh * 0.5f, px(5.2f), e.favourite, std::max(1.0f, px(1.0f)),
                     width(), height());
            }
            const float sx = x + cw - px(52.0f), sy = y + rh * 0.5f - px(2.5f), sw = px(50.0f), sh = px(5.0f);
            canvas.setColor(t.inkA(0.07f * fade));
            canvas.roundedRectangle(sx, sy, sw, sh, sh * 0.5f);
            if (e.hasPrint && printColour_) {
                canvas.setColor(visage::Brush::linear(
                    visage::Gradient::fromSampleFunction(kPrintBands,
                                                         [&](float u) {
                                                             const auto b = static_cast<std::size_t>(
                                                                 std::clamp(u, 0.0f, 1.0f) * (kPrintBands - 1));
                                                             return visage::Color(hba::ui::colour::withAlpha(
                                                                 printColour_(u), std::pow(e.print[b], 1.4f) * fade));
                                                         }),
                    {sx, 0.0f}, {sx + sw, 0.0f}));
                canvas.roundedRectangle(sx, sy, sw, sh, sh * 0.5f);
            }
        }
    }

    void mouseMove(const visage::MouseEvent& e) override {
        const int idx = at(e.position.x, e.position.y);
        const bool onStar = idx >= 0 && overStar(e.position.x);
        if (idx != hover_ || onStar != starHover_) {
            hover_ = idx;
            starHover_ = onStar;
            setCursorStyle(idx >= 0 ? visage::MouseCursor::Pointing : visage::MouseCursor::Arrow);
            redraw();
        }
    }

    // Arrow keys move through the presets on show, loading each; the view follows. F2 renames the preset picked,
    // Delete moves it to the trash (each asks first).
    bool keyPress(const visage::KeyEvent& key) override {
        if (all_ == nullptr || shown_.empty() || key.isMainModifier())
            return false;
        using Key = visage::KeyCode;
        if (key.keyCode() == Key::F2)
            return onRename && onRename();
        if (key.keyCode() == Key::Delete || key.keyCode() == Key::Backspace)
            return onTrash && onTrash();
        int step = 0;
        switch (key.keyCode()) {
        case Key::Right:
            step = 1;
            break;
        case Key::Left:
            step = -1;
            break;
        case Key::Down:
            step = columns();
            break;
        case Key::Up:
            step = -columns();
            break;
        default:
            return false;
        }
        int at = -1;
        for (std::size_t i = 0; i < shown_.size(); ++i) {
            if (shown_[i] == selected)
                at = static_cast<int>(i);
        }
        const int next = at < 0 ? 0 : std::clamp(at + step, 0, static_cast<int>(shown_.size()) - 1);
        if (next != at) {
            pick(shown_[static_cast<std::size_t>(next)]);
            reveal(shown_[static_cast<std::size_t>(next)]);
            redraw();
        }
        return true;
    }

    void mouseExit(const visage::MouseEvent&) override {
        hover_ = -1;
        setCursorStyle(visage::MouseCursor::Arrow);
        redraw();
    }

    void mouseDown(const visage::MouseEvent& e) override {
        if (e.shouldTriggerPopup() || !finger_.keep(context_, e))
            press(e);
    }

    void mouseDrag(const visage::MouseEvent& e) override {
        if (const auto moved = finger_.drag(e)) {
            hover_ = -1;
            const float rows = std::ceil(static_cast<float>(shown_.size()) / static_cast<float>(columns()));
            const float visible = std::floor(height() / rowHeight());
            const float to = std::clamp(scroll_.target - *moved / rowHeight(), 0.0f, std::max(0.0f, rows - visible));
            scroll_.snap(to);
            redraw();
        }
    }

    void mouseUp(const visage::MouseEvent& e) override {
        if (const auto pressed = finger_.lift(e))
            press(*pressed);
    }

    void press(const visage::MouseEvent& e) {
        const int idx = at(e.position.x, e.position.y);
        if (idx < 0 || all_ == nullptr)
            return;
        const int entry = shown_[static_cast<std::size_t>(idx)];
        if (e.shouldTriggerPopup()) {
            if (onMenu)
                onMenu(entry, e.position);
        } else if (overStar(e.position.x)) {
            if (onToggleFavourite)
                onToggleFavourite(entry);
        } else {
            pick(entry);
        }
        redraw();
    }

    bool mouseWheel(const visage::MouseEvent& e) override {
        const float rows = std::ceil(static_cast<float>(shown_.size()) / static_cast<float>(columns()));
        const float visible = std::floor(height() / rowHeight());
        const float delta = e.precise_wheel_delta_y != 0.0f ? e.precise_wheel_delta_y : e.wheel_delta_y;
        scroll_.target = std::clamp(scroll_.target - delta * 1.2f, 0.0f, std::max(0.0f, rows - visible));
        return true;
    }

  private:
    DraggedPress finger_;

    void pick(int entry) {
        if (onPicked)
            onPicked(entry);
    }

    bool overStar(float mx) const {
        const float cw = (width() - px(24.0f) * static_cast<float>(columns() - 1)) / static_cast<float>(columns());
        const float local = std::fmod(mx, cw + px(24.0f));
        return std::abs(local - (cw - px(64.0f))) < (context_.touch ? hba::ui::TouchRouter::kTarget * 0.5f : px(10.0f));
    }

    int at(float mx, float my) const {
        const float cw = (width() - px(24.0f) * static_cast<float>(columns() - 1)) / static_cast<float>(columns());
        const int col = static_cast<int>(mx / (cw + px(24.0f)));
        const int row = static_cast<int>(std::floor(my / rowHeight() + scroll_.value));
        if (col < 0 || col >= columns() || row < 0 || mx - static_cast<float>(col) * (cw + px(24.0f)) > cw)
            return -1;
        const int idx = row * columns() + col;
        return idx < static_cast<int>(shown_.size()) ? idx : -1;
    }

    std::function<unsigned(float)> printColour_;
    std::vector<Entry>* all_ = nullptr;
    std::vector<int> shown_;
    Spring scroll_;
    int hover_ = -1;
    bool dirty_ = false, starHover_ = false;
};

class Library final : public Panel {
  public:
    Library(Context& ctx, LibraryPrints prints)
        : Panel(ctx), prints_(std::move(prints)),
          categories_(add<TabRow>(
              ctx, std::vector<std::string>{"All"}, [this] { return category_; },
              [this](int i) {
                  category_ = i;
                  filter();
              },
              11.5f, 18.0f)),
          grid_(add<Grid>(ctx, prints_.colour)), search_(add<EditField>(ctx, "Search presets")),
          import_(add<TextButton>(ctx, "Import\u2026", [this] { run(files().import); })),
          export_(add<TextButton>(ctx, "Export\u2026", [this] { act(files().exportFile); })),
          rename_(add<TextButton>(ctx, "Rename\u2026", [this] { act(files().rename); })),
          trash_(add<TextButton>(ctx, kTrashLabel, [this] { act(files().trash); })),
          folder_(add<TextButton>(ctx, "Show Folder", [this] { run(files().showFolder); })),
          category_menu_(add<TextButton>(ctx, "All", [this] { showCategories(); })),
          files_menu_(add<TextButton>(ctx, "Files", [this] { showFiles(); })) {
        categories_.setName("Preset categories");
        category_menu_.setName("Preset category");
        files_menu_.setName("Preset files");
        for (auto* button : {&category_menu_, &files_menu_}) {
            button->setLook(TextButton::Look::framed);
            button->setMenu(true);
            button->setJustification(visage::Font::kLeft);
            button->setVisible(false);
        }
        search_.keepOpen(12.0f, "Search presets", [this](const std::string& text) {
            search_text_ = folded(text);
            filter();
        });
        grid_.onToggleFavourite = [this](int entry) { toggleFavourite(entry); };
        grid_.onPicked = [this](int entry) {
            if (filesSeen_ != context_.model.presetScan().revision)
                return;
            context_.model.loadPreset(entries_[static_cast<std::size_t>(entry)].index);
            select(entry);
        };
        grid_.onMenu = [this](int entry, visage::Point at) { openMenu(entry, at); };
        grid_.onRename = [this] { return act(files().rename); };
        grid_.onTrash = [this] { return act(files().trash); };
        for (auto* button : actions())
            button->setJustification(visage::Font::kLeft);
        showActions();
    }

    ~Library() override {
        setPending(0);
        stop_.store(true);
        if (worker_.joinable())
            worker_.join();
    }

    void resized() override {
        if (context_.narrow) {
            search_.restyle(12.0f);
            arrangeNarrow();
            return;
        }
        showParts(true);
        updateTabs();
        search_.restyle(12.0f); // the window may have been resized
        const float footer = hasActions() ? kFooter : 0.0f;
        // With fingers the first row starts where the categories' square ends.
        const float top = context_.touch ? std::max(px(54.0f), categories_.y() + 0.5f * categories_.height() +
                                                                   0.5f * hba::ui::TouchRouter::kSquare)
                                         : px(54.0f);
        grid_.setBounds(px(60.0f), top, width() - px(120.0f),
                        height() - top - (footer > 0.0f ? px(8.0f + footer) : context_.footPx(8.0f)));
        float x = px(60.0f);
        for (auto* button : actions()) {
            const float w = px(button == &trash_ ? 132.0f : button == &folder_ ? 92.0f : 74.0f);
            button->setBounds(x, height() - px(kFooter), w, px(26.0f));
            x += w + px(12.0f);
        }
    }

    void tick() override {
        if (!isDrawing()) {
            shown_ = false;
            setPending(0); // what is still measuring is read from the cache when the library opens again
            return;
        }
        const bool opened = !shown_;
        shown_ = true;
        if (opened)
            showActions();
        const std::string current = context_.model.presetName();
        auto& scan = context_.model.presetScan();
        const bool filesChanged = scan.revision != filesSeen_;
        const int picked = context_.model.selectedPresetIndex();
        if (opened || filesChanged || current != current_ || picked != picked_) {
            picked_ = picked;
            current_ = current;
            if (filesChanged) {
                filesSeen_ = scan.revision;
                rebuild(scan);
            }
            if (opened || filesChanged) {
                refreshFavourites();
                filter();
                // The worker keeps measuring while hidden. A script waits only for an open library.
                setPending(static_cast<int>(std::count_if(entries_.begin(), entries_.end(),
                                                          [](const auto& e) { return e.pendingKey.has_value(); })));
            }
            select(resolve(current, picked));
            grid_.reveal(grid_.selected);
            grid_.markDirty();
        }
        // Collect fingerprints as the worker finishes them.
        if (pending_ > 0) {
            for (auto& e : entries_) {
                if (e.pendingKey && PrintCache::instance().get(*e.pendingKey, e.print)) {
                    e.pendingKey.reset();
                    e.hasPrint = true;
                    setPending(pending_ - 1);
                    grid_.markDirty();
                }
            }
        }
    }

    void draw(visage::Canvas& canvas) override {
        if (context_.narrow) {
            hline(canvas, grid_.x(), grid_.y() - px(5.0f), grid_.width(), std::max(1.0f, px(0.8f)),
                  context_.theme.inkA(0.1f));
            if (empty_)
                text(canvas, context_,
                     category_ == 1 && search_text_.empty() ? "No favourites yet: tap the star beside a preset"
                                                            : "No presets match",
                     grid_.x(), grid_.y() + px(10.0f), grid_.width(), px(20.0f), 12.0f, 0.45f);
            return;
        }
        hline(canvas, px(60.0f), px(48.0f), width() - px(120.0f), std::max(1.0f, px(0.8f)), context_.theme.inkA(0.1f));
        if (hasActions())
            hline(canvas, px(60.0f), height() - px(kFooter) - px(6.0f), width() - px(120.0f), std::max(1.0f, px(0.8f)),
                  context_.theme.inkA(0.1f));
        if (empty_)
            text(canvas, context_,
                 category_ == 1 && search_text_.empty() ? "No favourites yet: click the star beside a preset"
                                                        : "No presets match",
                 px(60.0f), px(70.0f), width() - px(120.0f), px(20.0f), 12.0f, 0.45f);
    }

  private:
    static constexpr float kFooter = 34.0f;
#if defined(_WIN32)
    static constexpr const char* kTrashLabel = "Move to Recycle Bin\u2026";
#else
    static constexpr const char* kTrashLabel = "Move to Trash\u2026";
#endif

    Model::PresetFiles& files() { return context_.model.presetFiles; }
    bool hasActions() const { return static_cast<bool>(context_.model.presetFiles.import); }
    std::array<TextButton*, 5> actions() { return {&import_, &export_, &rename_, &trash_, &folder_}; }

    // The file actions are offered where the editor hosts them; rename, export and the trash act on the player's
    // own preset picked in the list.
    void showActions() {
        resized();
        enableActions();
    }

    void enableActions() {
        const bool owned = grid_.selected >= 0 && entries_[static_cast<std::size_t>(grid_.selected)].owned;
        export_.setEnabled(owned);
        rename_.setEnabled(owned);
        trash_.setEnabled(owned);
    }

    void select(int entry) {
        grid_.selected = entry;
        enableActions();
    }

    int resolve(const std::string& name, int picked) const {
        if (picked >= 0 && picked < std::ssize(entries_) && entries_[static_cast<std::size_t>(picked)].name == name)
            return picked;
        int found = -1;
        for (const auto& entry : entries_) {
            if (entry.name != name)
                continue;
            if (entry.owned || found >= 0)
                return -1;
            found = entry.index;
        }
        return found;
    }

    static void run(const std::function<void()>& action) {
        if (action)
            action();
    }

    // Runs a file action on the preset picked; false when it is not one of the player's.
    bool act(const std::function<void(int)>& action) {
        const int selected = grid_.selected;
        return selected >= 0 && selected == context_.model.selectedPresetIndex() &&
               entries_[static_cast<std::size_t>(selected)].name == context_.model.presetName() &&
               act(action, selected);
    }

    bool act(const std::function<void(int)>& action, int entry) {
        if (!action || filesSeen_ != context_.model.presetScan().revision || entry < 0 ||
            !entries_[static_cast<std::size_t>(entry)].owned)
            return false;
        action(entries_[static_cast<std::size_t>(entry)].index);
        return true;
    }

    void openMenu(int entry, visage::Point at) {
        const auto& e = entries_[static_cast<std::size_t>(entry)];
        visage::PopupMenu menu;
        menu.addOption(0, "Load");
        if (hasActions()) {
            menu.addBreak();
            menu.addOption(1, "Rename\u2026").enable(e.owned);
            menu.addOption(2, "Export\u2026").enable(e.owned);
            menu.addOption(3, kTrashLabel).enable(e.owned);
            menu.addBreak();
            menu.addOption(4, "Import\u2026");
            menu.addOption(5, "Show Folder");
        }
        // A file action must never follow the same row number into a different scan.
        menu.onSelection() = [this, entry, scan = filesSeen_](int option) {
            if (scan != context_.model.presetScan().revision || entry >= static_cast<int>(entries_.size()))
                return;
            if (option == 0) {
                grid_.onPicked(entry);
                grid_.markDirty();
                return;
            }
            auto& f = files();
            if (option == 1)
                act(f.rename, entry);
            else if (option == 2)
                act(f.exportFile, entry);
            else if (option == 3)
                act(f.trash, entry);
            else if (option == 4)
                run(f.import);
            else if (option == 5)
                run(f.showFolder);
        };
        context_.showMenu(menu, grid_, at);
    }

    void toggleFavourite(int entry) {
        auto& e = entries_[static_cast<std::size_t>(entry)];
        auto& model = context_.model;
        const std::string key = favouriteKey(e);
        if (!model.editFavourites([&](auto& keys) {
                if (std::erase(keys, key) == 0)
                    keys.push_back(key);
            })) {
            if (model.presetFiles.favouritesFailed)
                model.presetFiles.favouritesFailed();
            return;
        }
        refreshFavourites();
        if (category_ == 1)
            filter(); // the Favourites tab itself changed
        else
            grid_.markDirty(); // keep the place in the list
    }

    void refreshFavourites() {
        const auto names = context_.model.favourites();
        const std::set<std::string> starred(names.begin(), names.end());
        for (auto& entry : entries_)
            entry.favourite = starred.contains(favouriteKey(entry));
        updateTabs();
    }

    // The categories and the file actions as they stand on a page with the room, or each behind a button.
    void showParts(bool whole) {
        const auto show = [](visage::Frame& frame, bool on) {
            if (frame.isVisible() != on)
                frame.setVisible(on);
        };
        show(categories_, whole);
        for (auto* button : actions())
            show(*button, whole && hasActions());
        show(category_menu_, !whole);
        show(files_menu_, !whole && hasActions());
    }

    // The tabs across the window, wrapping, the search under them, the list and the actions. Where that leaves the list
    // too few rows, the category, the search and the files share one row. Only the list scrolls.
    void arrangeNarrow() {
        const float margin = px(16.0f), inner = std::max(0.0f, width() - 2.0f * margin), gap = px(10.0f);
        const float finger = context_.touch ? hba::ui::TouchRouter::kSquare : 0.0f;
        const float rowH = std::max(px(26.0f), finger);
        setTabItems(true);
        // A finger's square is centred on its word, so tabs that wrap need some of it under their last line.
        const float words = categories_.preferredHeight(inner);
        const float tabsH = words > finger && context_.touch ? words + px(12.0f) : std::max(words, finger);
        std::vector<visage::Bounds> places;
        float x = margin, y = 0.0f;
        for (auto* button : actions()) {
            const float w = px(button == &trash_ ? 132.0f : button == &folder_ ? 92.0f : 74.0f);
            if (x > margin && x + w > margin + inner) {
                x = margin;
                y += rowH;
            }
            places.push_back({x, y, w, rowH});
            x += w + px(12.0f);
        }
        const float actionsH = hasActions() ? y + rowH + gap : 0.0f;
        const float listH = height() - (px(12.0f) + tabsH + gap + rowH + gap) - actionsH;
        constexpr float kEnoughRows = 7.0f;
        const bool whole = listH >= kEnoughRows * grid_.rowHeight();
        showParts(whole);
        if (whole) {
            categories_.setBounds(margin, px(12.0f), inner, tabsH);
            search_.setBounds(margin, px(12.0f) + tabsH + gap, inner, rowH);
            grid_.setBounds(margin, search_.y() + rowH + gap, inner, listH);
            for (std::size_t i = 0; i < places.size(); ++i)
                actions()[i]->setBounds(places[i].x(), height() - actionsH + places[i].y(), places[i].width(), rowH);
            return;
        }
        const float categoryW = std::min(px(128.0f), 0.34f * inner), filesW = hasActions() ? px(74.0f) : 0.0f;
        const float filesGap = hasActions() ? gap : 0.0f;
        category_menu_.setBounds(margin, 0.0f, categoryW, rowH);
        search_.setBounds(margin + categoryW + gap, 0.0f, inner - categoryW - gap - filesW - filesGap, rowH);
        files_menu_.setBounds(margin + inner - filesW, 0.0f, filesW, rowH);
        grid_.setBounds(margin, rowH + gap, inner, std::max(0.0f, height() - rowH - gap));
    }

    std::vector<std::string> categoryNames(bool showCounts) const {
        const auto favourites =
            std::count_if(entries_.begin(), entries_.end(), [](const Entry& e) { return e.favourite; });
        std::vector<std::string> names{"All  " + std::to_string(entries_.size()),
                                       "Favourites  " + std::to_string(favourites)};
        for (const auto& [name, n] : counts_)
            names.push_back(showCounts ? name + "  " + std::to_string(n) : name);
        return names;
    }

    void showCategories() {
        visage::PopupMenu menu;
        const auto names = categoryNames(true);
        for (std::size_t i = 0; i < names.size(); ++i)
            menu.addOption(static_cast<int>(i), names[i]).select(static_cast<int>(i) == category_);
        menu.onSelection() = [this](int i) {
            if (i < 0 || i > static_cast<int>(counts_.size()) + 1)
                return;
            category_ = i;
            filter();
        };
        context_.showMenu(menu, category_menu_, {0.0f, category_menu_.height()});
    }

    void showFiles() {
        const bool owned = grid_.selected >= 0 && entries_[static_cast<std::size_t>(grid_.selected)].owned;
        visage::PopupMenu menu;
        menu.addOption(0, "Import\u2026");
        menu.addOption(1, "Export\u2026").enable(owned);
        menu.addOption(2, "Rename\u2026").enable(owned);
        menu.addOption(3, kTrashLabel).enable(owned);
        menu.addOption(4, "Show Folder");
        menu.onSelection() = [this](int option) {
            auto& f = files();
            if (option == 0)
                run(f.import);
            else if (option == 4)
                run(f.showFolder);
            else
                act(option == 1 ? f.exportFile : option == 2 ? f.rename : f.trash);
        };
        context_.showMenu(menu, files_menu_, {0.0f, files_menu_.height()});
    }

    void setTabItems(bool showCounts) { categories_.setItems(categoryNames(showCounts)); }

    void updateTabs() {
        if (context_.narrow) {
            arrangeNarrow(); // the counts may wrap the tabs otherwise
            return;
        }
        // With fingers every tab needs the width it is measured at, so what stands between them and the search is not
        // theirs.
        const float between = px(8.0f), available = width() - px(120.0f) - (context_.touch ? between : 0.0f);
        const float minSearch = px(128.0f);
        // A long bank can push the last category (often User) under the search box. Keep the names and both totals.
        setTabItems(true);
        if (categories_.widthWithTrailingGap() > available - minSearch)
            setTabItems(false);
        const float search = std::clamp(available - categories_.widthWithTrailingGap(), minSearch, px(220.0f));
        categories_.setBounds(px(60.0f), px(20.0f), width() - px(120.0f) - search - between, px(24.0f));
        search_.setBounds(width() - px(60.0f) - search, px(15.0f), search, px(26.0f));
    }

    void rebuild(hba::core::PresetScan& scan) {
        auto list = context_.model.presets();
        auto& keys = scan.printKeys;
        keys.resize(list.size());
        entries_.clear();
        entries_.reserve(list.size());
        counts_.clear();
        std::vector<std::pair<std::uint64_t, std::function<Print()>>> todo;
        for (std::size_t i = 0; i < list.size(); ++i) {
            Entry e;
            e.index = static_cast<int>(i);
            e.name = std::move(list[i].name);
            e.category = std::move(list[i].category);
            e.searchTerms = std::move(list[i].searchTerms);
            e.remark = std::move(list[i].remark);
            e.warns = list[i].warns;
            e.owned = files().firstUser >= 0 && e.index >= files().firstUser;
            std::uint64_t key = 0;
            std::function<Print()> job;
            if (keys[i] && PrintCache::instance().get(*keys[i], e.print)) {
                e.hasPrint = true;
            } else if (prints_.prepare && prints_.prepare(e.index, key, job)) {
                keys[i] = key;
                e.hasPrint = PrintCache::instance().get(key, e.print);
                if (!e.hasPrint && job) {
                    e.pendingKey = key;
                    todo.emplace_back(key, std::move(job));
                }
            }
            auto it =
                std::find_if(counts_.begin(), counts_.end(), [&](const auto& c) { return c.first == e.category; });
            if (it == counts_.end())
                counts_.emplace_back(e.category, 1);
            else
                ++it->second;
            entries_.push_back(std::move(e));
        }
        category_ = std::clamp(category_, 0, static_cast<int>(counts_.size()) + 1);

        if (!todo.empty()) {
            stop_.store(true);
            if (worker_.joinable())
                worker_.join();
            stop_.store(false);
            worker_ = std::thread([this, work = std::move(todo)] {
                for (const auto& [key, job] : work) {
                    if (stop_.load())
                        return;
                    PrintCache::instance().put(key, job());
                }
            });
        }
    }

    void setPending(int n) {
        n = std::max(0, n);
        unshownPrints_.fetch_add(n - pending_);
        pending_ = n;
    }

    // Tab 0 is everything, 1 the favourites, then one per category; the search narrows any of them.
    void filter() {
        std::vector<int> shown;
        for (std::size_t i = 0; i < entries_.size(); ++i) {
            const auto& e = entries_[i];
            const bool inTab = category_ == 0 || (category_ == 1 && e.favourite) ||
                               (category_ >= 2 && e.category == counts_[static_cast<std::size_t>(category_ - 2)].first);
            if (inTab && matches(e, search_text_))
                shown.push_back(static_cast<int>(i));
        }
        empty_ = shown.empty() && !entries_.empty();
        category_menu_.setLabel(category_ == 0   ? std::string("All")
                                : category_ == 1 ? std::string("Favourites")
                                                 : counts_[static_cast<std::size_t>(category_ - 2)].first);
        redraw();
        grid_.setEntries(&entries_, std::move(shown));
        grid_.reveal(grid_.selected);
    }

    LibraryPrints prints_;
    TabRow& categories_;
    Grid& grid_;
    EditField& search_;
    TextButton &import_, &export_, &rename_, &trash_, &folder_;
    TextButton &category_menu_, &files_menu_;
    int picked_ = -1;
    std::optional<std::uint64_t> filesSeen_;
    std::vector<Entry> entries_;
    std::vector<std::pair<std::string, int>> counts_;
    std::string search_text_;
    bool empty_ = false;
    std::string current_;
    int category_ = 0;
    int pending_ = 0;
    bool shown_ = false;
    std::thread worker_;
    std::atomic<bool> stop_{false};
};

} // namespace

int unshownPrints() { return std::max(0, unshownPrints_.load()); }

Print measurePrint(const std::vector<float>& left, const std::vector<float>& right, double sampleRate, PrintFrom from) {
    constexpr int kFft = 4096;
    Print print{};
    if (left.size() < static_cast<std::size_t>(kFft) || right.size() != left.size() || sampleRate <= 0.0)
        return print;
    auto fft = std::make_unique<hba::dsp::RealFft<kFft>>();
    fft->prepare(kFft);
    std::vector<float> re(kFft), im(kFft, 0.0f);
    const std::size_t start = from == PrintFrom::start ? 0 : left.size() - static_cast<std::size_t>(kFft);
    for (std::size_t i = 0; i < re.size(); ++i) {
        // A held sound: a Hann window. A one-shot's hit is its first milliseconds, so from the start the window
        // is flat for its first half (the crack at full weight) and only its tail tapers.
        const float phase = static_cast<float>(i) / static_cast<float>(kFft - 1);
        const float w = from == PrintFrom::start && phase < 0.5f ? 1.0f : 0.5f - 0.5f * std::cos(6.2831853f * phase);
        re[i] = 0.5f * (left[start + i] + right[start + i]) * w;
    }
    fft->transformComplex(re.data(), im.data(), false);
    const auto bandHz = [](float t) { return 40.0f * std::pow(500.0f, std::clamp(t, 0.0f, 1.0f)); }; // 40 Hz .. 20 kHz
    const float binHz = static_cast<float>(sampleRate) / static_cast<float>(kFft);
    float top = 1.0e-9f;
    std::array<float, kPrintBands> mag{};
    for (int b = 0; b < kPrintBands; ++b) {
        const int k0 = std::max(1, static_cast<int>(bandHz(static_cast<float>(b) / kPrintBands) / binHz));
        const int k1 = std::min(
            kFft / 2 - 1, std::max(k0, static_cast<int>(bandHz(static_cast<float>(b + 1) / kPrintBands) / binHz)));
        float peak = 0.0f;
        for (int k = k0; k <= k1; ++k) {
            const auto i = static_cast<std::size_t>(k);
            peak = std::max(peak, std::sqrt(re[i] * re[i] + im[i] * im[i]));
        }
        mag[static_cast<std::size_t>(b)] = peak;
        top = std::max(top, peak);
    }
    for (int b = 0; b < kPrintBands; ++b) {
        const float db = 20.0f * std::log10(std::max(mag[static_cast<std::size_t>(b)] / top, 1.0e-6f));
        print[static_cast<std::size_t>(b)] = std::clamp((db + 54.0f) / 54.0f, 0.0f, 1.0f);
    }
    return print;
}

std::unique_ptr<Panel> makeLibrary(Context& context, LibraryPrints prints) {
    return std::make_unique<Library>(context, std::move(prints));
}

} // namespace hba::kit
