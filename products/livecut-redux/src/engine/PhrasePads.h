// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "AudioHistory.h"
#include "PadKeys.h"
#include <lc/params.h>
#include <lc/slice_envelope.h>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>

namespace livecut::engine {
class Cutter;

// The pad clock runs on the render timeline, so Studio lookahead and host
// buffer boundaries cannot move a press to a different sixteenth.
class PhrasePads {
  public:
    using P = lc::ParamId;
    void prepare(double sr) noexcept HBA_NONBLOCKING;
    void finishBar() noexcept HBA_NONBLOCKING;
    void configure(const lc::Params& p) noexcept HBA_NONBLOCKING;
    void reset(std::int64_t frame) noexcept HBA_NONBLOCKING;
    void render(const Cutter& source, StereoFrame dry, std::int64_t frame, double beat, double step, double meter,
                const PadInput& key) noexcept HBA_NONBLOCKING;
    void joinOutput(float& left, float& right) noexcept HBA_NONBLOCKING;
    bool enabled() const noexcept HBA_NONBLOCKING { return on; }
    StereoFrame wet{};
    float mix = 0;
    int active = -1, queued = -1, cursor = -1, offset = 0, confidence = 0;
    std::array<int, 16> played{};
    std::array<int, 16> previous{};
    bool hasTake = false;

  private:
    struct Hit {
        std::int64_t at = -1;
        float peak = 0;
        int kind = 0;
    };
    void analyse(StereoFrame input, std::int64_t frame, double beat, double step) noexcept HBA_NONBLOCKING;
    void launch(int pad, float velocity, int index, std::int64_t frame) noexcept HBA_NONBLOCKING;
    void clock(int index, std::int64_t frame, bool bar, const PadInput& key) noexcept HBA_NONBLOCKING;
    void choose(int index, std::int64_t frame) noexcept HBA_NONBLOCKING;
    StereoFrame read(const Cutter&, double position) const noexcept HBA_NONBLOCKING;
    StereoFrame sound(const Cutter&, std::int64_t frame) noexcept HBA_NONBLOCKING;
    lc::Params settings = lc::Params::defaults();
    std::array<Hit, 32> hits{};
    std::array<double, 16> feel{};
    std::array<int, 4> offsets{};
    int observations = 0, hitCount = 0, hitWrite = 0;
    double sr = 48000, framesPerBeat = 24000, envelope = 0, bass = 0, energy = 0, lowEnergy = 0;
    int analyseLeft = 0, refractory = 0;
    std::int64_t first = 0, lastOnset = -1, start = 0, padStart = 0, anchor = 0, origin = 0, window = 1;
    int recordedFrames = 0, action = 0, phase = 0, length = 16, lastIndex = -1, lastKey = -1, manual = -1, autoPad = -1;
    int lastSub = -1, lastMove = -1, seam = 48;
    int attackFrames = 0, releaseFrames = 0, declickFrames = 0, crossLeft = 0, crossLength = 0;
    lc::SliceCurve curve = lc::SliceCurve::smooth;
    bool join = false, wasEditing = false, naturalAttack = false, outputValid = false;
    double lastRead = 0;
    unsigned lastStrike = 0;
    double pitch = 1, speed = 1, stretch = 1, bright = 0;
    float strength = 1, queuedVelocity = 1, accent = 1, ramp = 0, depth = 1, gate = 1, decay = 0;
    bool recording = false, on = false, release = false, editing = false, hasClock = false;
    StereoFrame outgoing{}, lastOutput{};
};
} // namespace livecut::engine
