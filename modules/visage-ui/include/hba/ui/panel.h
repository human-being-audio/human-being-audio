// SPDX-License-Identifier: GPL-3.0-or-later
// Shared studio panel frames: a ticked panel base that owns its child controls, and a stage + view-switched
// surface workspace.
#pragma once

#include <hba/ui/theme.h>
#include <visage/ui.h>

#include <algorithm>
#include <concepts>
#include <memory>
#include <utility>
#include <vector>

namespace hba::ui {

// Registers itself with context.live for the panel's lifetime; add<Child>(...) creates a child frame the
// panel owns. ContextT is a StudioContext (or anything with the same model / scale / live / px members).
template <ScaledContext ContextT> class StudioPanel : public visage::Frame, public Live {
  public:
    explicit StudioPanel(ContextT& context) : context_(context) { context_.live.push_back(this); }
    ~StudioPanel() override { std::erase(context_.live, static_cast<Live*>(this)); }

    void tick() override {}

  protected:
    template <typename Child, typename... Args> Child& add(Args&&... args) {
        auto child = std::make_unique<Child>(std::forward<Args>(args)...);
        Child& ref = *child;
        addChild(child.get());
        owned_.push_back(std::move(child));
        return ref;
    }

    float px(float designPixels) const { return context_.px(designPixels); }
    void drawChrome(visage::Canvas& canvas) const { drawPanel(canvas, context_, 0.0f, 0.0f, width(), height()); }

    ContextT& context_;

  private:
    std::vector<std::unique_ptr<visage::Frame>> owned_;
};

// A stage frame on top with one of several mutually exclusive surfaces below it. Each surface belongs to
// a view and sets, in design pixels, how tall the stage is in that view and the surface's minimum height.
template <ScaledContext ContextT, typename ViewT> class StageWorkspace final : public visage::Frame {
  public:
    struct Surface {
        ViewT view;
        std::unique_ptr<visage::Frame> frame;
        float stageHeight;
        float minHeight;
    };

    template <std::same_as<Surface>... Surfaces>
    StageWorkspace(ContextT& context, ViewT initialView, std::unique_ptr<visage::Frame> stage, Surfaces... surfaces)
        : context_(context), stage_(std::move(stage)) {
        addChild(stage_.get());
        (addSurface(std::move(surfaces)), ...);
        setView(initialView);
    }

    void setView(ViewT view) {
        view_ = view;
        for (const auto& surface : surfaces_)
            surface.frame->setVisible(surface.view == view);
        layoutChildren();
    }

    ViewT view() const { return view_; }

    void resized() override { layoutChildren(); }

  private:
    void addSurface(Surface surface) {
        addChild(surface.frame.get());
        surfaces_.push_back(std::move(surface));
    }

    void layoutChildren() {
        const float gap = context_.px(metric::gap);
        for (const auto& surface : surfaces_) {
            if (surface.view != view_)
                continue;
            const float stageH = context_.px(surface.stageHeight);
            stage_->setBounds(0.0f, 0.0f, width(), stageH);
            surface.frame->setBounds(0.0f, stageH + gap, width(),
                                     std::max(context_.px(surface.minHeight), height() - stageH - gap));
        }
    }

    ContextT& context_;
    std::unique_ptr<visage::Frame> stage_;
    std::vector<Surface> surfaces_;
    ViewT view_{};
};

} // namespace hba::ui
