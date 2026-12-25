// SPDX-License-Identifier: GPL-3.0-or-later
// MIDI learn: which controller (CC) moves which of an instance's host parameters, on any channel. Each controller
// moves one parameter and each parameter answers to one controller. The audio thread decides, through atomics
// alone: a controller that arrives while a parameter is armed is learned (taken from whatever it moved before)
// without moving anything, since its value is wherever the hardware happens to rest; each later message moves the
// parameter. Absolute uses its entire normalised range, Pickup waits for the physical control to meet that value,
// and a relative encoder moves from the value already playing. The message thread arms, cancels, forgets, saves
// and loads. The session keeps the assignments and their modes, presets never do.
//
// Never learned: bank select (0, 32), data entry (6, 38), the RPN and NRPN numbers (96-101), the channel-mode
// messages (120-127), and whatever the product plays itself (the mod wheel, the sustain pedal...), each with the
// reason the editor gives, a clause that follows "CC 1": "plays the Wheel source". A parameter the product refuses
// (one the host does not automate, or one whose every step does heavy work) is listed with its own reason, a clause
// that follows "No MIDI learn: ".
#pragma once

#include <hba/dsp/nonblocking.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hba::core {

class MidiLearn {
  public:
    // CC1 is a performance source. The session keeps its target but never its position.
    enum class WheelMode : int { automatic, patch, macro, off };
    WheelMode wheelMode() const noexcept { return wheelMode_.load(std::memory_order_relaxed); }
    void setWheelMode(WheelMode mode) noexcept { wheelMode_.store(mode, std::memory_order_relaxed); }
    // Remaining travel of Macro 1 played by the wheel, for its live mark in the editor.
    float macroWheel() const noexcept { return macroWheel_.load(std::memory_order_relaxed); }
    // What a patch's Wheel routes read.
    float patchWheel() const noexcept { return patchWheel_.load(std::memory_order_relaxed); }
    void showPatchWheel(float amount) noexcept { patchWheel_.store(amount, std::memory_order_relaxed); }
    bool wheelOnMacro() const noexcept {
        const auto mode = wheelMode();
        return mode == WheelMode::macro || (mode == WheelMode::automatic && fallback_.load(std::memory_order_relaxed));
    }
    void showMacroWheel(float amount, bool fallback) noexcept {
        macroWheel_.store(amount, std::memory_order_relaxed);
        fallback_.store(fallback, std::memory_order_relaxed);
    }

    static constexpr int kNone = -1;
    static constexpr int kControllers = 128;
    // A parameter's index travels in 12 bits of a report.
    static constexpr int kMaxParams = 4095;

    enum class Mode : int { absolute, pickup, twosComplement, binaryOffset, signedBit };
    struct Move {
        int param = kNone;
        Mode mode = Mode::absolute;
        int value = 0;
        int previous = kNone;

        // Resolve against the parameter as it stands at this message, including earlier moves in the
        // same block. For choices each detent is one option. A fader must cross the playing value again
        // after an automation move or a preset change leaves it behind.
        bool resolve(float current, int steps, float& normalised) const noexcept HBA_NONBLOCKING {
            if (param == kNone)
                return false;
            if (mode == Mode::absolute || mode == Mode::pickup) {
                normalised = static_cast<float>(value) / 127.0f;
                if (mode == Mode::absolute)
                    return true;
                const float halfStep = 0.5f / static_cast<float>(std::clamp(steps, 2, 128) - 1);
                const float before = static_cast<float>(previous) / 127.0f;
                if (normalised >= current - halfStep && normalised <= current + halfStep)
                    return true;
                return previous >= 0 && std::min(before, normalised) <= current + halfStep &&
                       std::max(before, normalised) >= current - halfStep;
            }
            const int moved = detents();
            normalised = std::clamp(current + static_cast<float>(moved) / static_cast<float>(std::max(2, steps) - 1),
                                    0.0f, 1.0f);
            return moved != 0;
        }
        // How many detents an encoder turned, down below 0; only for a relative mode.
        int detents() const noexcept HBA_NONBLOCKING {
            if (mode == Mode::binaryOffset)
                return value - 64;
            if (value < 64)
                return value;
            return mode == Mode::signedBit ? 64 - value : value - 128;
        }
    };

    struct Reserved {
        int cc;
        std::string why; // follows "CC 1": "plays the Wheel source"
    };
    struct Refused {
        std::string key;
        std::string why; // follows "No MIDI learn: ": "your host does not automate it"
    };

    // The host parameters in host order, each by its key (empty for one the editor never offers), and those of them
    // no controller may move, with why. Before the audio thread runs.
    explicit MidiLearn(std::vector<std::string> keys, std::vector<Reserved> own = {}, std::vector<Refused> refused = {})
        : keys_(std::move(keys)), own_(std::move(own)) {
        if (keys_.size() > static_cast<std::size_t>(kMaxParams))
            keys_.resize(static_cast<std::size_t>(kMaxParams));
        refused_.resize(keys_.size());
        for (auto& r : refused)
            if (const int at = indexOf(r.key); at != kNone)
                refused_[static_cast<std::size_t>(at)] = r.why.empty() ? std::string("it is not learned") : r.why;
        for (auto& last : previous_)
            last.store(kNone, std::memory_order_relaxed);
        for (auto& slot : params_)
            slot.store(kNone, std::memory_order_relaxed);
        reserveRange<0, 0>("selects a bank");
        reserveRange<32, 32>("selects a bank");
        reserveRange<6, 6>("is data entry");
        reserveRange<38, 38>("is data entry");
        reserveRange<96, 101>("sets an RPN or NRPN");
        reserveRange<120, 127>("is a channel-mode message");
        for (const auto& r : own_)
            if (r.cc >= 0 && r.cc < kControllers)
                reasons_[static_cast<std::size_t>(r.cc)] =
                    r.why.empty() ? std::string_view("is reserved") : std::string_view(r.why);
    }

    std::string_view whyNot(int cc) const {
        if (cc < 0 || cc >= kControllers)
            return "is not a controller";
        return reasons_[static_cast<std::size_t>(cc)];
    }

    bool learnable(int cc) const { return whyNot(cc).empty(); }

    int paramCount() const { return static_cast<int>(keys_.size()); }
    // Why no controller may move this parameter, after "No MIDI learn: "; empty when one may.
    std::string_view refusal(int param) const {
        return param >= 0 && param < paramCount() ? std::string_view(refused_[static_cast<std::size_t>(param)])
                                                  : std::string_view();
    }
    bool learnableParam(int param) const {
        return param >= 0 && param < paramCount() && !keys_[static_cast<std::size_t>(param)].empty() &&
               refused_[static_cast<std::size_t>(param)].empty();
    }
    // The parameter with this key, or kNone; one a controller may not move is found too, for its refusal.
    int indexOf(std::string_view key) const {
        if (key.empty())
            return kNone;
        for (std::size_t i = 0; i < keys_.size(); ++i)
            if (keys_[i] == key)
                return static_cast<int>(i);
        return kNone;
    }
    std::string_view key(int param) const {
        return param >= 0 && param < paramCount() ? std::string_view(keys_[static_cast<std::size_t>(param)])
                                                  : std::string_view();
    }

    // Message thread. Arming one parameter disarms any other.
    void arm(int param) {
        if (learnableParam(param))
            armed_.store(param, std::memory_order_release);
    }
    void cancel() { armed_.store(kNone, std::memory_order_release); }
    int armed() const { return armed_.load(std::memory_order_acquire); }

    void forget(int param) {
        if (param < 0)
            return;
        bool changed = false;
        for (auto& slot : params_) {
            int expected = slot.load(std::memory_order_acquire);
            if (parameter(expected) == param)
                changed = slot.compare_exchange_strong(expected, kNone, std::memory_order_acq_rel) || changed;
        }
        if (changed)
            changes_.fetch_add(1, std::memory_order_release);
    }

    // Gives `cc` to `param` (taking it from whatever it moved, and `param` from its own) as learning would.
    // False for a controller never learned or a parameter no controller may move.
    bool assign(int cc, int param, Mode mode = Mode::absolute) {
        if (!learnable(cc) || !learnableParam(param))
            return false;
        forget(param);
        previous_[static_cast<std::size_t>(cc)].store(kNone, std::memory_order_relaxed);
        params_[static_cast<std::size_t>(cc)].store(mapping(param, mode), std::memory_order_release);
        changes_.fetch_add(1, std::memory_order_release);
        return true;
    }

    void clear() {
        for (auto& slot : params_)
            slot.store(kNone, std::memory_order_release);
        changes_.fetch_add(1, std::memory_order_release);
    }

    int paramOf(int cc) const { return parameter(assignment(cc)); }
    Mode modeOf(int cc) const { return modeOfAssignment(assignment(cc)); }

    void setMode(int cc, Mode mode) {
        int expected = assignment(cc);
        if (expected != kNone && params_[static_cast<std::size_t>(cc)].compare_exchange_strong(
                                     expected, mapping(parameter(expected), mode), std::memory_order_acq_rel))
            changes_.fetch_add(1, std::memory_order_release);
    }

    int ccOf(int param) const {
        if (param < 0)
            return kNone;
        for (int cc = 0; cc < kControllers; ++cc)
            if (paramOf(cc) == param)
                return cc;
        return kNone;
    }

    // Counts every change to the table, so an editor knows to redraw.
    std::uint32_t changes() const { return changes_.load(std::memory_order_acquire); }

    // What the audio thread last decided while a parameter was armed.
    struct Report {
        std::uint32_t serial = 0; // 0: nothing yet
        int cc = kNone;
        int param = kNone;    // the armed parameter
        int previous = kNone; // what the controller moved before it was learned
        bool refused = false; // a controller never learned: the parameter stays armed
    };
    Report report() const {
        const std::uint64_t bits = report_.load(std::memory_order_acquire);
        Report r;
        r.serial = static_cast<std::uint32_t>(bits >> 33);
        if (r.serial == 0)
            return r;
        r.refused = ((bits >> 32) & 1u) != 0;
        r.cc = static_cast<int>((bits >> 24) & 0xffu);
        const auto param = static_cast<int>((bits >> 12) & 0xfffu);
        const auto previous = static_cast<int>(bits & 0xfffu);
        r.param = param == 0xfff ? kNone : param;
        r.previous = previous == 0xfff ? kNone : previous;
        return r;
    }

    // The session's text: "cc:key" or "cc:mode:key" pairs. Keys a table does not have, controllers never learned
    // and malformed pairs are skipped, so an old or damaged session loads what it can.
    std::string save() const {
        std::string out;
        for (int cc = 0; cc < kControllers; ++cc) {
            const int entry = assignment(cc);
            const int param = parameter(entry);
            if (param == kNone || key(param).empty())
                continue;
            if (!out.empty())
                out += ' ';
            out += std::to_string(cc);
            out += ':';
            out += modeKeys_[static_cast<std::size_t>(modeOfAssignment(entry))];
            out += key(param);
        }
        return out;
    }
    void load(std::string_view text) {
        clear();
        while (!text.empty()) {
            const std::size_t space = text.find(' ');
            const std::string_view pair = text.substr(0, space);
            text = space == std::string_view::npos ? std::string_view() : text.substr(space + 1);
            const std::size_t colon = pair.find(':');
            if (colon == std::string_view::npos)
                continue;
            int cc = kNone;
            const auto digits = pair.substr(0, colon);
            const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), cc);
            if (error != std::errc() || end != digits.data() + digits.size())
                continue;
            auto name = pair.substr(colon + 1);
            auto mode = Mode::absolute;
            for (std::size_t i = 1; i < modeKeys_.size(); ++i)
                if (name.starts_with(modeKeys_[i])) {
                    name.remove_prefix(modeKeys_[i].size());
                    mode = static_cast<Mode>(i);
                    break;
                }
            assign(cc, indexOf(name), mode);
        }
    }

    // Audio thread: one controller message. The message that completes a learn moves nothing. A sustain-off
    // never completes one, as hosts send it on stop (a waiting control would learn the pedal from transport).
    Move onController(int cc, int value) noexcept HBA_NONBLOCKING {
        if (cc < 0 || cc >= kControllers)
            return {};
        value = std::clamp(value, 0, 127);
        const auto index = static_cast<std::size_t>(cc);
        int armed = armed_.load(std::memory_order_acquire);
        if (armed != kNone && !(cc == kSustainPedal && value == 0)) {
            if (!reasons_[static_cast<std::size_t>(cc)].empty()) {
                publish(cc, armed, kNone, true);
            } else if (armed_.compare_exchange_strong(armed, kNone, std::memory_order_acq_rel)) {
                const int previous = parameter(params_[index].load(std::memory_order_acquire));
                for (auto& slot : params_) {
                    int expected = slot.load(std::memory_order_acquire);
                    if (parameter(expected) == armed)
                        slot.compare_exchange_strong(expected, kNone, std::memory_order_acq_rel);
                }
                previous_[index].store(value, std::memory_order_relaxed);
                params_[index].store(mapping(armed, Mode::absolute), std::memory_order_release);
                changes_.fetch_add(1, std::memory_order_release);
                publish(cc, armed, previous, false);
                return {};
            }
        }
        const int entry = params_[index].load(std::memory_order_acquire);
        if (entry == kNone)
            return {};
        return {parameter(entry), modeOfAssignment(entry), value,
                previous_[index].exchange(value, std::memory_order_relaxed)};
    }

  private:
    // The key and mode are one atomic assignment. No CC can see a new destination with the previous one's mode.
    static constexpr std::array<std::string_view, 5> modeKeys_{"", "pickup:", "twos:", "offset:", "signed:"};
    static constexpr int mapping(int param, Mode mode) { return param | (static_cast<int>(mode) << 12); }
    static constexpr int parameter(int entry) { return entry == kNone ? kNone : entry & 0xfff; }
    static constexpr Mode modeOfAssignment(int entry) {
        return entry == kNone ? Mode::absolute : static_cast<Mode>(entry >> 12);
    }
    int assignment(int cc) const {
        return cc >= 0 && cc < kControllers ? params_[static_cast<std::size_t>(cc)].load(std::memory_order_acquire)
                                            : kNone;
    }

    static constexpr int kSustainPedal = 64;

    template <int First, int Last> void reserveRange(std::string_view why) {
        static_assert(0 <= First && First <= Last && Last < kControllers);
        for (int cc = First; cc <= Last; ++cc)
            reasons_[static_cast<std::size_t>(cc)] = why;
    }

    void publish(int cc, int param, int previous, bool refused) noexcept HBA_NONBLOCKING {
        const auto field = [](int v) { return static_cast<std::uint64_t>(v < 0 ? 0xfff : v & 0xfff); };
        std::uint64_t serial = (report_.load(std::memory_order_relaxed) >> 33) + 1;
        if (serial >= (std::uint64_t{1} << 31))
            serial = 1;
        report_.store((serial << 33) | (static_cast<std::uint64_t>(refused ? 1 : 0) << 32) |
                          (static_cast<std::uint64_t>(cc & 0xff) << 24) | (field(param) << 12) | field(previous),
                      std::memory_order_release);
    }

    std::vector<std::string> keys_;
    std::vector<std::string> refused_;
    const std::vector<Reserved> own_; // Keeps the product's reason strings alive for the views below.
    std::array<std::string_view, kControllers> reasons_{};
    std::array<std::atomic<int>, kControllers> params_{}, previous_{};
    static_assert(std::atomic<WheelMode>::is_always_lock_free && std::atomic<float>::is_always_lock_free);
    std::atomic<WheelMode> wheelMode_{WheelMode::automatic};
    std::atomic<float> macroWheel_{0.0f}, patchWheel_{0.0f};
    std::atomic<bool> fallback_{false};
    std::atomic<int> armed_{kNone};
    std::atomic<std::uint32_t> changes_{0};
    std::atomic<std::uint64_t> report_{0};

    static_assert(std::atomic<int>::is_always_lock_free && std::atomic<std::uint64_t>::is_always_lock_free);
};

// Why a parameter the host does not automate is never learned (its listeners may post messages).
inline constexpr const char* kNotAutomated = "your host does not automate it";

// The controllers the studio's products play through hba/host/midi_expression.h, each with the editor's reason.
inline const MidiLearn::Reserved kModWheelCc{1, "is the mod wheel (set its target on Macro 1)"};
inline const MidiLearn::Reserved kFootPedalCc{4, "plays the hi-hat foot clutch"};
inline const MidiLearn::Reserved kSustainCc{64, "is the sustain pedal"};
inline const MidiLearn::Reserved kSlideCc{74, "plays the Slide source (MPE slide)"};

} // namespace hba::core
