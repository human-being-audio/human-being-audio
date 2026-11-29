// SPDX-License-Identifier: AGPL-3.0-or-later
#include "lg/ui/editor.h"

#include "inspector.h"
#include "keyboard_lens.h"
#include "song_strip.h"
#include "stage_view.h"
#include "timeline.h"
#include "top_bar.h"

#include <hba/ui/editor_window.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace lg::ui {

namespace {
// The window at its design size: top bar, song strip, timeline beside the inspector, keyboard beside the lens.
constexpr hba::ui::DesignRect kTopBar{0.0f, 0.0f, 1240.0f, 48.0f};
constexpr hba::ui::DesignRect kStrip{10.0f, 56.0f, 1220.0f, 90.0f};
constexpr hba::ui::DesignRect kTimeline{10.0f, 154.0f, 912.0f, 504.0f};
constexpr hba::ui::DesignRect kInspector{930.0f, 154.0f, 300.0f, 504.0f};
constexpr hba::ui::DesignRect kStage{10.0f, 154.0f, 1220.0f, 504.0f};
constexpr hba::ui::DesignRect kKeyboard{10.0f, 666.0f, 912.0f, 84.0f};
constexpr hba::ui::DesignRect kKeyboardFull{10.0f, 666.0f, 1220.0f, 84.0f};
constexpr hba::ui::DesignRect kLens{930.0f, 666.0f, 300.0f, 84.0f};
constexpr hba::ui::DesignRect kOverlay{0.0f, 0.0f, 1240.0f, 760.0f};

// Floating hover tooltip pill: appears smoothly after a brief dwell so fast mouse sweeps never flash.
class TooltipOverlay final : public visage::Frame, public Live {
  public:
    explicit TooltipOverlay(Context& context) : context_(context) {
        setIgnoresMouseEvents(true, false);
        setOnTop(true);
        context_.live.push_back(this);
    }
    ~TooltipOverlay() override { std::erase(context_.live, static_cast<Live*>(this)); }

    void tick() override {
        const auto now = std::chrono::steady_clock::now();
        if (context_.tooltipSeq != seenSeq_) {
            seenSeq_ = context_.tooltipSeq;
            if (context_.tooltipText.empty()) {
                if (visible_) {
                    visible_ = false;
                    redraw();
                }
                pending_ = false;
            } else {
                // If a tooltip was already showing, switch right away when moving between adjacent controls.
                pending_ = true;
                pendingSince_ = visible_ ? now - std::chrono::milliseconds(300) : now;
            }
        }
        if (pending_ && !context_.tooltipText.empty()) {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - pendingSince_).count();
            if (elapsed >= 260) {
                const bool changed = !visible_ || shownText_ != context_.tooltipText || shownX_ != context_.tooltipX ||
                                     shownBottom_ != context_.tooltipBottom;
                visible_ = true;
                shownText_ = context_.tooltipText;
                shownX_ = context_.tooltipX;
                shownTop_ = context_.tooltipTop;
                shownBottom_ = context_.tooltipBottom;
                if (changed)
                    redraw();
            }
        }
    }

    void draw(visage::Canvas& canvas) override {
        if (!visible_ || shownText_.empty())
            return;
        const Paint p{canvas, context_.scale};
        const float winW = width() / p.s;
        const float winH = height() / p.s;
        constexpr float kFontSize = 11.0f;
        constexpr float kPadX = 10.0f;
        constexpr float kBoxH = 24.0f;
        const float maxW = std::min(420.0f, winW - 24.0f);
        const std::string text = ellipsize(shownText_, kFontSize, Weight::medium, maxW - 2.0f * kPadX);
        const float boxW = std::min(maxW, std::ceil(textWidth(text, kFontSize, Weight::medium)) + 2.0f * kPadX);
        const float x = std::clamp(shownX_ - boxW * 0.5f, 10.0f, std::max(10.0f, winW - boxW - 10.0f));
        float y = shownBottom_ + 7.0f;
        if (y + kBoxH > winH - 8.0f)
            y = std::max(8.0f, shownTop_ - kBoxH - 7.0f);

        p.rect(0x66000000u, x + 1.0f, y + 2.5f, boxW, kBoxH, 7.0f);
        p.rect(colour::tooltipBg, x, y, boxW, kBoxH, 7.0f);
        p.border(colour::tooltipBorder, x, y, boxW, kBoxH, 7.0f, 1.0f);
        p.text(text, kFontSize, Weight::medium, colour::text, x + kPadX, y, boxW - 2.0f * kPadX, kBoxH,
               visage::Font::kCenter);
    }

  private:
    Context& context_;
    std::uint64_t seenSeq_ = 0;
    bool pending_ = false;
    bool visible_ = false;
    std::chrono::steady_clock::time_point pendingSince_{};
    std::string shownText_;
    float shownX_ = 0.0f;
    float shownTop_ = 0.0f;
    float shownBottom_ = 0.0f;
};
} // namespace

struct Editor::Impl final {
    Impl(Model& model, std::function<void()> showAbout)
        : context(model), host(context, static_cast<float>(kDefaultWidth)), topBar(context, std::move(showAbout)),
          strip(context), timeline(context), inspector(context), stage(context), keyboard(context), lens(context),
          tooltip(context) {
        host.addPlaced(&topBar, kTopBar);
        host.addPlaced(&strip, kStrip);
        host.addPlaced(&timeline, kTimeline);
        host.addPlaced(&inspector, kInspector);
        host.addPlaced(&stage, kStage);
        stage.setVisible(false);
        host.window().addChild(&keyboard);
        host.addPlaced(&lens, kLens);
        host.addPlaced(&tooltip, kOverlay);
        host.window().onResize() += [this] { updateKeyboardBounds(); };
        host.onKeyPress = [this](const visage::KeyEvent& key) {
            if (!key.isMainModifier() && !key.isRepeat() && key.keyCode() == visage::KeyCode::Space) {
                context.model.togglePreview(context.focus);
                return true;
            }
            return false;
        };
        // Before the panels tick: Follow moves the focus to whatever plays, then the selection is kept valid.
        host.onBeforeLiveTick = [this] {
            if (context.doc().loadCount() != context.loadsSeen)
                context.songLoaded();
            const auto& t = context.model.telemetry();
            if (t.playing)
                context.followTo(t.performance.item);
            context.validate();
            if (stageModeShown != context.stageMode) {
                stageModeShown = context.stageMode;
                timeline.setVisible(!stageModeShown);
                inspector.setVisible(!stageModeShown);
                stage.setVisible(stageModeShown);
                if (stageModeShown)
                    stage.redraw();
            }
            if (lensLayoutShown != context.lens || keyboardScale != context.scale) {
                lensLayoutShown = context.lens;
                keyboardScale = context.scale;
                updateKeyboardBounds();
            }
        };
    }

    void updateKeyboardBounds() {
        const auto& r = context.lens ? kKeyboard : kKeyboardFull;
        keyboard.setBounds(context.px(r.x), context.px(r.y), context.px(r.width), context.px(r.height));
        keyboard.redraw();
    }

    Context context;
    hba::ui::StudioEditorWindow<Context> host;
    TopBar topBar;
    SongStrip strip;
    Timeline timeline;
    Inspector inspector;
    StageView stage;
    KeyboardPanel keyboard;
    LensCard lens;
    TooltipOverlay tooltip;
    bool stageModeShown = false;
    bool lensLayoutShown = true;
    float keyboardScale = 0.0f;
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

void Editor::focusItem(ItemRef item) { impl_->context.focusOn(item); }

void Editor::selectChord(ItemRef item, int span) { impl_->context.selectChord(item, span); }

void Editor::selectPart(Role role) { impl_->context.selectPart(role); }

void Editor::setFollow(bool follow) {
    impl_->context.follow = follow;
    impl_->context.changed();
}

void Editor::setLens(bool on) {
    impl_->context.lens = on;
    impl_->context.changed();
}

void Editor::setStageMode(bool on) {
    impl_->context.stageMode = on;
    impl_->context.changed();
}

void Editor::renderToPng(const std::string& path, int width, int height) {
    impl_->host.renderToPng(path, width, height, true);
}

} // namespace lg::ui
