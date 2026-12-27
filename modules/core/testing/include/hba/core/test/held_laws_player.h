// SPDX-License-Identifier: GPL-3.0-or-later
// What a product's player gives held_laws.h: its engine, played a step at a time. hba_held_laws_tests
// (cmake/StudioHelpers.cmake) builds the player twice, the second time with an engine that holds no law's answer
// (hba/dsp/last_value.h) and with `hba` and the product's namespace renamed, so nothing both builds share is in either.
#pragma once

#include <cstddef>
#include <memory>
#include <vector>

namespace held_laws {

struct Step {
    std::vector<float> params; // in the order of the product's table
    std::vector<int> on, off;
    float velocity = 0.9f;
    double rate = 48000.0;
    int quality = 2;
    double a4 = 440.0;
    double stretch = 1.0; // what the tuning's keys are multiplied by, where the product has one
    bool route = false;   // whether the product's one matrix route is set
    bool reset = false;
};

class Player {
  public:
    virtual ~Player() = default;
    virtual std::vector<float> play(const Step& step) = 0;
};

std::unique_ptr<Player> holding();
std::unique_ptr<Player> afresh();

// The step's notes through `engine`, and what `process(left, right, samples)` plays of them.
template <class Engine, class Process> std::vector<float> playNotes(Engine& engine, const Step& step, Process process) {
    constexpr int kBlock = 256;
    std::vector<float> left(kBlock * std::size_t{2}), right(left.size());
    for (const int note : step.off)
        engine.noteOff(note);
    for (const int note : step.on)
        engine.noteOn(note, step.velocity);
    for (std::size_t at = 0; at < left.size(); at += kBlock)
        process(left.data() + at, right.data() + at, kBlock);
    left.insert(left.end(), right.begin(), right.end());
    return left;
}

} // namespace held_laws

#ifdef HBA_HELD_LAWS_AFRESH
#define HBA_HELD_LAWS_PLAYER held_laws::afresh
#else
#define HBA_HELD_LAWS_PLAYER held_laws::holding
#endif
