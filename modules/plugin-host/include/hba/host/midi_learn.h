// SPDX-License-Identifier: GPL-3.0-or-later
// An instance's MIDI learn (hba/core/midi_learn.h) on its JUCE processor. The audio thread reads the block's
// controllers before it reads the parameters and moves each learned one there, so a render plays the same moves
// whenever it runs: the value is snapped to the parameter's own steps and stored with the parameter's own setValue,
// which tells no one. The engine reads it in this very block because the studio's readers read each parameter's own
// value (hba/host/parameters.h ParameterReadout), not the copy APVTS keeps from its listeners.
//
// The host is told on the message thread: a timer sends, for each parameter a controller moved since its last call,
// a gesture's begin, the current value without writing it back, and its end, once per burst. Telling it from the audio
// thread would run the wrappers' own listeners there (JUCE's AU wrapper writes the one AudioUnitEvent its
// message-thread gestures also write), which host automation avoids only through a flag private to each wrapper.
//
// Until then APVTS's copy is the value from before the move, so a session saved meanwhile is given the value that
// plays, and one loaded meanwhile sets its own (APVTS would leave a parameter whose saved value equals its copy where
// the controller put it).
//
// The session keeps the table as a property of the saved state tree; the product's own presets, undo and A/B never
// touch it, and a session saved without one loads with no controllers learned. A parameter the host does not automate
// is never learned (its listeners may post messages), nor one the product refuses.
#pragma once
#include <hba/host/depth_automation.h>

#include <hba/core/midi_learn.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hba::host {

inline const juce::Identifier kMidiLearnProperty{"midiLearn"};
inline const juce::Identifier kWheelModeProperty{"wheelMode"};
// What APVTS names a parameter's child of its state tree and the value kept there.
inline const juce::Identifier kStateParamId{"id"};
inline const juce::Identifier kStateParamValue{"value"};

class MidiLearn : private juce::Timer {
  public:
    DepthAutomation depths;

    // On the message thread, after the processor's parameters exist. `own`: the controllers the product plays
    // itself, each with why; `refused`: parameters no controller may move, each with why.
    MidiLearn(juce::AudioProcessor& processor, std::vector<hba::core::MidiLearn::Reserved> own,
              std::vector<hba::core::MidiLearn::Refused> refused = {})
        : depths(processor), parameters_(processor.getParameters()),
          table_(keysOf(parameters_), std::move(own), refusalsOf(parameters_, std::move(refused))),
          ranged_(rangedOf(parameters_)), steps_(stepsOf(parameters_)), whole_(wholeOf(ranged_)),
          pending_(static_cast<std::size_t>(parameters_.size()), 0.0f),
          moves_(std::make_unique<std::atomic<Move>[]>(static_cast<std::size_t>(parameters_.size()))) {
        startTimerHz(30);
    }
    ~MidiLearn() override { stopTimer(); }

    hba::core::MidiLearn& table() { return table_; }
    const hba::core::MidiLearn& table() const { return table_; }

    using WheelMode = hba::core::MidiLearn::WheelMode;

    // A block plays one CC1 target. Only the engine's local copy of Macro 1 changes. The host's parameter,
    // its automation and the preset stay at the base, to which a wheel at rest returns exactly.
    class Wheel {
      public:
        Wheel(hba::core::MidiLearn& table, float& macro, bool routed, float held, bool mpe) noexcept
            : table_(table), macro_(macro), base_(macro), mode_(table.wheelMode()), mpe_(mpe), fallback_(!routed) {
            if (mode_ == WheelMode::automatic)
                mode_ = routed ? WheelMode::patch : WheelMode::macro;
            play(held);
        }
        // Set the engine's Wheel source at the start of each block, even if the patch or target changed
        // with the wheel still held. During the block a patch's own MIDI handler still plays its CC1.
        float patch() const noexcept { return patch_; }

        // At the event's own offset. Pass Reset All Controllers through for the other controllers too.
        bool consume(const juce::MidiMessage& message) noexcept {
            if (!message.isController())
                return false;
            const bool wheel = message.isControllerOfType(1);
            if (mpe_ && message.getChannel() != 1)
                return wheel;
            if (wheel)
                play(static_cast<float>(message.getControllerValue()) / 127.0f);
            else if (message.isControllerOfType(121))
                play(0.0f);
            return wheel && mode_ != WheelMode::patch;
        }

      private:
        void play(float amount) noexcept {
            patch_ = mode_ == WheelMode::patch ? amount : 0.0f;
            const float travel = mode_ == WheelMode::macro ? amount : 0.0f;
            macro_ = base_ + (1.0f - base_) * travel;
            table_.showMacroWheel(travel, fallback_);
            table_.showPatchWheel(patch_);
        }
        hba::core::MidiLearn& table_;
        float& macro_;
        const float base_;
        WheelMode mode_;
        bool mpe_, fallback_;
        float patch_ = 0.0f;
    };

    // Engines which read all controllers once per block take the last position. Those which render
    // between MIDI messages start at the preceding block's position and call consume at each offset.
    enum class WheelTiming { event, block };
    template <typename Routes, typename Source>
    Wheel wheel(float& macro, const Routes& routes, Source source, WheelTiming timing = WheelTiming::event) noexcept {
        const float position = timing == WheelTiming::block ? heldWheel_ : startWheel_;
        for (const auto& route : routes) {
            if constexpr (requires { route.via; }) {
                if (route.source == source || (static_cast<int>(route.source) != 0 && route.via == source))
                    return {table_, macro, true, position, mpe_};
            } else if (route.source == source) {
                return {table_, macro, true, position, mpe_};
            }
        }
        return {table_, macro, false, position, mpe_};
    }

    void resetWheel() noexcept {
        resetWheel_.store(true, std::memory_order_relaxed);
        table_.showMacroWheel(0.0f, false);
        table_.showPatchWheel(0.0f);
    }

    // Message thread: an export plays the wheel where the player has it, on Macro 1 or, as returned, for the patch's
    // Wheel routes.
    float exportWheel(float& macro) const noexcept {
        macro += (1.0f - macro) * table_.macroWheel();
        return table_.patchWheel();
    }

    // Audio thread, before the block's parameters are read, and before any early return. Track the held
    // position even on bypass or a zero-frame block, keeping the starting position for sample-timed playback.
    void process(const juce::MidiBuffer& midi, bool mpe = false) noexcept {
        mpe_ = mpe;
        if (resetWheel_.exchange(false, std::memory_order_relaxed))
            heldWheel_ = 0.0f;
        startWheel_ = heldWheel_;
        int touched = 0;
        for (const auto event : midi) {
            const auto* data = event.data;
            if (event.numBytes != 3 || (data[0] & 0xf0) != 0xb0)
                continue;
            if (!mpe_ || (data[0] & 0x0f) == 0) {
                if (data[1] == 1)
                    heldWheel_ = static_cast<float>(data[2] & 0x7f) / 127.0f;
                else if (data[1] == 121)
                    heldWheel_ = 0.0f;
            }
            const auto move = table_.onController(data[1] & 0x7f, data[2] & 0x7f);
            const int param = move.param;
            if (param < 0 || param >= parameters_.size())
                continue;
            const auto at = static_cast<std::size_t>(param);
            bool seen = false;
            for (int i = 0; i < touched; ++i)
                seen = seen || touched_[static_cast<std::size_t>(i)] == param;
            const auto* parameter = parameters_[param];
            const float current = seen ? pending_[at] : parameter->getValue();
            float value = 0.0f;
            if (!resolve(move, at, current, value))
                continue;
            if (!seen && touched < static_cast<int>(touched_.size()))
                touched_[static_cast<std::size_t>(touched++)] = param;
            pending_[at] = value;
        }
        for (int i = 0; i < touched; ++i) {
            const int param = touched_[static_cast<std::size_t>(i)];
            const auto at = static_cast<std::size_t>(param);
            auto* parameter = parameters_[param];
            const float value = ranged_[at] != nullptr
                                    ? ranged_[at]->convertTo0to1(ranged_[at]->convertFrom0to1(pending_[at]))
                                    : pending_[at];
            if (value != parameter->getValue()) {
                parameter->setValue(value);
                moves_[at].store(Move::pending, std::memory_order_release);
                anyUntold_.store(true, std::memory_order_release);
            }
        }
    }

    // Message thread (the timer calls it): tells the host of each parameter a controller moved since the last call,
    // as a gesture of one change at its value now.
    void tellHost() {
        if (!anyUntold_.exchange(false, std::memory_order_acq_rel))
            return;
        for (int i = 0; i < parameters_.size(); ++i) {
            auto& move = moves_[static_cast<std::size_t>(i)];
            auto expected = Move::pending;
            if (!move.compare_exchange_strong(expected, Move::claimed, std::memory_order_acq_rel))
                continue;
            auto* parameter = parameters_[i];
            parameter->beginChangeGesture();
            // Notify listeners without writing back through setValue(), which would clobber a newer CC value
            // written concurrently on the audio thread.
            if (move.load(std::memory_order_acquire) != Move::untouched)
                parameter->sendValueChangedMessageToListeners(parameter->getValue());
            parameter->endChangeGesture();
        }
    }

    // Message thread (or the host's save thread): into the copy of the state tree being saved.
    void save(juce::ValueTree& tree) const {
        depths.save(tree);
        if (const auto mode = table_.wheelMode(); mode != WheelMode::automatic)
            tree.setProperty(kWheelModeProperty, static_cast<int>(mode), nullptr);
        else
            tree.removeProperty(kWheelModeProperty, nullptr);
        const auto text = table_.save();
        if (text.empty())
            tree.removeProperty(kMidiLearnProperty, nullptr);
        else
            tree.setProperty(kMidiLearnProperty, juce::String(text), nullptr);
        for (int i = 0; i < parameters_.size(); ++i) {
            const auto at = static_cast<std::size_t>(i);
            if (ranged_[at] == nullptr || moves_[at].load(std::memory_order_acquire) == Move::untouched)
                continue;
            auto saved = tree.getChildWithProperty(kStateParamId, ranged_[at]->getParameterID());
            if (saved.isValid())
                saved.setProperty(kStateParamValue, ranged_[at]->convertFrom0to1(ranged_[at]->getValue()), nullptr);
        }
    }
    // Message thread, before or after the session's parameters are loaded: from a session's state tree; one without
    // the property learns nothing.
    void restore(const juce::ValueTree& tree) {
        depths.restore(tree);
        table_.cancel();
        const int mode = tree.getProperty(kWheelModeProperty, 0);
        table_.setWheelMode(mode >= 0 && mode <= static_cast<int>(WheelMode::off) ? static_cast<WheelMode>(mode)
                                                                                  : WheelMode::automatic);
        resetWheel();
        table_.load(tree.getProperty(kMidiLearnProperty).toString().toStdString());
        for (int i = 0; i < parameters_.size(); ++i) {
            const auto at = static_cast<std::size_t>(i);
            if (moves_[at].exchange(Move::untouched, std::memory_order_acq_rel) == Move::untouched)
                continue;
            auto* parameter = parameters_[i];
            const auto saved = ranged_[at] != nullptr
                                   ? tree.getChildWithProperty(kStateParamId, ranged_[at]->getParameterID())
                                   : juce::ValueTree();
            if (saved.hasProperty(kStateParamValue))
                parameter->setValue(ranged_[at]->convertTo0to1(saved[kStateParamValue]));
        }
    }

  private:
    void timerCallback() override { tellHost(); }

    static std::vector<std::string> keysOf(const juce::Array<juce::AudioProcessorParameter*>& parameters) {
        std::vector<std::string> keys;
        keys.reserve(static_cast<std::size_t>(parameters.size()));
        for (auto* p : parameters) {
            const auto* hosted = dynamic_cast<const juce::HostedAudioProcessorParameter*>(p);
            keys.push_back(hosted != nullptr ? hosted->getParameterID().toStdString() : std::string());
        }
        return keys;
    }
    static std::vector<hba::core::MidiLearn::Refused>
    refusalsOf(const juce::Array<juce::AudioProcessorParameter*>& parameters,
               std::vector<hba::core::MidiLearn::Refused> refused) {
        for (auto* p : parameters)
            if (const auto* hosted = dynamic_cast<const juce::HostedAudioProcessorParameter*>(p);
                hosted != nullptr && !p->isAutomatable())
                refused.push_back({hosted->getParameterID().toStdString(), hba::core::kNotAutomated});
        return refused;
    }
    static std::vector<juce::RangedAudioParameter*>
    rangedOf(const juce::Array<juce::AudioProcessorParameter*>& parameters) {
        std::vector<juce::RangedAudioParameter*> ranged;
        ranged.reserve(static_cast<std::size_t>(parameters.size()));
        for (auto* p : parameters)
            ranged.push_back(dynamic_cast<juce::RangedAudioParameter*>(p));
        return ranged;
    }

    // Audio thread. Where `move` puts the parameter `at`, now at `current`; false when it stays. On a skewed range of
    // whole numbers (partials, 1 to 256) several controller steps share one number at the low end: an encoder still
    // moves by at least one, and a fader has met the parameter once it has stood on its number.
    bool resolve(const hba::core::MidiLearn::Move& move, std::size_t at, float current, float& value) const noexcept {
        using Mode = hba::core::MidiLearn::Mode;
        const bool moved = move.resolve(current, steps_[at], value);
        if (!whole_[at] || move.mode == Mode::absolute)
            return moved;
        const auto& parameter = *ranged_[at];
        const auto numberAt = [&](float normalised) { return std::round(parameter.convertFrom0to1(normalised)); };
        const float now = numberAt(current);
        if (move.mode == Mode::pickup)
            return moved || numberAt(value) == now ||
                   (move.previous >= 0 && numberAt(static_cast<float>(move.previous) / 127.0f) == now);
        if (moved && numberAt(value) == now) {
            const auto& range = parameter.getNormalisableRange();
            value =
                parameter.convertTo0to1(std::clamp(now + (move.detents() < 0 ? -1.0f : 1.0f), range.start, range.end));
        }
        return moved;
    }

    // The values a controller steps each parameter through: a choice's or a toggle's own; for one of whole numbers
    // (voices, octaves, semitones), which JUCE counts as continuous, each number; 128 for the rest.
    static std::vector<int> stepsOf(const juce::Array<juce::AudioProcessorParameter*>& parameters) {
        std::vector<int> steps;
        steps.reserve(static_cast<std::size_t>(parameters.size()));
        for (const auto* p : parameters) {
            const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(p);
            steps.push_back(p->isDiscrete()                              ? p->getNumSteps()
                            : ranged != nullptr && wholeNumbers(*ranged) ? std::min(numbersIn(*ranged), 128)
                                                                         : 128);
        }
        return steps;
    }
    static int numbersIn(const juce::RangedAudioParameter& parameter) {
        const auto& range = parameter.getNormalisableRange();
        return static_cast<int>(std::lround(range.end - range.start)) + 1;
    }
    static bool wholeNumbers(const juce::RangedAudioParameter& parameter) {
        if (parameter.isDiscrete() || numbersIn(parameter) < 2)
            return false;
        constexpr int kLooks = 97; // at places no step of a continuous range falls on every time
        for (int i = 0; i < kLooks; ++i) {
            const float value = parameter.convertFrom0to1((static_cast<float>(i) + 0.37f) / static_cast<float>(kLooks));
            if (value != std::round(value))
                return false;
        }
        return true;
    }
    static std::vector<std::uint8_t> wholeOf(const std::vector<juce::RangedAudioParameter*>& ranged) {
        std::vector<std::uint8_t> whole;
        whole.reserve(ranged.size());
        for (const auto* p : ranged)
            whole.push_back(p != nullptr && wholeNumbers(*p) ? 1 : 0);
        return whole;
    }

    juce::Array<juce::AudioProcessorParameter*> parameters_;
    hba::core::MidiLearn table_;
    std::atomic<bool> resetWheel_{false};
    float heldWheel_ = 0.0f, startWheel_ = 0.0f;
    bool mpe_ = false;
    std::vector<juce::RangedAudioParameter*> ranged_;
    std::vector<int> steps_;
    std::vector<std::uint8_t> whole_; // which hold whole numbers alone
    std::vector<float> pending_;
    std::array<int, hba::core::MidiLearn::kControllers> touched_{};
    // A host can copy APVTS before delivery, then ask for the session during or after it.
    // Both pending and claimed moves need the live value until the next restore.
    enum class Move : std::uint8_t { untouched, pending, claimed };
    static_assert(std::atomic<Move>::is_always_lock_free);
    std::unique_ptr<std::atomic<Move>[]> moves_;
    std::atomic<bool> anyUntold_{false};
};

// What a product's processor offers so the studio's shared tests and its editor reach its MIDI learn.
class MidiLearnHost {
  public:
    virtual ~MidiLearnHost() = default;
    virtual MidiLearn& midiLearn() = 0;
};

} // namespace hba::host
