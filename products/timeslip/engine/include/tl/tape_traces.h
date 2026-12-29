// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once

#include "tl/tape_pitch.h"
#include "tl/traces.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace tl {

class TapeTraces {
  public:
    void prepare(int capacity, double rate) {
        pitch_.prepare(rate);
        hop_ = static_cast<int>(std::round(0.001 * rate));
        history_.resize(static_cast<std::size_t>(capacity / hop_ + 3));
        seconds_ = static_cast<double>(hop_) / rate;
        follow_ = 1.0 - std::exp(-seconds_ / 0.006);
        // Matched one-pole low/high pair with a 2 kHz corner.
        const double g = std::tan(hba::dsp::kPi * 2000.0 / rate);
        low_ = g / (1.0 + g);
        clear();
    }

    void clear() noexcept HBA_NONBLOCKING {
        index_ = valid_ = 0;
        voiced_ = false;
        pending_ = 0;
        stateL_ = stateR_ = 0.0;
        energy_ = {};
        sum_ = {};
        values_ = {};
        pitch_.clear();
    }

    bool voiced() const noexcept HBA_NONBLOCKING { return voiced_; }
    const TraceFrame& values() const noexcept HBA_NONBLOCKING { return values_; }

    bool push(double l, double r) noexcept HBA_NONBLOCKING {
        pitch_.push(l, r);
        const auto high = [&](double x, double& state) noexcept HBA_NONBLOCKING {
            const double v = (x - state) * low_;
            state += 2.0 * v;
            return x - (state - v);
        };
        const double a = high(l, stateL_), b = high(r, stateR_);
        sum_.left += l * l;
        sum_.right += r * r;
        sum_.bright += a * a + b * b;
        sum_.side += (l - r) * (l - r);
        if (++pending_ < hop_)
            return false;
        pending_ = 0;

        const auto update = [&](double& x, double input) noexcept HBA_NONBLOCKING {
            x += follow_ * (input / hop_ - x);
            if (x < 1.e-20)
                x = 0.0;
        };
        update(energy_.left, sum_.left);
        update(energy_.right, sum_.right);
        update(energy_.bright, sum_.bright);
        update(energy_.side, sum_.side);
        sum_ = {};
        const double total = energy_.left + energy_.right;
        Record record{};
        auto& frame = record.values;
        if (total > 2.e-10) {
            // Fade ratios below the noise floor. A dying tail should not pan a full-scale route.
            const double gate = total / (total + 2.e-7);
            const double hz = pitch_.hz();
            frame[0] = static_cast<float>(std::clamp(1.0 + std::log10(0.5 * total) / 6.0, 0.0, 1.0));
            frame[1] = static_cast<float>(gate * std::sqrt(std::min(1.0, energy_.bright / total)));
            frame[2] = static_cast<float>(gate * pitch_.tone());
            record.voiced = hz > 0.0;
            if (record.voiced)
                frame[3] = static_cast<float>(std::clamp(0.5 * std::log2(hz / 220.0), -1.0, 1.0));
            frame[4] = static_cast<float>(gate * (energy_.right - energy_.left) / total);
            frame[5] = static_cast<float>(gate * std::min(1.0, 0.5 * energy_.side / total));
        }
        index_ = index_ + 1 == history_.size() ? 0 : index_ + 1;
        history_[index_] = record;
        valid_ = std::min(valid_ + 1, history_.size());
        return true;
    }

    void read(double delay, double glideMs) noexcept HBA_NONBLOCKING {
        const double age = delay / hop_;
        const auto whole = static_cast<std::size_t>(age);
        const auto& a = at(whole);
        const auto& b = at(whole + 1);
        const float f = static_cast<float>(age - static_cast<double>(whole));
        voiced_ = f < 0.5f ? a.voiced : b.voiced;
        const float smooth = glideMs > 0.0 ? static_cast<float>(1.0 - std::exp(-1000.0 * seconds_ / glideMs)) : 1.0f;
        for (std::size_t i = 0; i < kTraceCount; ++i) {
            const float target = a.values[i] + f * (b.values[i] - a.values[i]);
            values_[i] += smooth * (target - values_[i]);
            if (std::abs(values_[i]) < 1.e-10f)
                values_[i] = 0;
        }
    }

  private:
    struct Record {
        TraceFrame values{};
        bool voiced = false;
    };
    const Record& at(std::size_t age) const noexcept HBA_NONBLOCKING {
        if (age >= valid_)
            return empty_;
        return history_[age <= index_ ? index_ - age : index_ + history_.size() - age];
    }
    struct Power {
        double left = 0, right = 0, bright = 0, side = 0;
    };
    Power sum_, energy_;
    int hop_ = 1, pending_ = 0;
    double follow_ = 0, seconds_ = 0, low_ = 0, stateL_ = 0, stateR_ = 0;
    TapePitch pitch_;
    bool voiced_ = false;
    Record empty_{};
    TraceFrame values_{};
    std::vector<Record> history_;
    std::size_t index_ = 0, valid_ = 0;
};
} // namespace tl
