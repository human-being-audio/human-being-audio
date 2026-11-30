// SPDX-License-Identifier: AGPL-3.0-or-later
#include "pv/ui/editor.h"

#include "panels.h"
#include "top_bar.h"

#include <hba/ui/editor_window.h>
#include <hba/ui/panel.h>
#include <hba/ui/voice_bar.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace pv::ui {

namespace {
constexpr float kM = metric::margin;
constexpr float kW = kDefaultWidth - 2.0f * kM;
constexpr hba::ui::DesignRect kTopBar{kM, 10.0f, kW, 50.0f};
constexpr hba::ui::DesignRect kWorkspace{kM, 68.0f, kW, 644.0f};
constexpr hba::ui::DesignRect kVoiceBar{kM, 720.0f, kW, hba::ui::kVoiceBarHeight};

using VoiceBar = hba::ui::StudioVoiceBar<Context, ParamFrame, ParamId, ParamKind>;
using Workspace = hba::ui::StageWorkspace<Context, Editor::View>;
} // namespace

struct Editor::Impl final {
    Impl(Model& model, std::function<void()> showAbout)
        : context(model), host(context, static_cast<float>(kDefaultWidth)),
          topBar(context, std::move(showAbout), [this](Editor::View v) { workspace.setView(v); }),
          workspace(context, Editor::View::color, makeStagePanel(context),
                    Workspace::Surface{Editor::View::color, makeColorPanel(context), 434.0f, 120.0f},
                    Workspace::Surface{Editor::View::lattice, makeLatticePanel(context), 206.0f, 280.0f}),
          voiceBar(context, colour::prism, "VOICE",
                   {
                       {ParamId::pitchSource, "Source", colour::prism, 152.0f, false, false},
                       {ParamId::tuningMode, "Tuning", colour::harmonic, 126.0f, false, false},
                       {ParamId::latencyMode, "Latency", colour::tame, 154.0f, false, false},
                       {ParamId::subMono, "Sub Mono", colour::sub, 118.0f, false, false},
                       {ParamId::quality, "OS", colour::prism, 74.0f, false, true},
                   },
                   [this]() -> std::string {
                       const auto& tel = context.model.visuals();
                       if (tel.midiWaiting)
                           return "WAIT";
                       return tel.midiActive ? "MIDI" : describeChordMask(context.model.chordMask());
                   }) {
        host.onKeyPress = [this](const visage::KeyEvent& key) {
            if (key.keyCode() == visage::KeyCode::Number1 && !key.isMainModifier()) {
                topBar.setView(Editor::View::color);
                return true;
            }
            if (key.keyCode() == visage::KeyCode::Number2 && !key.isMainModifier()) {
                topBar.setView(Editor::View::lattice);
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

} // namespace pv::ui
