// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <cstdint>

namespace kd {
// A pad's stage times in frames. Each stage keeps its own progress, so a time that moves while the stage runs changes
// its pace and never its level: a swept Decay cannot click.
struct AhdsrTimes {
    double attack = 0, hold = 0, decay = 0, release = 1;
    // The fewest frames a fall, or a rise already under way, may take: a time cut short cannot step the level.
    double least = 1;
};

// Attack rises in a straight line to full, Hold stays there, Decay falls to the sustain level and Release to silence
// along (1 - x)^2. Every stage ends on its frame, so a one shot's release keyed to End finishes there.
class Ahdsr {
  public:
    enum class Stage : std::uint8_t { attack, hold, decay, sustain, release, done };

    void start() noexcept HBA_NONBLOCKING {
        stage_ = Stage::attack;
        x_ = value_ = 0;
        span_ = 0;
    }
    // Release over `frames`, or over the times' own Release while it moves when `frames` is 0.
    void release(double frames = 0) noexcept HBA_NONBLOCKING {
        if (stage_ == Stage::release || stage_ == Stage::done)
            return;
        from_ = value_;
        x_ = 0;
        span_ = frames;
        stage_ = Stage::release;
    }
    void stop() noexcept HBA_NONBLOCKING {
        stage_ = Stage::done;
        value_ = 0;
    }
    Stage stage() const noexcept HBA_NONBLOCKING { return stage_; }
    bool released() const noexcept HBA_NONBLOCKING { return stage_ == Stage::release || stage_ == Stage::done; }
    bool done() const noexcept HBA_NONBLOCKING { return stage_ == Stage::done; }
    double value() const noexcept HBA_NONBLOCKING { return value_; }

    // This frame's level, then one frame on. `sustain` is ramped by the caller.
    double next(const AhdsrTimes& t, double sustain) noexcept HBA_NONBLOCKING {
        for (;;) {
            switch (stage_) {
            case Stage::attack: {
                // Only a hit's first frame may be full at once.
                const double frames = x_ > 0 ? std::max(t.attack, t.least) : t.attack;
                if (frames >= 1 && x_ < kEnd) {
                    value_ = x_;
                    x_ += 1 / frames;
                    return value_;
                }
                enter(Stage::hold);
                value_ = 1;
                break;
            }
            case Stage::hold:
                if (t.hold >= 1 && x_ < kEnd) {
                    x_ += 1 / t.hold;
                    return value_ = 1;
                }
                enter(Stage::decay);
                break;
            case Stage::decay: {
                const double frames = std::max(t.decay, t.least);
                if (frames >= 1 && x_ < kEnd) {
                    const double u = 1 - x_;
                    value_ = sustain + (1 - sustain) * u * u;
                    x_ += 1 / frames;
                    return value_;
                }
                enter(Stage::sustain);
                break;
            }
            case Stage::sustain:
                return value_ = sustain;
            case Stage::release: {
                const double span = std::max(span_ > 0 ? span_ : t.release, t.least);
                if (span >= 1 && x_ < kEnd) {
                    const double u = 1 - x_;
                    value_ = from_ * u * u;
                    x_ += 1 / span;
                    return value_;
                }
                stop();
                return 0;
            }
            case Stage::done:
                return 0;
            }
        }
    }

  private:
    // A stage's progress is summed a frame at a time, so it ends within rounding of 1.
    static constexpr double kEnd = 1 - 1e-9;
    void enter(Stage s) noexcept HBA_NONBLOCKING {
        stage_ = s;
        x_ = 0;
    }
    Stage stage_ = Stage::done;
    double x_ = 0, value_ = 0, from_ = 0, span_ = 0;
};
} // namespace kd
