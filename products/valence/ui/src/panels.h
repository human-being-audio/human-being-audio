// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "controls.h"

#include <memory>
#include <vector>

namespace vl::ui {

// A frame that ticks with the editor and owns its children.
class Panel : public visage::Frame, public Live {
  public:
    explicit Panel(Context& context) : context_(context) { context_.live.push_back(this); }
    ~Panel() override { std::erase(context_.live, static_cast<Live*>(this)); }

    void tick() override {}

  protected:
    template <class Child, class... Args> Child& add(Args&&... args) {
        auto child = std::make_unique<Child>(std::forward<Args>(args)...);
        auto* raw = child.get();
        addChild(raw);
        owned_.push_back(std::move(child));
        return *raw;
    }

    float px(float designPixels) const { return context_.px(designPixels); }

    Context& context_;

  private:
    std::vector<std::unique_ptr<visage::Frame>> owned_;
};

std::unique_ptr<Panel> makeBench(Context& context);    // the signal path
std::unique_ptr<Panel> makeDeck(Context& context);     // the focused element's controls
std::unique_ptr<Panel> makeMacroBar(Context& context); // eight macros and the voice line
std::unique_ptr<Panel> makeLibrary(Context& context);  // the preset browser (a deck page)

// Motion editors used by the deck.
std::unique_ptr<Panel> makeCurveEditor(Context& context, int lane);
std::unique_ptr<Panel> makeMatrixEditor(Context& context);
std::unique_ptr<Panel> makeShapeShelf(Context& context, int lane); // factory and saved LFO shapes

} // namespace vl::ui
