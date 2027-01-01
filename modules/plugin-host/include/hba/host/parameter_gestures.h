// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/core/history.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

namespace hba::host {

// A plug-in model's host parameters, with gestures and undo. Each parameter moved is one host gesture, from the first
// control that presses it to the last that lets go: two fingers on a touch screen can hold two controls of one
// parameter, JUCE asserts on a second begin, and an end while the other still moves it closes the host's gesture
// early. A whole edit (a drag, two axes moved together, a burst of nudges, a matrix edit and the depths dragged inside
// it) is one undo step: its outermost part records the sound from before it, and a step that ends where it began
// goes. A control the history leaves out (a pad held to play) opens no edit, so another moved meanwhile keeps its step.
// One that moves on after the hand has let go of it (glide()) keeps its gesture only until the next edit begins.
// Undo, Redo and A/B move only the parameters the history records, and tell the host only of those that move. Pressed
// while an edit is open (keys during a drag, a second finger), they take the step it recorded, and what the hand moves
// from there is a step of its own.
//
// The product's namespace names spec(id) and clampValue(spec, real), as its parameter table does; set() finds them by
// argument-dependent lookup.
template <class Model, class Id, class Snapshot, std::size_t Count> class ParameterGestureModel : public Model {
  public:
    ~ParameterGestureModel() override {
        // The host can close the editor without a final pointer release.
        for (std::size_t i = 0; i < Count; ++i)
            if (held_[i] > 0)
                params_[i]->endChangeGesture();
    }

    void begin(Id id) override {
        endGlides(id);
        if (opens(id))
            history_.push(captureSnapshot());
        beginJoined(id);
    }

    void beginNudge(Id id) override {
        endGlides(id);
        if (opens(id))
            history_.pushCoalesced(captureSnapshot(), core::parameterTag(id), juce::Time::currentTimeMillis());
        beginJoined(id);
    }

    void beginJoined(Id id) override {
        if (inHistory_(id))
            ++depth_;
        if (auto* p = hostParameter(id); p != nullptr && movesHost(id) && held_[static_cast<std::size_t>(id)]++ == 0)
            p->beginChangeGesture();
    }

    void set(Id id, float real) override {
        if (auto* p = hostParameter(id); p != nullptr && movesHost(id))
            p->setValueNotifyingHost(p->convertTo0to1(clampValue(spec(id), real)));
    }

    void end(Id id) override {
        auto& held = held_[static_cast<std::size_t>(id)];
        gliding_[static_cast<std::size_t>(id)] = false;
        if (auto* p = hostParameter(id); p != nullptr && held > 0 && --held == 0)
            p->endChangeGesture();
        if (inHistory_(id))
            close();
    }

    void glide(int id) override { gliding_[static_cast<std::size_t>(id)] = true; }
    bool gliding(int id) const override { return gliding_[static_cast<std::size_t>(id)]; }

  protected:
    ParameterGestureModel(core::History<Snapshot>& history, bool (*inHistory)(Id))
        : history_(history), inHistory_(inHistory) {}

    // Whether a control edits its host parameter now. While the model shows a sound of its own instead (a print open in
    // Subprint), its edits are undo steps that no host hears, and the model keeps their values.
    virtual bool movesHost(Id /*id*/) const { return true; }

    virtual void recordUndoBoundary() {
        if (!applyingSnapshot_)
            history_.push(captureSnapshot());
    }

    // An edit that is no parameter's (the matrix, a curve, a pattern) opens and closes its step as a gesture does, so a
    // parameter moved inside it joins its step.
    void beginEdit() {
        endGlides();
        if (depth_++ == 0 && !applyingSnapshot_) {
            recordUndoBoundary();
            pushed_ = true;
        }
    }

    // The second press of a double-click continues the first step until a different sound interrupts it.
    void beginJoinedEdit() {
        endGlides();
        if (depth_++ == 0 && !applyingSnapshot_)
            pushed_ = true;
    }

    void endEdit() { close(); }

    // The one edit of a kind (the matrix's, a curve's) is open or it is not, however many presses ask: a press whose
    // release was lost ends with the next, and a release too many closes no other control's step.
    void openEdit(bool& open) {
        if (!std::exchange(open, true))
            beginEdit();
    }
    void closeEdit(bool& open) {
        if (std::exchange(open, false))
            endEdit();
    }

    // Whether an edit the history records is open.
    bool editing() const noexcept { return depth_ > 0; }

    template <class Load> void changePreset(Load load) {
        moveThroughHistory([&] {
            recordUndoBoundary();
            load();
            dropIfUnchanged();
        });
    }

    // Undo, Redo, preset selection and A/B: `move` takes the history to another sound and restores it.
    template <class Move> void moveThroughHistory(Move move) {
        endGlides();
        closeStep(); // a press that has moved nothing yet is no step for Undo to take
        move();
        if (editing())
            history_.resume(captureSnapshot());
    }

    // The real values of the parameters the history records; the rest of `values` stays as it is.
    void captureParams(std::array<float, Count>& values) const {
        for (std::size_t i = 0; i < Count; ++i)
            if (const auto* p = params_[i]; p != nullptr && inHistory_(static_cast<Id>(i)))
                values[i] = p->convertFrom0to1(p->getValue());
    }

    // Moves the parameters the history records to `values`. A host hears one edit for each parameter that moves, not
    // one for every parameter, and each inside its own gesture: JUCE's setValueNotifyingHost asks for one so a host
    // handles the automation, and its VST3 wrapper's performEdit opens none.
    void restoreParams(const std::array<float, Count>& values) {
        for (std::size_t i = 0; i < Count; ++i) {
            auto* p = params_[i];
            if (p == nullptr || !inHistory_(static_cast<Id>(i)))
                continue;
            const float next = p->convertTo0to1(values[i]);
            if (std::abs(p->getValue() - next) <= 1.0e-6f)
                continue;
            const bool held = held_[i] > 0; // its own control has the host's gesture open
            if (!held)
                p->beginChangeGesture();
            p->setValueNotifyingHost(next);
            if (!held)
                p->endChangeGesture();
        }
    }

    void dropIfUnchanged() {
        if (!applyingSnapshot_)
            history_.dropIfUnchanged(captureSnapshot());
    }

    std::array<juce::RangedAudioParameter*, Count> params_{};
    bool applyingSnapshot_ = false;

  private:
    virtual Snapshot captureSnapshot() const = 0;

    // Only the outermost part of an edit records: the step an open edit recorded already holds the sound before it.
    bool opens(Id id) {
        if (applyingSnapshot_ || depth_ > 0 || !inHistory_(id))
            return false;
        pushed_ = true;
        return true;
    }

    // A control the hand has let go of (Model::glide) gives way to the next edit the history records.
    void endGlides() {
        for (std::size_t i = 0; i < Count; ++i)
            if (gliding_[i])
                end(static_cast<Id>(i));
    }
    void endGlides(Id next) {
        if (inHistory_(next))
            endGlides();
    }

    void close() {
        if (depth_ > 0)
            --depth_;
        if (depth_ == 0)
            closeStep();
    }

    void closeStep() {
        if (history_.resumed())
            history_.closeResumed(captureSnapshot());
        if (std::exchange(pushed_, false))
            dropIfUnchanged();
    }

    juce::RangedAudioParameter* hostParameter(Id id) const { return params_[static_cast<std::size_t>(id)]; }

    core::History<Snapshot>& history_;
    bool (*inHistory_)(Id);
    std::array<int, Count> held_{};
    std::array<bool, Count> gliding_{};
    int depth_ = 0; // open edits the history records
    bool pushed_ = false;
};

} // namespace hba::host
