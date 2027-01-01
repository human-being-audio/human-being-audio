// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "AudioHistory.h"
#include "BreakFeel.h"
#include "PadKeys.h"
#include <lc/params.h>
#include <lc/slice_envelope.h>
#include <algorithm>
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
    // A fresh start: nothing latched, nothing played.
    void reset(std::int64_t frame) noexcept HBA_NONBLOCKING;
    // The transport moved or stopped: what sounded from before is gone, and a latched pad goes on from the next step.
    void resync(std::int64_t frame) noexcept HBA_NONBLOCKING;
    void resumeLatch(const PhrasePads& source) noexcept HBA_NONBLOCKING;
    // Every pad let go of at once: All Notes Off, or a host's reset.
    void letGo() noexcept HBA_NONBLOCKING;
    // The place moves by `beats` though the host plays on (Cutter::beginRenderContext's step).
    void moveBy(double beats) noexcept HBA_NONBLOCKING { repeats = std::max(0., repeats - beats); }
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
    int latchOrigin() const noexcept HBA_NONBLOCKING {
        return active >= 0 && active == manual ? lastIndex + 1 - phase : latchedFrom;
    }
    void analyse(StereoFrame input, std::int64_t frame, double beat, double step) noexcept HBA_NONBLOCKING;
    static constexpr std::size_t kSteps = 16;
    void launch(int pad, float velocity, int index, std::int64_t frame) noexcept HBA_NONBLOCKING;
    void clock(int index, std::int64_t frame, bool bar, const PadInput& key) noexcept HBA_NONBLOCKING;
    void choose(int index, std::int64_t frame) noexcept HBA_NONBLOCKING;
    StereoFrame read(const Cutter&, double position) const noexcept HBA_NONBLOCKING;
    StereoFrame sound(const Cutter&, std::int64_t frame) noexcept HBA_NONBLOCKING;
    lc::Params settings = lc::Params::defaults();
    BreakFeel feel;
    std::array<int, 4> offsets{};
    int observations = 0;
    double sr = 48000, framesPerBeat = 24000;
    std::int64_t first = 0, lastOnset = -1, start = 0, padStart = 0, anchor = 0, origin = 0, window = 1;
    int recordedFrames = 0, action = 0, phase = 0, length = 16, lastIndex = -1, lastKey = -1, manual = -1, autoPad = -1;
    int lastSub = -1, lastMove = -1, seam = 48;
    int latchedFrom = 0; // the bar's step the latched pattern counts from, kept while the transport moves
    int attackFrames = 0, releaseFrames = 0, declickFrames = 0, crossLeft = 0, crossLength = 0;
    lc::SliceCurve curve = lc::SliceCurve::smooth;
    bool join = false, wasEditing = false, naturalAttack = false, outputValid = false;
    double lastRead = 0;
    double repeats = 0; // beats to go until the place is past where it has been: the steps there have had their clock
    unsigned lastStrike = 0;
    double pitch = 1, speed = 1, stretch = 1;
    float strength = 1, queuedVelocity = 1, accent = 1, ramp = 0, depth = 1, gate = 1, decay = 0;
    bool recording = false, on = false, release = false, editing = false, hasClock = false;
    StereoFrame outgoing{}, lastOutput{};
};
} // namespace livecut::engine
