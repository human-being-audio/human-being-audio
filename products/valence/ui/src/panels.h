// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <hba/kit/voicing.h>

#include "controls.h"
#include "vl/envelope.h"

#include <hba/kit/motion.h>
#include <hba/kit/top_bar.h>

#include <memory>
#include <vector>

namespace vl::ui {

// A frame that ticks with the editor and owns its children.
// Valence's voicing, in the kit's standard words (the Output page, the macro bar's summary). It has no
// separate portamento mode: its glide applies to every note (legato modes glide only when tied).
inline hba::kit::Voicing voicing() {
    hba::kit::Voicing v;
    v.mode = static_cast<int>(ParamId::playMode);
    v.glide = static_cast<int>(ParamId::glide);
    v.bend = static_cast<int>(ParamId::bendRange);
    v.octave = static_cast<int>(ParamId::octave);
    v.quality = static_cast<int>(ParamId::quality);
    // The glide as the engine plays it (an RC curve that arrives at the glide time), in seconds.
    v.glideProgress = [](float seconds, float time) {
        return static_cast<float>(glideProgressAt(static_cast<double>(seconds), static_cast<double>(time)));
    };
    return v;
}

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

std::unique_ptr<Panel> makeBench(Context& context);              // the signal path
std::unique_ptr<Panel> makeDeck(Context& context);               // the focused element's controls
std::unique_ptr<hba::kit::Panel> makeMacroBar(Context& context); // eight macros and the voice line
std::unique_ptr<hba::kit::Panel> makeLibrary(Context& context);  // the preset browser, with spectral prints

// Motion editors used by the deck are the kit's (hba/kit/motion.h).
using hba::kit::makeCurveEditor;
using hba::kit::makeMatrixEditor;
using hba::kit::makeShapeShelf;

// The studio top bar, in Valence's mark and name.
hba::kit::TopBarConfig topBarConfig(Context& context, std::function<void()> showAbout);

} // namespace vl::ui
