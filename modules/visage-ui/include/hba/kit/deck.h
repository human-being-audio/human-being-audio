// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/kit/anim.h>
#include <hba/kit/context.h>
#include <visage/ui.h>

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

namespace hba::kit {

template <class ProductPanel> class DeckPages : public ProductPanel {
  protected:
    using ProductPanel::ProductPanel;

    std::size_t addPage(std::unique_ptr<visage::Frame> page) {
        pages_.push_back(std::move(page));
        return pages_.size() - 1;
    }

    std::size_t pageCount() const { return pages_.size(); }

    void showInitialPage() {
        for (auto& page : pages_) {
            this->addChild(page.get());
            page->setVisible(false);
        }
        current_ = wanted();
        pages_[current_]->setVisible(true);
        reveal_.snap(1.0f);
    }

  public:
    // The page showing, as tall as it lays itself out in the narrow column.
    float narrowHeight(float width) const override {
        const auto* panel = dynamic_cast<const Panel*>(pages_.empty() ? nullptr : pages_[current_].get());
        return panel != nullptr ? panel->narrowHeight(width) : 0.0f;
    }

  private:
    virtual std::size_t wanted() const = 0;

    void resized() final { place(); }

    void tick() final {
        const std::size_t want = wanted();
        if (want != current_) {
            pages_[current_]->setVisible(false);
            pages_[current_]->setAlphaTransparency(1.0f);
            current_ = want;
            pages_[current_]->setVisible(true);
            reveal_.snap(0.0f);
            reveal_.target = 1.0f;
            if (this->context_.narrow && this->context_.relayout)
                this->context_.relayout();
            place();
        }
        if (reveal_.step(this->context_.dt, 0.07f)) {
            place();
            this->redraw();
        }
    }

    void place() {
        const float t = smoothstep(reveal_.value);
        auto& page = *pages_[current_];
        page.setBounds(0.0f, (1.0f - t) * this->px(10.0f), this->width(), this->height());
        page.setAlphaTransparency(reveal_.value >= 1.0f ? 1.0f : t);
    }

    std::vector<std::unique_ptr<visage::Frame>> pages_;
    std::size_t current_ = 0;
    Smooth reveal_;
};

} // namespace hba::kit
