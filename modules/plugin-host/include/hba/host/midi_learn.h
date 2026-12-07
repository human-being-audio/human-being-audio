// SPDX-License-Identifier: GPL-3.0-or-later
// An instance's MIDI learn (hba/core/midi_learn.h) on its JUCE processor. The audio thread reads the block's
// controllers before it reads the parameters and moves each learned one there, so a render plays the same moves
// whenever it runs: the value is snapped to the parameter's own steps, and when that changes it, set with
// setValueNotifyingHost, so the engine reads it in this very block, the editor follows, and the host is told the new
// value. No gesture is sent, and off the message thread JUCE's VST3 wrapper only reports the value as an output
// parameter change at the end of the block and AU sends a bare value-change event, so whether a host records the move
// as automation is not measured. Only the latest value of each parameter in a block is sent.
//
// The session keeps the table as a property of the saved state tree; presets, undo and A/B never touch it, and a
// session saved without one loads with no controllers learned. A parameter the host does not automate is never
// learned (its listeners may post messages), nor one the product refuses.
#pragma once

#include <hba/core/midi_learn.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace hba::host {

inline const juce::Identifier kMidiLearnProperty{"midiLearn"};

class MidiLearn {
  public:
    // After the processor's parameters exist. `own`: the controllers the product plays itself, each with why;
    // `refused`: parameters no controller may move, each with why.
    MidiLearn(juce::AudioProcessor& processor, std::vector<hba::core::MidiLearn::Reserved> own,
              std::vector<hba::core::MidiLearn::Refused> refused = {})
        : parameters_(processor.getParameters()),
          table_(keysOf(parameters_), std::move(own), refusalsOf(parameters_, std::move(refused))),
          ranged_(rangedOf(parameters_)), pending_(static_cast<std::size_t>(parameters_.size()), 0.0f) {}

    hba::core::MidiLearn& table() { return table_; }
    const hba::core::MidiLearn& table() const { return table_; }

    // Audio thread, before the block's parameters are read, and before any early return.
    void process(const juce::MidiBuffer& midi) noexcept {
        int touched = 0;
        for (const auto event : midi) {
            const auto* data = event.data;
            if (event.numBytes != 3 || (data[0] & 0xf0) != 0xb0)
                continue;
            int param = hba::core::MidiLearn::kNone;
            float value = 0.0f;
            if (!table_.onController(data[1] & 0x7f, data[2] & 0x7f, param, value) || param >= parameters_.size())
                continue;
            const auto at = static_cast<std::size_t>(param);
            bool seen = false;
            for (int i = 0; i < touched; ++i)
                seen = seen || touched_[static_cast<std::size_t>(i)] == param;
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
            if (value != parameter->getValue())
                parameter->setValueNotifyingHost(value);
        }
    }

    // Message thread (or the host's save thread): into the copy of the state tree being saved.
    void save(juce::ValueTree& tree) const {
        const auto text = table_.save();
        if (text.empty())
            tree.removeProperty(kMidiLearnProperty, nullptr);
        else
            tree.setProperty(kMidiLearnProperty, juce::String(text), nullptr);
    }
    // Message thread: from a session's state tree; one without the property learns nothing.
    void restore(const juce::ValueTree& tree) {
        table_.cancel();
        table_.load(tree.getProperty(kMidiLearnProperty).toString().toStdString());
    }

  private:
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

    juce::Array<juce::AudioProcessorParameter*> parameters_;
    hba::core::MidiLearn table_;
    std::vector<juce::RangedAudioParameter*> ranged_;
    std::vector<float> pending_;
    std::array<int, hba::core::MidiLearn::kControllers> touched_{};
};

// What a product's processor offers so the studio's shared tests and its editor reach its MIDI learn.
class MidiLearnHost {
  public:
    virtual ~MidiLearnHost() = default;
    virtual MidiLearn& midiLearn() = 0;
};

} // namespace hba::host
