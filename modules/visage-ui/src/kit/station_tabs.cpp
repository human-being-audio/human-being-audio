// SPDX-License-Identifier: GPL-3.0-or-later
#include <hba/kit/station_tabs.h>

#include <hba/kit/text.h>
#include <hba/ui/touch_router.h>

#include <algorithm>

namespace hba::kit {

namespace {
constexpr float kMargin = 16.0f, kAbove = 4.0f; // design pixels: at the row's ends, and over and under a tab
} // namespace

float StationTabs::height() const {
    return std::max(context_.px(48.0f), hba::ui::TouchRouter::kSquare) + 2.0f * context_.px(kAbove);
}

float StationTabs::centre(std::size_t index) const {
    return context_.px(left_ + across_ * (static_cast<float>(index) + 0.5f) / count_);
}

float StationTabs::width() const { return context_.px(across_ / count_); }

void StationTabs::place(visage::Bounds row, const std::vector<Hotspot*>& tabs) {
    if (tabs.empty())
        return;
    count_ = static_cast<float>(tabs.size());
    const float whole = row.width() / context_.scale, finger = hba::ui::TouchRouter::kSquare / context_.scale;
    const float margin = std::clamp(0.5f * (whole - finger * count_), 0.0f, kMargin);
    left_ = row.x() / context_.scale + margin;
    across_ = whole - 2.0f * margin;
    top_ = row.y() / context_.scale + kAbove;
    foot_ = row.bottom() / context_.scale - kAbove;
    for (std::size_t i = 0; i < tabs.size(); ++i)
        tabs[i]->setBounds(centre(i) - width() * 0.5f, context_.px(top_), width(), context_.px(foot_ - top_));
}

void StationTabs::draw(visage::Canvas& canvas, std::size_t index, const StationTab& tab) const {
    const auto px = [this](float design) { return context_.px(design); };
    const float w = width() - px(gaps_.tabs), top = px(top_), h = px(foot_ - top_);
    const float x = centre(index) - 0.5f * w, middle = top + 0.5f * h;
    if (tab.open) {
        canvas.setColor(hba::ui::colour::withAlpha(tab.light, 0.12f));
        canvas.roundedRectangle(x, top, w, h, px(5.0f));
        canvas.setColor(tab.light);
        canvas.rectangle(x + px(6.0f), top + h - px(2.0f), w - px(12.0f), px(2.0f));
    }
    const float room = w - px(2.0f * gaps_.words), most = std::min(room, w - px(2.0f));
    const auto line = [&](const std::string& words, float y, float size, float alpha, Weight weight) {
        text(canvas, context_, fitText(context_, words, most, size, weight), x + px(gaps_.words), y, room,
             px(size + 5.0f), size, alpha, weight, visage::Font::kCenter);
    };
    line(tab.name, middle - px(16.0f), 11.2f, tab.open ? 0.98f : 0.68f, tab.open ? Weight::semibold : Weight::medium);
    line(tab.brief, middle + px(0.5f), 9.5f, tab.open ? 0.76f : 0.46f, Weight::regular);
}

} // namespace hba::kit
