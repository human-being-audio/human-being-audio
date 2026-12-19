// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "tg/engine.h"

#include <hba/dsp/adsr.h>

#include <algorithm>
#include <cmath>

namespace tg {

namespace {
constexpr bool valid(int channel) noexcept { return channel >= 2 && channel <= 16; }
} // namespace

void Engine::memberOn(int channel, int note, float velocity) noexcept HBA_NONBLOCKING {
    if (!valid(channel) || note < 0 || note > 127)
        return;
    const double strength = std::clamp(static_cast<double>(velocity), 0.05, 1.0);
    if (!fingers_.playing()) {
        fingers_.engaged = true;
        voiceRampPrimed_ = false;
        fingers_.anchor = note;
        fingers_.strength = strength;
        openGate();
        silentTailSamples_ = 0;
    }
    // Keep each finger on its own path. Reclaim quiet tails first, then pedalled notes,
    // then the oldest held key. A recycled channel cannot steal its previous note's pedal tail.
    Finger* slot = nullptr;
    for (auto& f : fingers_.lanes) {
        if (f.down && f.channel == channel && f.note == note) {
            slot = &f;
            break;
        }
        if (!slot || (f.channel == 0 && (slot->channel != 0 || f.level < slot->level)) ||
            (slot->channel != 0 && ((!f.down && slot->down) || (f.down == slot->down && f.strike < slot->strike))))
            slot = &f;
    }
    slot->strike = ++fingers_.serial;
    slot->down = true;
    slot->note = note;
    slot->velocity = strength;
    slot->releaseRate = 1;
    slot->channel = channel;
    slot->held = fingers_.channels[static_cast<std::size_t>(channel)];
    slot->world = -1;
    if (slot->level < kSilentEnvelope) {
        slot->pitch.reset();
        slot->pressure = slot->held.pressure;
        slot->slide = slot->held.slide;
    }
    mpeThrottleCounter_ = 0;
}

void Engine::memberOff(int channel, int note, float releaseVelocity) noexcept HBA_NONBLOCKING {
    if (!valid(channel))
        return;
    for (std::size_t i = 0; i < fingers_.lanes.size(); ++i) {
        auto& f = fingers_.lanes[i];
        if (f.channel != channel || !f.down || f.note != note)
            continue;
        f.down = false;
        f.releaseRate = hba::dsp::liftRate(releaseVelocity);
        auto& out = mpeVoices_[i];
        if (out.active && out.strike == f.strike)
            out.lift = static_cast<std::uint8_t>(std::lround(std::clamp(releaseVelocity, 0.0f, 1.0f) * 127.0f));
    }
    releasePedalled();
}

void Engine::releasePedalled() noexcept HBA_NONBLOCKING {
    if (sustainDown_)
        return;
    for (auto& f : fingers_.lanes)
        if (f.channel != 0 && !f.down && !fingers_.channels[static_cast<std::size_t>(f.channel)].pedal) {
            f.channel = 0;
            mpeThrottleCounter_ = 0;
        }
}

void Engine::memberBend(int channel, float semitones) noexcept HBA_NONBLOCKING {
    if (!valid(channel))
        return;
    auto& m = fingers_.channels[static_cast<std::size_t>(channel)];
    m.bend = std::clamp(semitones, -48.0f, 48.0f);
    for (auto& f : fingers_.lanes)
        if (f.channel == channel && f.down)
            f.held.bend = m.bend;
}

void Engine::memberPressure(int channel, float amount, int note) noexcept HBA_NONBLOCKING {
    if (!valid(channel))
        return;
    const float pressure = std::clamp(amount, 0.0f, 1.0f);
    if (note < 0)
        fingers_.channels[static_cast<std::size_t>(channel)].pressure = pressure;
    for (auto& f : fingers_.lanes)
        if (f.channel == channel && f.down && (note < 0 || f.note == note))
            f.held.pressure = pressure;
}

void Engine::memberSlide(int channel, float amount) noexcept HBA_NONBLOCKING {
    if (!valid(channel))
        return;
    auto& m = fingers_.channels[static_cast<std::size_t>(channel)];
    m.slide = std::clamp(amount, -1.0f, 1.0f);
    for (auto& f : fingers_.lanes)
        if (f.channel == channel && f.down)
            f.held.slide = m.slide;
}

void Engine::memberSustain(int channel, bool down) noexcept HBA_NONBLOCKING {
    if (!valid(channel))
        return;
    fingers_.channels[static_cast<std::size_t>(channel)].pedal = down;
    releasePedalled();
}

void Engine::memberReset(int channel) noexcept HBA_NONBLOCKING {
    if (!valid(channel))
        return;
    fingers_.channels[static_cast<std::size_t>(channel)] = {};
    for (auto& f : fingers_.lanes)
        if (f.channel == channel)
            f.held = {};
    releasePedalled();
}

void Engine::memberAllOff(int channel) noexcept HBA_NONBLOCKING {
    if (!valid(channel))
        return;
    for (auto& f : fingers_.lanes)
        if (f.channel == channel)
            f.channel = 0;
    memberReset(channel);
    mpeThrottleCounter_ = 0;
}
} // namespace tg
