// SPDX-License-Identifier: AGPL-3.0-or-later
#include "vl/ui/editor.h"

#include "panels.h"
#include "top_bar.h"

#include <hba/core/note_name.h>
#include <hba/ui/editor_window.h>
#include <hba/ui/voice_bar.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace vl::ui {

namespace {
constexpr float kM = metric::margin;
constexpr float kW = static_cast<float>(kDefaultWidth) - 2.0f * kM;
constexpr hba::ui::DesignRect kTopBar{kM, 10.0f, kW, 52.0f};
constexpr hba::ui::DesignRect kStage{kM, 70.0f, kW, 196.0f};
constexpr hba::ui::DesignRect kSynthDeck{kM, 274.0f, kW, 284.0f};
constexpr hba::ui::DesignRect kModFxDeck{kM, 566.0f, kW, 182.0f};
constexpr hba::ui::DesignRect kVoiceBar{kM, 756.0f, kW, hba::ui::kVoiceBarHeight};

using VoiceBar = hba::ui::StudioVoiceBar<Context, ParamFrame, ParamId, ParamKind>;
} // namespace

struct Editor::Impl final {
    Impl(Model& model, std::function<void()> showAbout)
        : context(model), host(context, static_cast<float>(kDefaultWidth)), topBar(context, std::move(showAbout)),
          stage(makeStagePanel(context)), synthDeck(makeSynthDeck(context)), modFxDeck(makeModFxDeck(context)),
          voiceBar(context, colour::osc, "VOICE",
                   {
                       {ParamId::playMode, "Mode", colour::osc, 114.0f, false, false},
                       {ParamId::glide, "Glide", colour::osc, 124.0f, true, false},
                       {ParamId::bendRange, "Bend", colour::filt, 94.0f, false, false},
                       {ParamId::octave, "Oct", colour::mod, 94.0f, false, false},
                       {ParamId::monoSubHz, "Mono Sub", colour::mod, 146.0f, true, false},
                       {ParamId::outputGain, "Output", colour::text, 134.0f, true, false},
                       {ParamId::quality, "OS", colour::osc, 72.0f, false, true},
                   },
                   [this]() -> std::string {
                       const auto& v = context.model.visuals();
                       const int note = v.activeNote >= 0 ? v.activeNote : 60;
                       const bool isPoly = static_cast<int>(std::lround(context.model.get(ParamId::playMode))) ==
                                           static_cast<int>(PlayMode::poly16);
                       const std::string n = hba::core::midiNoteName(note, false);
                       if (isPoly)
                           return n + " \xc2\xb7 " + std::to_string(std::max(0, v.activeVoices)) + "/16v";
                       return n + (v.sounding ? " \xc2\xb7 1v" : "");
                   }) {
        host.addPlaced(&topBar, kTopBar);
        host.addPlaced(stage.get(), kStage);
        host.addPlaced(synthDeck.get(), kSynthDeck);
        host.addPlaced(modFxDeck.get(), kModFxDeck);
        host.addPlaced(&voiceBar, kVoiceBar);
    }

    Context context;
    hba::ui::StudioEditorWindow<Context> host;
    TopBar topBar;
    std::unique_ptr<Panel> stage, synthDeck, modFxDeck;
    VoiceBar voiceBar;
};

Editor::Editor(Model& model, std::function<void()> showAbout)
    : impl_(std::make_unique<Impl>(model, std::move(showAbout))) {}

Editor::~Editor() { detach(); }
void Editor::attach(void* parentView, int width, int height) { impl_->host.attach(parentView, width, height); }
void Editor::detach() { impl_->host.detach(); }
visage::Frame& Editor::rootFrame() { return impl_->host.window(); }
void Editor::setSize(int width, int height) { impl_->host.setSize(width, height); }

#if defined(__linux__)
int Editor::eventFd() const { return impl_->host.eventFd(); }
void Editor::dispatchEvents() { impl_->host.dispatchEvents(); }
#endif

void Editor::renderToPng(const std::string& path, int width, int height) {
    impl_->host.renderToPng(path, width, height, true);
}

} // namespace vl::ui
