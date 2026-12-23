// SPDX-License-Identifier: GPL-3.0-or-later
// Shared Visage ApplicationWindow + 60fps EventTimer host for studio editors.
#pragma once

#include <hba/ui/controls.h>
#include <hba/ui/editor_size.h>
#include <hba/ui/theme.h>
#include <hba/ui/touch_router.h>
#include <visage/app.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#include <algorithm>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace hba::ui {

struct DesignRect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

template <typename ContextT> class StudioEditorWindow final : public visage::EventTimer {
  public:
    StudioEditorWindow(ContextT& context, float defaultWidth) : context_(context), defaultWidth_(defaultWidth) {
        context_.window = &window_;
        window_.onDraw() = [this](visage::Canvas& canvas) {
            if (onDrawBackground) {
                onDrawBackground(canvas, window_.width(), window_.height());
            } else {
                canvas.setColor(colour::window);
                canvas.fill(0, 0, window_.width(), window_.height());
            }
        };
        // Add to Visage's own resize handler rather than replacing it.
        window_.onResize() += [this] { layout(); };
        window_.setAcceptsKeystrokes(true);
        window_.onKeyPress() = [this](const visage::KeyEvent& key) {
            if (onKeyInput)
                onKeyInput();
            if (key.keyCode() == visage::KeyCode::Tab && !key.isMainModifier()) {
                const auto controls = focusOrder();
                if (controls.empty())
                    return false;
                auto focus =
                    std::find_if(controls.begin(), controls.end(), [](auto* f) { return f->hasKeyboardFocus(); });
                if (key.isShiftDown())
                    focus = focus == controls.begin() || focus == controls.end() ? controls.end() - 1 : focus - 1;
                else if (focus == controls.end() || ++focus == controls.end())
                    focus = controls.begin();
                FocusVisibility::tabbing = true;
                (*focus)->requestKeyboardFocus();
                FocusVisibility::tabbing = false;
                return true;
            }
            if (!key.isMainModifier())
                return false;
            if (key.keyCode() == visage::KeyCode::Z) {
                if (key.isShiftDown())
                    context_.model.redo();
                else
                    context_.model.undo();
                return true;
            }
            if (key.keyCode() == visage::KeyCode::Y) {
                context_.model.redo();
                return true;
            }
            return false;
        };
    }

    ~StudioEditorWindow() override {
        detach();
        context_.window = nullptr;
    }

    // The controls Tab visits, in order: every visible frame that takes keys, depth first as they were added, then as
    // orderFocus arranges them.
    std::vector<visage::Frame*> focusOrder() {
        std::vector<visage::Frame*> controls;
        const auto visit = [&](auto& self, visage::Frame& frame) -> void {
            for (auto* child : frame.children()) {
                if (!child->isVisible())
                    continue;
                if (child->acceptsKeystrokes())
                    controls.push_back(child);
                self(self, *child);
            }
        };
        visit(visit, window_);
        if (orderFocus)
            orderFocus(controls);
        return controls;
    }

    // An editor that puts what a player works with first rearranges Tab's controls here.
    std::function<void(std::vector<visage::Frame*>&)> orderFocus;

    void addPlaced(visage::Frame* child, DesignRect rect) {
        placed_.push_back({child, rect});
        window_.addChild(child);
    }
    const std::vector<std::pair<visage::Frame*, DesignRect>>& placed() const { return placed_; }

    // Puts a placed frame away, or brings it back, and lays out again. While it is away it is hidden, the frames
    // placed below it sit that much higher and those that span it are that much shorter: the design without it.
    void putAway(visage::Frame* frame, bool away) {
        if ((away_ == frame) == away)
            return;
        away_ = away ? frame : nullptr;
        frame->setVisible(!away);
        if (window_.width() > 0.0f)
            layout();
    }

    // With fingers (Context::touch) the deck shows touchDeckGrowth(scale) design pixels taller, and what is placed to
    // end where it starts (the stage) that much shorter, so its rows sit a finger apart.
    void setDeck(visage::Frame* deck) { deck_ = deck; }

    // How an editor shows in a window narrower than kNarrowBelow with fingers: `lay` places `frames` in a window of
    // this many logical pixels, and `leave` puts back what the design shows of them. What is placed besides them (the
    // overlays) covers the window. Nothing scrolls it: what `lay` leaves outside the window is out of a finger's reach.
    // An editor without one shows its design whole at every width.
    struct Narrow {
        std::vector<visage::Frame*> frames;
        std::function<void(float width, float height)> lay;
        std::function<void()> leave;
    };
    void setNarrow(Narrow narrow) { narrow_ = std::move(narrow); }
    bool hasNarrow() const { return static_cast<bool>(narrow_.lay); }
    bool isNarrow() const { return narrowNow_; }
    // Lays the editor out again after a change in the context that moves no frame (the window's corner controls): each
    // placed frame lays itself out, whether or not its bounds changed.
    void relayoutAll() {
        layout();
        for (const auto& [frame, rect] : placed_) {
            frame->resized();
            frame->redraw();
        }
    }

    void layout() {
        if (layoutNarrow())
            return;
        if constexpr (requires { context_.narrow = false; })
            context_.narrow = false;
        if (std::exchange(wasNarrow_, false)) {
            if (narrow_.leave)
                narrow_.leave();
            if (away_ != nullptr)
                away_->setVisible(false);
        }
        context_.scale = window_.width() / defaultWidth_;
        float grow = 0.0f;
        if constexpr (requires { static_cast<bool>(context_.touch); })
            grow = context_.touch && deck_ != nullptr && away_ != deck_ ? touchDeckGrowth(context_.scale) : 0.0f;
        DesignRect gap, deck;
        for (const auto& [frame, r] : placed_) {
            if (frame == away_)
                gap = r;
            if (frame == deck_)
                deck = r;
        }
        for (const auto& [frame, placed] : placed_) {
            if (frame == away_)
                continue;
            DesignRect r = placed;
            if (frame == deck_) {
                r.y -= grow;
                r.height += grow;
            } else if (grow > 0.0f && r.y < deck.y && r.y + r.height == deck.y) {
                r.height -= grow;
            }
            if (r.y >= gap.y + gap.height)
                r.y -= gap.height;
            else if (r.y + r.height >= gap.y + gap.height)
                r.height -= gap.height;
            frame->setBounds(context_.px(r.x), context_.px(r.y), context_.px(r.width), context_.px(r.height));
        }
        window_.redrawAll();
    }

    bool layoutNarrow() {
        bool touch = false;
        if constexpr (requires { static_cast<bool>(context_.touch); })
            touch = context_.touch;
        const float w = window_.width();
        narrowNow_ = touch && hasNarrow() && w > 0.0f && w < kNarrowBelow;
        if (!narrowNow_)
            return false;
        if constexpr (requires { context_.narrow = true; })
            context_.narrow = true;
        wasNarrow_ = true;
        context_.scale = narrowScale(w, window_.height());
        narrow_.lay(w, window_.height());
        for (const auto& [frame, placed] : placed_)
            if (!inNarrow(frame))
                frame->setBounds(0.0f, 0.0f, w, window_.height());
        window_.redrawAll();
        return true;
    }

    void timerCallback() override {
        context_.model.refreshVisuals();
        if (onBeforeLiveTick)
            onBeforeLiveTick();
        if constexpr (requires { static_cast<double>(context_.now); })
            touch_.tick(static_cast<double>(context_.now));
        // Controls may add or remove themselves while ticking, so walk a copy
        // and verify each control is still registered before invoking tick().
        // The copy reuses its capacity, so a steady UI doesn't allocate every frame.
        tickList_.assign(context_.live.begin(), context_.live.end());
        for (std::size_t i = 0; i < tickList_.size(); ++i) {
            auto* frame = tickList_[i];
            const bool alive = (i < context_.live.size() && context_.live[i] == frame) ||
                               std::find(context_.live.begin(), context_.live.end(), frame) != context_.live.end();
            if (alive)
                frame->tick();
        }
    }

    void attach(void* parentView, int width, int height) {
#if defined(_WIN32)
        window_.show(visage::Dimension::nativePixels(static_cast<float>(width)),
                     visage::Dimension::nativePixels(static_cast<float>(height)), parentView);
#else
        window_.setWindowDimensions(static_cast<float>(width), static_cast<float>(height));
        window_.show(parentView);
#endif
#if defined(__APPLE__) && TARGET_OS_IOS
        if (auto* w = window_.window())
            w->setTouchHandler(&touchBridge_);
#endif
        startTimer(16);
    }

    void detach() {
        stopTimer();
        touch_.cancelAll();
        if (window_.isShowing())
            window_.close();
    }

    void setSize(int width, int height) {
#if defined(_WIN32)
        window_.setNativeWindowDimensionsFromHost(width, height);
#else
        window_.setWindowDimensionsFromHost(width, height);
#endif
    }

#if defined(__linux__)
    int eventFd() const {
        auto* w = window_.window();
        return w != nullptr ? w->posixFd() : -1;
    }

    void dispatchEvents() {
        if (auto* w = window_.window())
            w->processPluginFdEvents();
    }
#endif

    void renderToPng(const std::string& path, int width, int height, bool relayoutAfterWindowless = false) {
        timerCallback();
        if (relayoutAfterWindowless) {
            window_.setWindowDimensions(static_cast<float>(width), static_cast<float>(height));
            window_.setWindowless(width, height);
            layout();
            timerCallback();
        } else {
            window_.setWindowless(width, height);
        }
        window_.takeScreenshot().save(path);
    }

    visage::ApplicationWindow& window() { return window_; }
    visage::Frame& rootFrame() { return window_; }
    // A touch screen's fingers on the editor: the iPad's, and the tests' (hba::kit::Shell::finger).
    TouchRouter& touch() { return touch_; }
    const TouchRouter& touch() const { return touch_; }

    std::function<void(visage::Canvas&, float, float)> onDrawBackground;
    std::function<void()> onBeforeLiveTick;
    // A key no control took.
    std::function<void()> onKeyInput;

  private:
    bool inNarrow(const visage::Frame* frame) const {
        return std::find(narrow_.frames.begin(), narrow_.frames.end(), frame) != narrow_.frames.end();
    }

    ContextT& context_;
    float defaultWidth_ = 1280.0f;
    visage::ApplicationWindow window_;
    TouchRouter touch_{window_};
#if defined(__APPLE__) && TARGET_OS_IOS
    struct TouchBridge final : visage::Window::TouchHandler {
        explicit TouchBridge(TouchRouter& router) : router_(router) {}
        void touchDown(long long touch, visage::Point at) override { router_.down(touch, at); }
        void touchMove(long long touch, visage::Point at) override { router_.move(touch, at); }
        void touchUp(long long touch, visage::Point at, bool cancelled) override { router_.up(touch, at, cancelled); }
        TouchRouter& router_;
    } touchBridge_{touch_};
#endif
    std::vector<std::pair<visage::Frame*, DesignRect>> placed_;
    visage::Frame* away_ = nullptr;
    visage::Frame* deck_ = nullptr;
    Narrow narrow_;
    bool narrowNow_ = false, wasNarrow_ = false;
    std::remove_cvref_t<decltype(std::declval<ContextT&>().live)> tickList_;
};

} // namespace hba::ui
