// SPDX-License-Identifier: GPL-3.0-or-later
// Shared real-time MIDI expression parser: RPN 00 00 (14-bit pitch bend range),
// symmetric pitch-wheel normalization (+8191 / -8192), CC1, CC64, CC74, CC121,
// Channel Pressure, Poly Aftertouch, and All Notes/Sound Off.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>

namespace hba::host {

class MidiExpressionParser {
  public:
    // MPE's default bend range on its member channels.
    static constexpr float kMpeMemberBendRangeSt = 48.0f;

    explicit MidiExpressionParser(float defaultBendRangeSt = 2.0f) noexcept
        : pitchBendRangeSt_(std::clamp(defaultBendRangeSt, 1.0f, 48.0f)) {}

    float pitchBendRangeSt() const noexcept { return pitchBendRangeSt_; }
    void setPitchBendRange(float semitones) noexcept { pitchBendRangeSt_ = std::clamp(semitones, 1.0f, 48.0f); }

    // MPE (MIDI Polyphonic Expression), its lower zone: channel 1 is the master channel and 2..16 are member channels,
    // a note to each. While it is on, a member channel bends at the member range: kMpeMemberBendRangeSt until RPN 0
    // arrives on any member channel, which sets it for all of them (as MPE has it). The master channel, and every
    // channel while it is off, bends at the range above, which RPN 0 on any of them sets.
    void setMpe(bool on) noexcept { mpe_ = on; }
    bool mpe() const noexcept { return mpe_; }
    bool isMemberChannel(int channel) const noexcept { return mpe_ && channel >= 2 && channel <= 16; }
    float memberBendRangeSt() const noexcept { return memberBendRangeSt_; }

    void reset(float defaultBendRangeSt = 2.0f) noexcept {
        rpnDetector_.reset();
        pitchBendRangeSt_ = std::clamp(defaultBendRangeSt, 1.0f, 48.0f);
        memberBendRangeSt_ = kMpeMemberBendRangeSt;
    }

    static float normalisePitchWheel(int raw14Bit) noexcept;

    // Dispatches a 1..3-byte MIDI message to `sink` (zero heap allocation).
    // `Sink` implements:
    //   onNoteOn(int note, float velocity)
    //   onNoteOff(int note) or onNoteOff(int note, float releaseVelocity)
    //   onPitchBend(float semitones)        (at the member range on an MPE member channel)
    //   onPitchBendRange(float semitones)   (the member range, from an MPE member channel)
    //   onModWheel(float norm01)
    //   onSustain(bool down)
    //   onTimbre(float norm01)
    //   onChannelPressure(float norm01)
    //   onPolyAftertouch(int note, float norm01)
    //   onResetControllers()
    //   onAllNotesOff()
    template <typename Sink> void process(const juce::MidiMessage& message, Sink&& sink) noexcept {
        if (message.isNoteOn()) {
            sink.onNoteOn(message.getNoteNumber(), message.getFloatVelocity());
        } else if (message.isNoteOff()) {
            if constexpr (requires { sink.onNoteOff(0, 0.0f); })
                sink.onNoteOff(message.getNoteNumber(), message.getFloatVelocity());
            else
                sink.onNoteOff(message.getNoteNumber());
        } else if (message.isPitchWheel()) {
            const float range = isMemberChannel(message.getChannel()) ? memberBendRangeSt_ : pitchBendRangeSt_;
            sink.onPitchBend(range * normalisePitchWheel(message.getPitchWheelValue()));
        } else if (message.isController()) {
            const int ch = message.getChannel();
            const int cc = message.getControllerNumber();
            const int val = message.getControllerValue();
            if (ch >= 1 && ch <= 16) {
                if (const auto rpn = rpnDetector_.tryParse(ch, cc, val)) {
                    if (!rpn->isNRPN && rpn->parameterNumber == 0) {
                        const float semitones = rpn->is14BitValue ? static_cast<float>(rpn->value >> 7) +
                                                                        static_cast<float>(rpn->value & 0x7f) / 100.0f
                                                                  : static_cast<float>(rpn->value);
                        float& range = isMemberChannel(ch) ? memberBendRangeSt_ : pitchBendRangeSt_;
                        range = std::clamp(semitones, 1.0f, 48.0f);
                        sink.onPitchBendRange(range);
                    }
                }
            }
            if (cc == 1) {
                sink.onModWheel(static_cast<float>(val) / 127.0f);
            } else if (cc == 64) {
                sink.onSustain(val >= 64);
            } else if (cc == 74) {
                sink.onTimbre(val == 64 ? 0.5f : static_cast<float>(val) / 127.0f);
            } else if (cc == 121) {
                sink.onResetControllers();
            } else if (message.isAllNotesOff() || message.isAllSoundOff()) {
                sink.onAllNotesOff();
            }
        } else if (message.isChannelPressure()) {
            sink.onChannelPressure(static_cast<float>(message.getChannelPressureValue()) / 127.0f);
        } else if (message.isAftertouch()) {
            sink.onPolyAftertouch(message.getNoteNumber(), static_cast<float>(message.getAfterTouchValue()) / 127.0f);
        }
    }

  private:
    juce::MidiRPNDetector rpnDetector_;
    float pitchBendRangeSt_ = 2.0f;
    float memberBendRangeSt_ = kMpeMemberBendRangeSt;
    bool mpe_ = false;
};

} // namespace hba::host
