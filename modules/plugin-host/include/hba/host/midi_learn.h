// SPDX-License-Identifier: GPL-3.0-or-later
// An instance's MIDI learn (hba/core/midi_learn.h) on its JUCE processor. The audio thread reads the block's
// controllers before it reads the parameters and moves each learned one with setValueNotifyingHost: the call JUCE's
// own wrappers make for host automation on the audio thread (VST3 processParameterChanges, AU, the standalone), so
// the host records and shows the move, the editor follows the parameter, and the engine hears it through the same
// smoothing as automation in this very block. Only the latest value of each parameter in a block is sent.
//
// The session keeps the table as a property of the saved state tree; presets, undo and A/B never touch it, and a
// session saved without one loads with no controllers learned.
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
    // After the processor's parameters exist. `own`: the controllers the product plays itself, each with why.
    MidiLearn(juce::AudioProcessor& processor, std::vector<hba::core::MidiLearn::Reserved> own)
        : parameters_(processor.getParameters()), table_(keysOf(parameters_), std::move(own)),
          pending_(static_cast<std::size_t>(parameters_.size()), 0.0f) {}

    hba::core::MidiLearn& table() { return table_; }
    const hba::core::MidiLearn& table() const { return table_; }

    // Audio thread, before the block's parameters are read.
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
            parameters_[param]->setValueNotifyingHost(pending_[static_cast<std::size_t>(param)]);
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
            keys.push_back(hosted != nullptr && p->isAutomatable() ? hosted->getParameterID().toStdString()
                                                                   : std::string());
        }
        return keys;
    }

    juce::Array<juce::AudioProcessorParameter*> parameters_;
    hba::core::MidiLearn table_;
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
