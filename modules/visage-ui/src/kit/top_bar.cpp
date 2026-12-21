// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/top_bar.h>

#include <visage/widgets.h>

#include <hba/core/mutate.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <initializer_list>
#include <string>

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
    if (current != shownPreset_ || context_.model.presetScan().revision != filesSeen_) {
        shownPreset_ = std::move(current);
        filesSeen_ = context_.model.presetScan().revision;
        category_.clear();
        number_.clear();
        const auto list = context_.model.presets();
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].name == shownPreset_) {
                category_ = list[i].category;
                char buf[8];
                std::snprintf(buf, sizeof buf, "%03d", static_cast<int>(i) + 1);
                number_ = buf;
                break;
            }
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
    peakL_ = std::max(tel.peakDbLeft, peakL_ - 36.0f * context_.dt);
    peakR_ = std::max(tel.peakDbRight, peakR_ - 36.0f * context_.dt);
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

void TopBar::resized() {
    const auto px = [this](float v) { return context_.px(v); };
    const float h = height();
    // As wide as the product's name ("strike body" outruns a fixed width), plus room to click.
    wordmark_.setBounds(px(58.0f), 0.0f, textWidth(context_, config_.wordmark, 15.5f, Weight::medium) + px(10.0f), h);

    // Mutate makes a variation to compare: it sits just before A/B, with its amount after it.
    const float amountW = context_.touchPx(32.0f);
    const float mutateW = textWidth(context_, "Mutate", kMutateTextSize) + px(14.0f);
    mutateAmount_.setBounds(px(1000.0f) - px(12.0f) - amountW, 0.0f, amountW, h);
    mutate_.setBounds(mutateAmount_.x() - mutateW, 0.0f, mutateW, h);

    // The CPU figure ends before Mutate, or before A/B where there is none. The room kept for it is its widest
    // figure's, so the preset's place does not follow the figure.
    const float cluster = mutate_.isVisible() ? mutate_.x() : px(1000.0f);
    cpuRight_ = cluster - px(mutate_.isVisible() ? 14.0f : 12.0f);
    const float cpuW = context_.model.cpuLoad ? std::max(textWidth(context_, cpuLoadText(1.0f), 11.0f),
                                                         textWidth(context_, cpuLoadText(0.0f), 11.0f))
                                              : 0.0f;
    const float rightLimit = (context_.model.cpuLoad ? cpuRight_ - cpuW : cluster) - px(14.0f);
    const float leftLimit = wordmark_.x() + wordmark_.width() + px(14.0f);

    // The preset sits at the centre with its number and arrow before it and its category and arrow after. A long
    // name moves left until that clears the controls on the right, and is cut short where even that is not enough.
    const float before = px(74.0f), catW = textWidth(context_, category_, 11.0f), after = catW + px(50.0f);
    const float pad = px(16.0f);
    const std::string label = fitText(context_, shownPreset_.empty() ? "Init" : shownPreset_,
                                      rightLimit - leftLimit - before - after - pad, 14.0f, Weight::medium);
    const float nameW = textWidth(context_, label, 14.0f, Weight::medium) + pad;
    const float nameX =
        std::max(std::min(width() * 0.5f - nameW * 0.5f, rightLimit - after - nameW), leftLimit + before);
    name_.setLabel(label);
    name_.setBounds(nameX, 0.0f, nameW, h);
    prev_.setBounds(nameX - before, 0.0f, px(28.0f), h - px(3.0f));
    next_.setBounds(nameX + nameW + catW + px(22.0f), 0.0f, px(28.0f), h - px(3.0f));

    float x = px(1000.0f);
    const float slotW = context_.touchPx(22.0f);
    for (auto* b : {&slotA_, &slotB_}) {
        b->setBounds(x, 0.0f, slotW, h);
        x += slotW + px(2.0f);
    }
    x += px(6.0f);
    const float undoW = context_.touchPx(38.0f);
    undo_.setBounds(x, 0.0f, undoW, h);
    redo_.setBounds(x + undoW + px(6.0f), 0.0f, undoW, h);
    size_.setBounds(width() - px(40.0f), 0.0f, px(38.0f), h);
}

void TopBar::draw(visage::Canvas& canvas) {
    const auto px = [this](float v) { return context_.px(v); };
    const Theme& t = context_.theme;
    canvas.setColor(t.bg);
    canvas.rectangle(0.0f, 0.0f, width(), height());

    const float cy = height() * 0.5f;
    if (config_.drawMark)
        config_.drawMark(canvas, px(40.0f), cy, context_.scale);

    const float nameX = name_.x(), nameW = name_.width();
    text(canvas, context_, number_, nameX - px(46.0f), 0.0f, px(40.0f), height(), 11.0f, 0.4f, Weight::regular,
         visage::Font::kRight);
    text(canvas, context_, category_, nameX + nameW + px(6.0f), 0.0f, px(160.0f), height(), 11.0f, 0.4f);

    // The name is the door to the library: a rule under it draws out from the centre while it is open.
    if (libraryOpen_.value > 0.01f) {
        const float half = (nameW * 0.5f - px(8.0f)) * libraryOpen_.value;
        canvas.setColor(t.accentA(libraryOpen_.value));
        canvas.rectangle(nameX + nameW * 0.5f - half, cy + px(13.0f), 2.0f * half, std::max(1.0f, px(1.4f)));
    }

    // What the processor takes of each audio block's time, quiet beside the controls it does not belong to.
    if (!cpuText_.empty())
        text(canvas, context_, cpuText_, cpuRight_ - px(88.0f), 0.0f, px(88.0f), height(), 11.0f, 0.4f, Weight::regular,
             visage::Font::kRight);

    // Output: two hairlines and the peak. Red means a real over (a peak at full scale); a limiter
    // catching peaks under its ceiling is not one. What the limiter takes off shows on its own, as a
    // short mark hanging back from the right end of the scale, so a patch that leans on it reads at a
    // glance without the level itself turning red.
    const float mx = px(1150.0f), mw = px(52.0f);
    const float line = std::max(1.0f, px(1.4f));
    const MeterLook look = meterLook();
    for (std::size_t ch = 0; ch < 2; ++ch) {
        const float y = cy - px(2.5f) + static_cast<float>(ch) * px(5.0f);
        canvas.setColor(t.inkA(0.16f));
        canvas.rectangle(mx, y, mw, line);
        canvas.setColor(look.over[ch] ? t.alert : t.ink);
        canvas.rectangle(mx, y, static_cast<float>(look.bar[ch]), line);
    }
    if (look.reduction >= 0) {
        const auto gr = static_cast<float>(look.reduction);
        canvas.setColor(t.alert);
        canvas.rectangle(mx + mw - gr, cy + px(5.5f), gr, std::max(1.0f, px(1.2f)));
    }
    text(canvas, context_, look.readout.data(), width() - px(48.0f) - px(60.0f), 0.0f, px(60.0f), height(), 11.0f, 0.9f,
         Weight::regular, visage::Font::kRight);
    hline(canvas, 0.0f, height() - 0.5f, width(), 1.0f, t.inkA(0.07f));
}

} // namespace hba::kit
