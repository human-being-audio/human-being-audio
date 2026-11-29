// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "theme.h"

#include <hba/ui/controls.h>
#include <visage/ui.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace lc::ui {

class ActionButton final : public hba::ui::ActionButtonBase<Context> {
  public:
    using ActionButtonBase::ActionButtonBase;
    void draw(visage::Canvas& canvas) override;
};

class DiscreteParameter : public visage::Frame, public Live, public hba::ui::ParameterControl {
  public:
    DiscreteParameter(Context& context, std::string id, const std::string& label);
    ~DiscreteParameter() override;
    std::string_view parameterKey() const override { return id_; }
    std::string valueText() const override { return context_.model.formatValue(id_); }
    void setFromNormalised(float value) override;
    bool keyPress(const visage::KeyEvent& key) override;
    void focusChanged(bool, bool) override { redraw(); }

  protected:
    Context& context_;
    const std::string id_;
};

class TogglePill final : public DiscreteParameter {
  public:
    TogglePill(Context& context, std::string paramId, std::string label, unsigned accent = colour::accent);

    void setAccent(unsigned accent);
    void setDimmed(bool dimmed);
    void tick() override;
    void draw(visage::Canvas& canvas) override;
    void mouseEnter(const visage::MouseEvent&) override;
    void mouseExit(const visage::MouseEvent&) override;
    void mouseDown(const visage::MouseEvent& e) override;

  private:
    std::string label_;
    unsigned accent_;
    bool dimmed_ = false;
    bool hovered_ = false;
    bool drawnOn_ = false;
    bool initialised_ = false;
};

class ParamSlider final : public visage::Frame, public Live, public hba::ui::ParameterControl {
  public:
    ParamSlider(Context& context, std::string paramId, std::string label, unsigned accent = colour::accent,
                bool compact = false);
    ~ParamSlider() override;
    std::string_view parameterKey() const override { return id_; }
    std::string valueText() const override { return context_.model.formatValue(id_); }
    void setFromNormalised(float v) override;
    bool keyPress(const visage::KeyEvent& key) override;
    void focusChanged(bool, bool) override { redraw(); }

    void setAccent(unsigned accent);
    void setDimmed(bool dimmed);
    void tick() override;
    void draw(visage::Canvas& canvas) override;
    void mouseEnter(const visage::MouseEvent&) override;
    void mouseExit(const visage::MouseEvent&) override;
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseDrag(const visage::MouseEvent& e) override;
    void mouseUp(const visage::MouseEvent& e) override;
    bool mouseWheel(const visage::MouseEvent& e) override;

  private:
    void setFromX(float x);

    Context& context_;
    std::string id_;
    std::string label_;
    unsigned accent_;
    bool compact_ = false;
    bool dimmed_ = false;
    bool hovered_ = false;
    bool dragging_ = false;
    float dragAnchorVal_ = 0.0f;
    float dragAnchorX_ = 0.0f;
    float drawn_ = -1.0f;
};

// Moves `id` by `normalisedDelta` (at least one value step for a stepped control) as a
// discrete nudge, so a burst of wheel notches or arrow keys is one undo step.
void nudgeParameter(Context& context, std::string_view id, float normalisedDelta);

class RangeSlider final : public visage::Frame, public Live {
  public:
    RangeSlider(Context& context, std::string lowId, std::string highId, std::string label,
                unsigned accent = colour::accent);
    ~RangeSlider() override;

    void setDimmed(bool dimmed);
    void tick() override;
    void draw(visage::Canvas& canvas) override;
    void resized() override;
    void mouseEnter(const visage::MouseEvent&) override;
    void mouseExit(const visage::MouseEvent&) override;
    void mouseDown(const visage::MouseEvent& e) override;
    void mouseDrag(const visage::MouseEvent& e) override;
    void mouseUp(const visage::MouseEvent& e) override;

  private:
    enum class DragTarget { none, low, high, span };

    // One end of the range, laid over its thumb: a keyboard- and screen-reader-accessible
    // control for its own parameter. Pointer input passes through to the slider.
    class Thumb final : public visage::Frame, public hba::ui::ParameterControl {
      public:
        Thumb(RangeSlider& owner, std::string id, std::string name, bool low);
        std::string_view parameterKey() const override { return id_; }
        std::string valueText() const override;
        void setFromNormalised(float value) override;
        bool keyPress(const visage::KeyEvent& key) override;
        void focusChanged(bool, bool) override;
        void draw(visage::Canvas& canvas) override;

      private:
        RangeSlider& owner_;
        std::string id_;
        bool low_;
    };

    // Keeps the low end at or below the high end.
    float constrained(bool low, float normalised) const;
    void placeThumbs();

    Context& context_;
    std::string lowId_;
    std::string highId_;
    std::string label_;
    unsigned accent_;
    bool dimmed_ = false;
    bool hovered_ = false;
    DragTarget dragTarget_ = DragTarget::none;
    float anchorX_ = 0.0f;
    float anchorLow_ = 0.0f;
    float anchorHigh_ = 0.0f;
    float drawnLow_ = -1.0f;
    float drawnHigh_ = -1.0f;
    Thumb lowThumb_;
    Thumb highThumb_;
};

class ChoiceRow final : public DiscreteParameter {
  public:
    ChoiceRow(Context& context, std::string paramId, std::string label, unsigned accent = colour::accent);

    void setDimmed(bool dimmed);
    void tick() override;
    void draw(visage::Canvas& canvas) override;
    void mouseEnter(const visage::MouseEvent&) override;
    void mouseExit(const visage::MouseEvent&) override;
    void mouseDown(const visage::MouseEvent& e) override;
    bool mouseWheel(const visage::MouseEvent& e) override;

  private:
    void showMenu();

    std::string label_;
    unsigned accent_;
    bool dimmed_ = false;
    bool hovered_ = false;
    float drawn_ = -1.0f;
};

class SegmentedBar final : public visage::Frame {
  public:
    SegmentedBar(Context& context, std::vector<std::string> items, std::function<void(int)> onSelect,
                 unsigned accent = colour::accent);

    void setSelected(int index);
    int selected() const { return selected_; }
    void setAccent(unsigned accent);

    void draw(visage::Canvas& canvas) override;
    void mouseMove(const visage::MouseEvent& e) override;
    void mouseExit(const visage::MouseEvent&) override;
    void mouseDown(const visage::MouseEvent& e) override;

  private:
    int indexAt(float x) const;

    Context& context_;
    std::vector<std::string> items_;
    std::function<void(int)> onSelect_;
    unsigned accent_;
    int selected_ = 0;
    int hovered_ = -1;
};

// Parameter-bound segmented selector (e.g. Pad|Classic, Beat|Bar, Procedure, Reader Family).
class ParamSegmented final : public DiscreteParameter {
  public:
    ParamSegmented(Context& context, std::string paramId, const std::string& name, std::vector<std::string> labels,
                   unsigned accent = colour::accent);

    void setAccent(unsigned accent);
    void tick() override;
    void resized() override;

  private:
    int count_ = 1;
    int drawn_ = -1;
    SegmentedBar bar_;
};

} // namespace lc::ui
