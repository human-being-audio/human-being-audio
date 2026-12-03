// SPDX-License-Identifier: AGPL-3.0-or-later
// Cutline's look and what the editor is looking at. The studio's ink on near-black and one light, Cutline's own hue
// (OKLCH 262, its website card's). The context adds to the kit's: the page in focus, the grid's brush and view, and
// the lane in focus.
#pragma once

#include "cl/groove.h"
#include "cl/ui/model.h"

#include <hba/kit/anim.h>
#include <hba/kit/context.h>
#include <hba/kit/text.h>

#include <algorithm>
#include <functional>

namespace cl::ui {

using hba::kit::caps;
using hba::kit::capsWidth;
using hba::kit::hline;
using hba::kit::lerp;
using hba::kit::Live;
using hba::kit::Smooth;
using hba::kit::tabular;
using hba::kit::text;
using hba::kit::textWidth;
using hba::kit::vline;
using hba::kit::Weight;

inline constexpr float kHue = 262.0f;

// The deck's pages: the stations along the stage's foot, then Motion and the library.
enum class Focus { groove, fill, lanes, play, slicer, output, motion, library };
inline constexpr int kStationCount = 6; // groove .. output
// The Motion tabs: the two modulators, the matrix, the responses.
inline constexpr int kMatrixTab = kMotionCount;
inline constexpr int kResponsesTab = kMotionCount + 1;
// The Groove page's tabs.
enum class GrooveTab { density, swing, dynamics };

struct Context : hba::kit::Context {
    explicit Context(Model& m) : hba::kit::Context(m), model(m) {
        theme.accent = hba::kit::oklchArgb(kHue);
        selectedSource = static_cast<int>(ModSource::macro1); // what Alt-drag sets until another is picked
    }

    Model& model;
    Focus focus = Focus::groove;
    Focus beforeLibrary = Focus::groove;
    int motionTab = 0;
    GrooveTab grooveTab = GrooveTab::density;
    std::function<void()> onFocusChanged;

    // The grid's own state (the editor's, not saved): the layer a new step takes, whether the grid shows the fill
    // bar, and the lane the Lanes page shows.
    Layer brush = Layer::groove;
    bool fillView = false;
    int lane = 0;

    void setFocus(Focus f) {
        if (f == focus)
            return;
        focus = f;
        if (onFocusChanged)
            onFocusChanged();
    }
    void toggleLibrary() {
        if (focus == Focus::library) {
            setFocus(beforeLibrary);
        } else {
            beforeLibrary = focus;
            setFocus(Focus::library);
        }
    }
    void setMotion(int tab) {
        if (focus == Focus::motion && tab == motionTab)
            return;
        motionTab = tab;
        focus = Focus::motion;
        if (onFocusChanged)
            onFocusChanged();
    }
    void selectLane(int l) { lane = std::clamp(l, 0, kDrumLaneCount - 1); }

    // The scene the grid edits: the Scene parameter's (it is the one that plays once a switch lands).
    int scene() const { return std::clamp(static_cast<int>(model.get(ParamId::scene) + 0.5f), 0, kSceneCount - 1); }
    const Pattern& pattern() const { return model.groove().bank.scenes[static_cast<std::size_t>(scene())]; }
    EngineMode mode() const {
        return static_cast<EngineMode>(std::clamp(static_cast<int>(model.get(ParamId::engineMode) + 0.5f), 0, 1));
    }
    NoteMap noteMap() const {
        return static_cast<NoteMap>(
            std::clamp(static_cast<int>(model.get(ParamId::noteMap) + 0.5f), 0, kNoteMapCount - 1));
    }
};

// A lane's name in the kit map in use, as the grid writes it ("Kick", "HH open").
std::string laneName(const Context& ctx, int lane);

} // namespace cl::ui
