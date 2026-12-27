// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The audio thread's half of the link to the Screen: what each block was, put on the wire (st/wire.h) with the wall
// clock it started at. Shared by Stage and Stage Sound.
#pragma once

#include "st/telemetry.h"
#include "st/wire.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <bitset>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace st {

class BlockSender {
  public:
    explicit BlockSender(Wire& wire) : wire_(wire) {}

    // Audio thread. The time, transport and sound of the block about to play; the knobs follow in `send`.
    void begin(const juce::AudioPlayHead* playHead, double sampleRate, const float* left, const float* right,
               int numSamples) noexcept {
        using namespace std::chrono;
        block_ = {};
        sampleRate_ = sampleRate;
        block_.micros = duration_cast<microseconds>(system_clock::now().time_since_epoch()).count();
        // Every transport field is optional in every plug-in format.
        if (playHead != nullptr) {
            if (const auto position = playHead->getPosition()) {
                if (const auto signature = position->getTimeSignature()) {
                    block_.sigNumerator = static_cast<std::uint8_t>(juce::jlimit(1, 64, signature->numerator));
                    block_.sigDenominator = static_cast<std::uint8_t>(juce::jlimit(1, 64, signature->denominator));
                }
            }
        }
        if (left == nullptr || right == nullptr || numSamples <= 0)
            return;
        double sum = 0.0;
        for (int i = 0; i < numSamples; ++i) {
            const double l = std::isfinite(left[i]) ? static_cast<double>(left[i]) : 0.0;
            const double r = std::isfinite(right[i]) ? static_cast<double>(right[i]) : 0.0;
            sum += l * l + r * r;
        }
        block_.level = static_cast<float>(std::sqrt(sum / (2.0 * numSamples)));
        // The sound goes with the block that carried it, so a take lines samples up with notes exactly: the count
        // moves only when the ring took the block.
        block_.frame = static_cast<std::int64_t>(framesSent_);
        if (wire_.samples.push(left, right, numSamples))
            framesSent_ += static_cast<std::uint64_t>(numSamples);
    }

    void setTransport(double bpm, double ppq, bool playing) noexcept {
        block_.bpm = bpm;
        block_.ppq = ppq;
        block_.playing = playing;
    }

    // One note message at `offset` samples into the block. Bypassed blocks send these too: a note let go meanwhile
    // must not hold its scene when the bypass ends.
    void note(const juce::MidiMessage& message, int offset) noexcept {
        Event event = block_;
        if (message.isAllNotesOff() || message.isAllSoundOff())
            event.type = Event::Type::allNotesOff;
        else if (message.isNoteOnOrOff())
            event.type = message.isNoteOn() ? Event::Type::noteOn : Event::Type::noteOff;
        else
            return;
        event.note = static_cast<std::uint8_t>(juce::jmax(0, message.getNoteNumber()));
        event.channel = static_cast<std::uint8_t>(message.getChannel());
        event.velocity = message.getFloatVelocity();
        const double seconds = static_cast<double>(offset) / sampleRate_;
        event.ppq += block_.playing ? seconds * block_.bpm / 60.0 : 0.0;
        event.micros += static_cast<std::int64_t>(seconds * 1.0e6);
        post(event);
    }

    // While no block plays: a host's reset or a new start lets go of every note, at the Screen as in the engine.
    void allNotesOff() noexcept {
        Event event = block_;
        event.type = Event::Type::allNotesOff;
        post(event);
    }

    // The block itself, with the controls as played and any new frame of what was heard.
    void send(const TelemetrySnapshot& played) noexcept {
        for (int k = 0; k < kKnobCount; ++k)
            block_.knobs[static_cast<std::size_t>(k)] = played.played[static_cast<std::size_t>(knobParam(k))];
        block_.type = Event::Type::block;
        post(block_);
        if (played.heard.frame != heardFrame_) {
            heardFrame_ = played.heard.frame;
            wire_.heard.push(played.heard);
        }
    }

  private:
    // The Screen holds a note until it hears the note's end, so an end that a full ring had no room for is owed: it
    // goes out before anything else does, or a note played again since would be the one to end.
    void post(const Event& event) noexcept {
        if (settle() && wire_.events.push(event))
            return;
        if (event.type == Event::Type::noteOff)
            owed_[event.channel * kNotes + event.note] = true;
        else if (event.type == Event::Type::allNotesOff)
            owesAll_ = true;
    }
    bool settle() noexcept {
        Event end = block_;
        end.type = Event::Type::allNotesOff;
        if (owesAll_ && !wire_.events.push(end))
            return false;
        owesAll_ = false;
        if (owed_.none())
            return true;
        end.type = Event::Type::noteOff;
        for (std::size_t i = 0; i < owed_.size(); ++i) {
            end.note = static_cast<std::uint8_t>(i % kNotes);
            end.channel = static_cast<std::uint8_t>(i / kNotes);
            if (owed_[i] && !wire_.events.push(end))
                return false;
            owed_[i] = false;
        }
        return true;
    }

    static constexpr std::size_t kNotes = 128;
    static constexpr std::size_t kChannels = 17; // MIDI's 1 to 16

    Wire& wire_;
    std::bitset<kChannels * kNotes> owed_;
    bool owesAll_ = false;
    Event block_{};
    double sampleRate_ = 48000.0;
    std::uint64_t framesSent_ = 0;
    std::uint32_t heardFrame_ = 0;
};

} // namespace st
