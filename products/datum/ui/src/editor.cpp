// SPDX-License-Identifier: AGPL-3.0-or-later
#include "dt/ui/editor.h"

#include "panels.h"
#include "top_bar.h"

#include <hba/ui/editor_window.h>
#include <hba/ui/panel.h>
#include <hba/ui/voice_bar.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace dt::ui {

namespace {
constexpr float kM = metric::margin;
constexpr float kW = kDefaultWidth - 2.0f * kM;
constexpr hba::ui::DesignRect kTopBar{kM, 10.0f, kW, 50.0f};
constexpr hba::ui::DesignRect kWorkspace{kM, 68.0f, kW, 644.0f};
constexpr hba::ui::DesignRect kVoiceBar{kM, 720.0f, kW, hba::ui::kVoiceBarHeight};

using VoiceBar = hba::ui::StudioVoiceBar<Context, ParamFrame, ParamId, ParamKind>;

// Hosts the adaptive StagePanel + mutually exclusive SCULPT / ANATOMY / COMPOSE surfaces.
using Workspace = hba::ui::StageWorkspace<Context, Editor::View>;
} // namespace

struct Editor::Impl final {
    Impl(Model& model, std::function<void()> showAbout)
        : context(model), host(context, static_cast<float>(kDefaultWidth)),
          topBar(context, std::move(showAbout), [this](Editor::View v) { workspace.setView(v); }),
          workspace(context, Editor::View::sculpt, makeStagePanel(context),
                    Workspace::Surface{Editor::View::sculpt, makeSculptPanel(context), 468.0f, 80.0f},
                    Workspace::Surface{Editor::View::anatomy, makeAnatomyPanel(context), 236.0f, 120.0f},
                    Workspace::Surface{Editor::View::compose, makeComposePanel(context), 218.0f, 120.0f}),
          voiceBar(context, colour::sub, "VOICE",
                   {
                       {ParamId::keyTrack, "Track", colour::sub, 132.0f, false, false},
                       {ParamId::chokeMode, "Choke", colour::impact, 146.0f, false, false},
                       {ParamId::zeroCross, "Zero-X", colour::sub, 102.0f, false, false},
                       {ParamId::headroomMode, "Headroom", colour::body, 168.0f, false, false},
                       {ParamId::quality, "OS", colour::sub, 76.0f, false, true},
                   },
                   [this]() -> std::string {
                       const float hz = context.model.get(ParamId::tuneHz);
                       const int slot = std::clamp(
                           static_cast<int>(std::lround(context.model.get(ParamId::activeSlot))), 0, kKitSlots - 1);
                       const char slotCh = static_cast<char>('A' + slot);
                       return noteNameForHz(hz) + " \xc2\xb7 " + std::string(1, slotCh);
                   }) {
        host.onKeyPress = [this](const visage::KeyEvent& key) {
            // D auditions active kick slot (leaving Space free for Ableton Live transport!)
            if (key.keyCode() == visage::KeyCode::D && !key.isMainModifier()) {
                context.model.triggerAudition(-1, 0.96f);
                return true;
            }
            if (key.keyCode() == visage::KeyCode::Number1 && !key.isMainModifier()) {
                topBar.setView(Editor::View::sculpt);
                return true;
            }
            if (key.keyCode() == visage::KeyCode::Number2 && !key.isMainModifier()) {
                topBar.setView(Editor::View::anatomy);
                return true;
            }
            if (key.keyCode() == visage::KeyCode::Number3 && !key.isMainModifier()) {
                topBar.setView(Editor::View::compose);
                return true;
            }
            return false;
        };

        host.addPlaced(&topBar, kTopBar);
        host.addPlaced(&workspace, kWorkspace);
        host.addPlaced(&voiceBar, kVoiceBar);
    }

    Context context;
    hba::ui::StudioEditorWindow<Context> host;
    TopBar topBar;
    Workspace workspace;
    VoiceBar voiceBar;
};

Editor::Editor(Model& model, std::function<void()> showAbout)
    : impl_(std::make_unique<Impl>(model, std::move(showAbout))) {
    bindHost(impl_->host, true);
}

Editor::~Editor() { detach(); }
void Editor::setView(View view) { impl_->topBar.setView(view); }

} // namespace dt::ui
