// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/top_bar.h>

#include <visage/widgets.h>

#include <hba/core/mutate.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>

namespace hba::kit {

namespace {
// The size Mutate's button draws at, which its width is measured at.
constexpr float kMutateTextSize = 11.5f;
} // namespace

std::string cpuLoadText(float load) {
    const double percent = 100.0 * std::max(0.0, static_cast<double>(load));
    char buf[24];
    if (percent < 0.1)
        std::snprintf(buf, sizeof buf, "CPU <0.1%%");
    else if (percent < 9.95)
        std::snprintf(buf, sizeof buf, "CPU %.1f%%", percent);
    else
        std::snprintf(buf, sizeof buf, "CPU %.0f%%", percent);
    return buf;
}

TopBar::TopBar(Context& ctx, TopBarConfig config)
    : context_(ctx), config_(std::move(config)), wordmark_(
                                                     ctx, config_.wordmark,
                                                     [this] {
                                                         if (config_.showAbout)
                                                             config_.showAbout();
                                                     },
                                                     15.5f),
      prev_(
          ctx, "\xe2\x80\xb9", [this] { context_.model.stepPreset(-1); }, 19.0f),
      name_(
          ctx, "",
          [this] {
              if (config_.toggleLibrary)
                  config_.toggleLibrary();
          },
          14.0f),
      next_(
          ctx, "\xe2\x80\xba", [this] { context_.model.stepPreset(1); }, 19.0f),
      mutate_(
          ctx, "Mutate", [this] { context_.model.mutate(); }, kMutateTextSize),
      mutateAmount_(
          ctx, "", [this] { stepMutateAmount(); }, 10.5f),
      slotA_(ctx, "A",
             [this] {
                 if (context_.model.isSlotB())
                     context_.model.toggleAB();
             }),
      slotB_(ctx, "B",
             [this] {
                 if (!context_.model.isSlotB())
                     context_.model.toggleAB();
             }),
      undo_(ctx, "Undo", [this] { context_.model.undo(); }), redo_(ctx, "Redo", [this] { context_.model.redo(); }),
      size_(
          ctx, "",
          [this] {
              if (context_.model.openEditorSizeMenu)
                  context_.model.openEditorSizeMenu(size_);
          },
          10.5f) {
    wordmark_.setName("About " + config_.wordmark);
    wordmark_.setWeight(Weight::medium);
    wordmark_.setActive(true);
    wordmark_.setJustification(visage::Font::kLeft);
    prev_.setName("Previous preset");
    next_.setName("Next preset");
    name_.setName("Preset");
    name_.setActive(true);
    name_.setOnRightClick([this] {
        if (context_.model.openHostPresetMenu)
            context_.model.openHostPresetMenu(name_);
    });
    const auto copyMenu = [this] {
        const bool slotB = context_.model.isSlotB();
        visage::PopupMenu menu;
        menu.addOption(1, slotB ? "Copy B -> A" : "Copy A -> B");
        menu.onSelection() = [this](int option) {
            if (option == 1)
                context_.model.copyAB();
        };
        context_.showMenu(menu, slotB ? slotB_ : slotA_);
    };
    slotA_.setOnRightClick(copyMenu);
    slotB_.setOnRightClick(copyMenu);
    size_.setOnRightClick([this] {
        if (context_.model.openEditorSizeMenu)
            context_.model.openEditorSizeMenu(size_);
    });
    size_.setVisible(false);
    mutate_.setOnRightClick([this] { showMutateAmounts(mutate_); });
    mutateAmount_.setOnRightClick([this] { showMutateAmounts(mutateAmount_); });
    const bool mutates = context_.model.mutates();
    mutate_.setVisible(mutates);
    mutateAmount_.setVisible(mutates);
    for (visage::Frame* child : std::initializer_list<visage::Frame*>{&wordmark_, &prev_, &name_, &next_, &mutate_,
                                                                      &mutateAmount_, &slotA_, &slotB_, &undo_, &redo_})
        addChild(child);
    addChild(&size_);
    context_.live.push_back(this);
    tick();
}

TopBar::~TopBar() { std::erase(context_.live, static_cast<Live*>(this)); }

void TopBar::tick() {
    auto current = context_.model.presetName();
    const int selected = context_.model.selectedPresetIndex();
    if (current != shownPreset_ || selected != selected_ || context_.model.presetScan().revision != filesSeen_) {
        shownPreset_ = std::move(current);
        selected_ = selected;
        filesSeen_ = context_.model.presetScan().revision;
        category_.clear();
        number_.clear();
        const auto list = context_.model.presets();
        // Two presets can share a name: the selected one is meant, or the first where none is selected.
        const auto named = [this](const PresetInfo& preset) { return preset.name == shownPreset_; };
        const auto row = selected >= 0 && selected < std::ssize(list) && named(list[static_cast<std::size_t>(selected)])
                             ? list.begin() + selected
                             : std::find_if(list.begin(), list.end(), named);
        if (row != list.end()) {
            category_ = row->category;
            char buf[8];
            std::snprintf(buf, sizeof buf, "%03d", static_cast<int>(row - list.begin()) + 1);
            number_ = buf;
        }
        resized();
        redraw();
    }
    slotA_.setActive(!context_.model.isSlotB());
    slotB_.setActive(context_.model.isSlotB());
    undo_.setEnabled(context_.model.canUndo());
    redo_.setEnabled(context_.model.canRedo());
    if (const int amount = static_cast<int>(std::lround(context_.model.mutateAmount() * 100.0f));
        amount != shownAmount_) {
        shownAmount_ = amount;
        mutateAmount_.setLabel(std::to_string(amount) + "%");
        mutateAmount_.setName("Mutate amount, " + std::to_string(amount) + "%");
    }

    // The plug-in's editor sets the size hooks after it builds the editor: the size appears at the first tick after.
    const bool sized = context_.model.openEditorSizeMenu && context_.model.editorScale;
    const int percent = sized ? static_cast<int>(context_.model.editorScale() * 100.0 + 0.5) : -1;
    if (percent != shownPercent_) {
        shownPercent_ = percent;
        size_.setVisible(sized);
        size_.setLabel(std::to_string(percent) + "%");
        size_.setName("Editor size, " + std::to_string(percent) + "%");
    }

    libraryOpen_.target = config_.libraryOpen && config_.libraryOpen() ? 1.0f : 0.0f;
    if (libraryOpen_.step(context_.dt, 0.05f))
        redraw();

    if (context_.model.cpuLoad && (cpuReadAt_ < 0.0 || context_.now - cpuReadAt_ >= 0.5)) {
        cpuReadAt_ = context_.now;
        if (auto text = cpuLoadText(context_.model.cpuLoad()); text != cpuText_) {
            cpuText_ = std::move(text);
            redraw();
        }
    }

    const TopBarConfig::Meter tel = config_.meter ? config_.meter() : TopBarConfig::Meter{};
    constexpr float kCeilingDb = 60.0f; // a reading can be infinite, which would never fall
    peakL_ = std::max(std::min(tel.peakDbLeft, kCeilingDb), peakL_ - 36.0f * context_.dt);
    peakR_ = std::max(std::min(tel.peakDbRight, kCeilingDb), peakR_ - 36.0f * context_.dt);
    gainReduction_ = tel.gainReductionDb;
    if (const MeterLook look = meterLook(); look != drawnMeter_) {
        drawnMeter_ = look;
        redraw();
    }
}

void TopBar::showMutateAmounts(visage::Frame& anchor) {
    const auto& amounts = hba::core::kMutateAmounts;
    const float now = context_.model.mutateAmount();
    std::size_t current = 0;
    for (std::size_t i = 1; i < amounts.size(); ++i)
        if (std::abs(amounts[i] - now) < std::abs(amounts[current] - now))
            current = i;
    visage::PopupMenu menu;
    menu.addOption(-1, "Mutate amount").enable(false);
    for (std::size_t i = 0; i < amounts.size(); ++i)
        menu.addOption(static_cast<int>(i), std::to_string(std::lround(amounts[i] * 100.0f)) + "%")
            .select(i == current);
    menu.onSelection() = [this](int index) {
        if (index >= 0 && index < static_cast<int>(hba::core::kMutateAmounts.size()))
            context_.model.setMutateAmount(hba::core::kMutateAmounts[static_cast<std::size_t>(index)]);
    };
    context_.showMenu(menu, anchor, {0.0f, anchor.height()});
}

void TopBar::stepMutateAmount() {
    const auto& amounts = hba::core::kMutateAmounts;
    const float now = context_.model.mutateAmount();
    const auto next = std::find_if(amounts.begin(), amounts.end(), [now](float a) { return a > now + 1.0e-4f; });
    context_.model.setMutateAmount(next != amounts.end() ? *next : amounts.front());
}

TopBar::MeterLook TopBar::meterLook() const {
    const float mw = context_.px(52.0f);
    MeterLook look;
    const float levels[2] = {peakL_, peakR_};
    for (std::size_t ch = 0; ch < 2; ++ch) {
        look.bar[ch] = std::lround(mw * std::clamp((levels[ch] + 60.0f) / 60.0f, 0.0f, 1.0f));
        look.over[ch] = levels[ch] >= -0.05f;
    }
    if (gainReduction_ > 0.1f)
        look.reduction =
            std::lround(std::max(mw * 0.5f * std::clamp(gainReduction_ / 12.0f, 0.0f, 1.0f), context_.px(2.0f)));
    const float peak = std::max(peakL_, peakR_);
    if (peak < -90.0f)
        std::snprintf(look.readout.data(), look.readout.size(), "-inf");
    else
        std::snprintf(look.readout.data(), look.readout.size(), "%.1f", static_cast<double>(peak));
    return look;
}

float TopBar::narrowRowHeight() const { return std::max(context_.px(48.0f), hba::ui::TouchRouter::kTarget + 4.0f); }

float TopBar::narrowHeight(float width) const {
    const int rows = const_cast<TopBar*>(this)->flowNarrow(context_.px(width), false);
    return narrowRowHeight() * static_cast<float>(rows) / context_.scale;
}

int TopBar::flowNarrow(float widthPx, bool apply) {
    const auto px = [this](float v) { return context_.px(v); };
    const float rowH = narrowRowHeight(), margin = px(14.0f), gap = px(12.0f);
    const auto place = [apply](TextButton& b, float x, float y, float w, float h) {
        if (apply)
            b.setBounds(x, y, w, h);
    };

    // The wordmark, clear of the window's own controls, then the preset and its arrows across the rest of the first
    // row.
    const float lead = std::max(margin, context_.cornerInset + px(6.0f));
    const float markW = px(30.0f);
    const float wordW = textWidth(context_, config_.wordmark, 15.5f, Weight::medium) + px(10.0f);
    place(wordmark_, lead + markW, 0.0f, wordW, rowH);
    const float arrowW = context_.touchPx(28.0f);
    const float nextX = widthPx - margin - arrowW;
    const float prevX = lead + markW + wordW + px(8.0f);
    const float nameX = prevX + arrowW, nameW = std::max(0.0f, nextX - nameX);
    if (apply) {
        markX_ = lead + markW * 0.5f;
        markY_ = rowH * 0.5f;
        presetDetail_ = false;
        name_.setLabel(
            fitText(context_, shownPreset_.empty() ? "Init" : shownPreset_, nameW - px(16.0f), 14.0f, Weight::medium));
    }
    place(prev_, prevX, 0.0f, arrowW, rowH);
    place(name_, nameX, 0.0f, nameW, rowH);
    place(next_, nextX, 0.0f, arrowW, rowH);

    // Then each group whole, from the second row, on the row it fits.
    int rows = 2;
    float x = margin;
    const auto group = [&](float w) {
        if (x > margin && x + w > widthPx - margin) {
            ++rows;
            x = margin;
        }
        const float at = x;
        x += w + gap;
        return std::pair{at, static_cast<float>(rows - 1) * rowH};
    };
    // What only reads (the CPU figure, the meter) takes room left on a row, never a row of its own: off the page.
    const auto spare = [&](float w) -> std::optional<std::pair<float, float>> {
        if (x + w > widthPx - margin)
            return std::nullopt;
        return group(w);
    };
    if (mutate_.isVisible()) {
        const float mutateW = textWidth(context_, "Mutate", kMutateTextSize) + px(14.0f);
        const float amountW = context_.touchPx(32.0f);
        const auto [gx, gy] = group(mutateW + amountW);
        place(mutate_, gx, gy, mutateW, rowH);
        place(mutateAmount_, gx + mutateW, gy, amountW, rowH);
    }
    const float slotW = context_.touchPx(22.0f);
    {
        const auto [gx, gy] = group(2.0f * slotW + px(2.0f));
        place(slotA_, gx, gy, slotW, rowH);
        place(slotB_, gx + slotW + px(2.0f), gy, slotW, rowH);
    }
    const float undoW = context_.touchPx(38.0f);
    {
        const auto [gx, gy] = group(2.0f * undoW + px(6.0f));
        place(undo_, gx, gy, undoW, rowH);
        place(redo_, gx + undoW + px(6.0f), gy, undoW, rowH);
    }
    if (size_.isVisible()) {
        const auto [gx, gy] = group(px(38.0f));
        place(size_, gx, gy, px(38.0f), rowH);
    }
    const auto meter = spare(px(52.0f) + px(8.0f) + px(36.0f));
    if (apply) {
        meterShown_ = meter.has_value();
        if (meter) {
            meterX_ = meter->first;
            meterY_ = meter->second + rowH * 0.5f;
            readoutRight_ = meter->first + px(52.0f) + px(8.0f) + px(36.0f);
        }
    }
    const float cpuW =
        std::max(textWidth(context_, cpuLoadText(1.0f), 11.0f), textWidth(context_, cpuLoadText(0.0f), 11.0f));
    const auto cpu = context_.model.cpuLoad ? spare(cpuW) : std::nullopt;
    if (apply) {
        cpuShown_ = cpu.has_value();
        if (cpu) {
            cpuRight_ = cpu->first + cpuW;
            cpuRow_ = cpu->second;
        }
    }
    return rows;
}

void TopBar::resized() {
    const auto px = [this](float v) { return context_.px(v); };
    const float h = height();
    if (context_.narrow) {
        flowNarrow(width(), true);
        return;
    }
    // How far past each of its sides a control this wide answers a finger (hba::ui::TouchRouter).
    const auto overhang = [this](float w) {
        return context_.touch ? std::max(0.0f, (hba::ui::TouchRouter::kSquare - w) * 0.5f) : 0.0f;
    };
    meterShown_ = cpuShown_ = presetDetail_ = true;
    // Clear of the window's own controls, where an iPad window has them.
    markX_ = px(40.0f) + context_.cornerInset;
    markY_ = h * 0.5f;
    meterX_ = px(1150.0f);
    meterY_ = h * 0.5f;
    readoutRight_ = width() - px(48.0f);
    // Text stops shrinking at kMinTextPx, so on an upright iPad the read-out outgrows its place beside the meter.
    if (context_.touch)
        meterX_ = std::min(meterX_, readoutRight_ - textWidth(context_, "-88.8", 11.0f) - px(6.0f) - px(52.0f));
    cpuRow_ = 0.0f;
    // As wide as the product's name ("strike body" outruns a fixed width), plus room to click.
    wordmark_.setBounds(px(58.0f) + context_.cornerInset, 0.0f,
                        textWidth(context_, config_.wordmark, 15.5f, Weight::medium) + px(10.0f), h);

    // A/B, Undo and Redo end before the meter: with fingers they are wider than the design's, and start further left.
    const float slotW = context_.touchPx(22.0f), undoW = context_.touchPx(38.0f);
    const float buttonsW = 2.0f * (slotW + px(2.0f)) + px(6.0f) + 2.0f * undoW + px(6.0f);
    const float buttonsX = std::min(px(1000.0f), meterX_ - px(12.0f) - buttonsW);

    // Mutate makes a variation to compare: it sits just before A/B, with its amount after it.
    const float amountW = context_.touchPx(32.0f);
    const float mutateW = textWidth(context_, "Mutate", kMutateTextSize) + px(14.0f);
    mutateAmount_.setBounds(buttonsX - px(12.0f) - amountW, 0.0f, amountW, h);
    mutate_.setBounds(mutateAmount_.x() - mutateW, 0.0f, mutateW, h);

    // The CPU figure ends before Mutate, or before A/B where there is none. The room kept for it is its widest
    // figure's, so the preset's place does not follow the figure.
    const float cluster = mutate_.isVisible() ? mutate_.x() : buttonsX;
    cpuRight_ = cluster - px(mutate_.isVisible() ? 14.0f : 12.0f);
    const float cpuW = context_.model.cpuLoad ? std::max(textWidth(context_, cpuLoadText(1.0f), 11.0f),
                                                         textWidth(context_, cpuLoadText(0.0f), 11.0f))
                                              : 0.0f;

    // The preset sits at the centre with its number and arrow before it and its category and arrow after. A long
    // name moves left until that clears the controls on the right, and is cut short where even that is not enough.
    const std::string preset = shownPreset_.empty() ? "Init" : shownPreset_;
    const float arrowW = px(28.0f), catW = textWidth(context_, category_, 11.0f), pad = px(16.0f);
    const float wholeW = textWidth(context_, preset, 14.0f, Weight::medium) + pad;
    // With fingers the arrows stand where neither their squares nor their neighbours' meet. What is after them has a
    // button at its other side, so all it answers past its own width is on theirs.
    const float fromName = overhang(arrowW) + overhang(wholeW);
    const float fromCluster = overhang(arrowW) + 2.0f * overhang(mutate_.isVisible() ? mutateW : slotW);
    const float leftLimit =
        wordmark_.x() + wordmark_.width() + std::max(px(14.0f), overhang(wordmark_.width()) + overhang(arrowW));
    float before = 0.0f, after = 0.0f, rightLimit = 0.0f;
    const auto roomForName = [&] {
        before = std::max(presetDetail_ ? px(74.0f) : 0.0f, arrowW + fromName);
        after = std::max(presetDetail_ ? catW + px(50.0f) : 0.0f, arrowW + fromName);
        rightLimit = cpuShown_ && context_.model.cpuLoad ? cpuRight_ - cpuW - px(14.0f)
                                                         : cluster - std::max(px(14.0f), fromCluster);
        return rightLimit - leftLimit - before - after;
    };
    float room = roomForName();
    // With fingers, what only reads gives way before the name is cut shorter than two fingers' width: its number and
    // category first, then the CPU figure.
    if (context_.touch) {
        const float enough = std::min(wholeW, 2.0f * hba::ui::TouchRouter::kTarget);
        for (bool* shown : {&presetDetail_, &cpuShown_})
            if (room < enough) {
                *shown = false;
                room = roomForName();
            }
    }
    const std::string label = fitText(context_, preset, room - pad, 14.0f, Weight::medium);
    const float nameW = textWidth(context_, label, 14.0f, Weight::medium) + pad;
    const float nameX =
        std::max(std::min(width() * 0.5f - nameW * 0.5f, rightLimit - after - nameW), leftLimit + before);
    name_.setLabel(label);
    name_.setBounds(nameX, 0.0f, nameW, h);
    prev_.setBounds(nameX - before, 0.0f, arrowW, h - px(3.0f));
    next_.setBounds(std::max(presetDetail_ ? nameX + nameW + catW + px(22.0f) : 0.0f, nameX + nameW + fromName), 0.0f,
                    arrowW, h - px(3.0f));

    float x = buttonsX;
    for (auto* b : {&slotA_, &slotB_}) {
        b->setBounds(x, 0.0f, slotW, h);
        x += slotW + px(2.0f);
    }
    x += px(6.0f);
    undo_.setBounds(x, 0.0f, undoW, h);
    redo_.setBounds(x + undoW + px(6.0f), 0.0f, undoW, h);
    size_.setBounds(width() - px(40.0f), 0.0f, px(38.0f), h);
}

void TopBar::draw(visage::Canvas& canvas) {
    const auto px = [this](float v) { return context_.px(v); };
    const Theme& t = context_.theme;
    canvas.setColor(t.bg);
    canvas.rectangle(0.0f, 0.0f, width(), height());

    if (config_.drawMark)
        config_.drawMark(canvas, markX_, markY_, context_.scale);

    const float nameX = name_.x(), nameW = name_.width(), rowH = name_.height();
    const float cy = name_.y() + rowH * 0.5f;
    if (presetDetail_) {
        text(canvas, context_, number_, nameX - px(46.0f), 0.0f, px(40.0f), rowH, 11.0f, 0.4f, Weight::regular,
             visage::Font::kRight);
        text(canvas, context_, category_, nameX + nameW + px(6.0f), 0.0f, px(160.0f), rowH, 11.0f, 0.4f);
    }

    // The name is the door to the library: a rule under it draws out from the centre while it is open.
    if (libraryOpen_.value > 0.01f) {
        const float half = (nameW * 0.5f - px(8.0f)) * libraryOpen_.value;
        canvas.setColor(t.accentA(libraryOpen_.value));
        canvas.rectangle(nameX + nameW * 0.5f - half, cy + px(13.0f), 2.0f * half, std::max(1.0f, px(1.4f)));
    }

    // What the processor takes of each audio block's time, quiet beside the controls it does not belong to.
    if (cpuShown_ && !cpuText_.empty())
        text(canvas, context_, cpuText_, cpuRight_ - px(88.0f), cpuRow_, px(88.0f), rowH, 11.0f, 0.4f, Weight::regular,
             visage::Font::kRight);

    // Output: two hairlines and the peak. Red means a real over (a peak at full scale); a limiter
    // catching peaks under its ceiling is not one. What the limiter takes off shows on its own, as a
    // short mark hanging back from the right end of the scale, so a patch that leans on it reads at a
    // glance without the level itself turning red.
    hline(canvas, 0.0f, height() - 0.5f, width(), 1.0f, t.inkA(0.07f));
    if (!meterShown_)
        return;
    const float mx = meterX_, mw = px(52.0f);
    const float line = std::max(1.0f, px(1.4f));
    const MeterLook look = meterLook();
    for (std::size_t ch = 0; ch < 2; ++ch) {
        const float y = meterY_ - px(2.5f) + static_cast<float>(ch) * px(5.0f);
        canvas.setColor(t.inkA(0.16f));
        canvas.rectangle(mx, y, mw, line);
        canvas.setColor(look.over[ch] ? t.alert : t.ink);
        canvas.rectangle(mx, y, static_cast<float>(look.bar[ch]), line);
    }
    if (look.reduction >= 0) {
        const auto gr = static_cast<float>(look.reduction);
        canvas.setColor(t.alert);
        canvas.rectangle(mx + mw - gr, meterY_ + px(5.5f), gr, std::max(1.0f, px(1.2f)));
    }
    text(canvas, context_, look.readout.data(), readoutRight_ - px(60.0f), meterY_ - rowH * 0.5f, px(60.0f), rowH,
         11.0f, 0.9f, Weight::regular, visage::Font::kRight);
}

} // namespace hba::kit
