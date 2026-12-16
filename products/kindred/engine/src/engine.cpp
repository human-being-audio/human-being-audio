// SPDX-License-Identifier: AGPL-3.0-or-later
#include "kd/engine.h"
#include "convert.h"

#include <hba/dsp/control.h>
#include <hba/dsp/sample_exchange.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <vector>

namespace kd {
namespace {

static_assert(std::atomic<double>::is_always_lock_free && std::atomic<std::uint64_t>::is_always_lock_free);

// The selection, cancellation and trigger travel together. A stale key press cannot revive
// a replaced bank or cancel a later solo request by writing half a command.
enum class Action : std::uint64_t { none, play, stop, midi };
struct Intent {
    std::uint64_t solo : 29 = 0;
    std::uint64_t bank : 28 = 0;
    std::uint64_t sound : 4 = 0; // 0 = solo, 1..9 = bank index + 1
    std::uint64_t canceled : 1 = 0;
    Action action : 2 = Action::none;
};
static_assert(sizeof(Intent) == sizeof(std::uint64_t) && std::atomic<Intent>::is_always_lock_free);
constexpr std::uint64_t kMaxSolo = (1ULL << 29) - 1, kMaxBank = (1ULL << 28) - 1;
constexpr std::uint64_t kPlaying = 1ULL << 23;
constexpr std::uint64_t kPosition = kPlaying - 1;

using namespace detail;
using Clip = PreparedClip;
} // namespace

struct Engine::Impl {
    hba::dsp::SampleExchange<Clip> clips;
    hba::dsp::SampleExchange<std::array<Clip, kBankSize>> banks;
    Resampler resampler, bankResampler;
    std::atomic<double> rate{0};
    std::atomic<Intent> intent{};
    std::atomic<std::uint64_t> ready{0}, snapshot{0};
    std::uint64_t published = 0;
    const Clip* active = nullptr;
    int slot = -1;
    std::size_t cursor = 0;
    bool running = false, offline = false;
    hba::dsp::Ramp level;
    bool initialLevel = true;
    int volumeFrames = 1;
    int attack = 1, release = 1, endFade = 0;
    std::array<Frame, kMaximumRate / 1000> fade{};
    int fadeIndex = 0, fadeSize = 0;

    Frame next() noexcept HBA_NONBLOCKING {
        Frame value;
        if (running) {
            value = active->audio[cursor++];
            const auto left = active->audio.size() - cursor;
            if (left < static_cast<std::size_t>(endFade)) {
                const float gain = static_cast<float>(left) / static_cast<float>(endFade);
                value.left *= gain;
                value.right *= gain;
            }
            running = left != 0;
        }
        if (fadeIndex < fadeSize) {
            const auto& old = fade[static_cast<std::size_t>(fadeIndex)];
            const float amount = static_cast<float>(++fadeIndex) / static_cast<float>(fadeSize);
            value.left = std::lerp(old.left, value.left, amount);
            value.right = std::lerp(old.right, value.right, amount);
        }
        return value;
    }

    void change(const Clip* clip, int index, bool start) noexcept HBA_NONBLOCKING {
        // Preserve the actual outgoing waveform, even across several changes inside one fade.
        // next() reads the old tail at or ahead of i, so the same bounded storage can be reused.
        const int quarter = start ? static_cast<int>(clip->audio.size() / 4) : 0;
        const int onset = start && !clip->audio.front().silent() ? std::min(attack, quarter) : 0;
        const int count = running || fadeIndex < fadeSize ? release : onset;
        for (int i = 0; i < count; ++i)
            fade[static_cast<std::size_t>(i)] = next();
        fadeIndex = 0;
        fadeSize = count;
        endFade = start && !clip->audio.back().silent() ? std::min(release, quarter) : 0;
        cursor = 0;
        active = clip;
        slot = index;
        running = start;
    }

    template <typename Edit> Intent update(Edit edit) noexcept HBA_NONBLOCKING {
        auto current = intent.load(std::memory_order_acquire);
        for (;;) {
            auto next = current;
            edit(next);
            if (intent.compare_exchange_weak(current, next, std::memory_order_acq_rel))
                return next;
        }
    }

    void dropVoice() noexcept HBA_NONBLOCKING {
        active = nullptr;
        slot = -1;
        running = false;
        cursor = 0;
        fadeSize = 0;
        fadeIndex = 0;
    }

    void receive() noexcept HBA_NONBLOCKING {
        const bool incoming = clips.pull();
        auto request = intent.load(std::memory_order_acquire);
        if (request.action != Action::none) {
            auto consumed = request;
            consumed.action = Action::none;
            // A producer racing the callback leaves its newer action for the next block.
            if (!intent.compare_exchange_strong(request, consumed, std::memory_order_acq_rel))
                request.action = Action::none;
        }
        const int index = static_cast<int>(request.sound) - 1;
        // Recall invalidates the bank even without a trigger. No outgoing samples from
        // a previous session may enter an offline bounce, including a same-frame retrigger.
        if (offline && active != nullptr && active->token != request.bank)
            dropVoice();
        // Drain browser commands during an export without playing a hover, click or retrigger.
        if (offline && request.action != Action::midi && request.action != Action::stop)
            return;
        if (!offline && incoming && !request.canceled && clips.current().token == request.solo) {
            change(&clips.current(), -1, true);
            return;
        }
        if ((request.action == Action::play || request.action == Action::midi) && index >= 0) {
            // Until the first trigger the worker can freely replace unread generations. On pull the
            // previous bank stays valid for the crossfade, just as the previous solo clip does.
            banks.pull();
            const auto& voice = banks.current()[static_cast<std::size_t>(index)];
            if (voice.token == request.bank)
                change(&voice, index, true);
            else
                change(nullptr, -1, false);
            return;
        }
        if (active == nullptr)
            return;
        const auto token = index < 0 ? request.solo : request.bank;
        if (slot != index || active->token != token || (incoming && index < 0))
            change(nullptr, -1, false);
        else if (request.action != Action::none)
            change(active, slot, request.action == Action::play);
    }
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::prepare(double sampleRate) {
    auto& state = *impl_;
    const double rate = validRate(sampleRate) ? sampleRate : 0;
    if (state.rate.exchange(rate) != rate)
        reset();
    state.attack = std::max(1, static_cast<int>(std::lround(rate * 0.000125)));
    state.release = std::max(1, static_cast<int>(std::lround(rate * 0.001)));
    state.volumeFrames = std::max(1, static_cast<int>(std::lround(rate * 0.003)));
}

void Engine::reset() noexcept HBA_NONBLOCKING {
    clear();
    suspend();
}
void Engine::begin(bool offline) noexcept HBA_NONBLOCKING {
    if (offline && !impl_->offline)
        suspend();
    impl_->offline = offline;
}
void Engine::suspend() noexcept HBA_NONBLOCKING {
    stop();
    auto& state = *impl_;
    state.dropVoice();
    state.initialLevel = true;
    state.snapshot.store(0, std::memory_order_release);
}

std::uint64_t Engine::request() noexcept HBA_NONBLOCKING {
    return impl_
        ->update([](Intent& i) {
            i.solo = i.solo == kMaxSolo ? 1 : i.solo + 1;
            i.sound = 0;
            i.canceled = false;
            i.action = Action::none;
        })
        .solo;
}

bool Engine::publish(std::uint64_t token, std::span<const float> left, std::span<const float> right, double sourceRate,
                     float gain) {
    auto& state = *impl_;
    const auto valid = [&] {
        const auto desired = state.intent.load(std::memory_order_acquire);
        return desired.solo == token && !desired.canceled;
    };
    if (token == 0 || token == state.published || !valid())
        return false;
    auto& clip = state.clips.writable();
    if (!state.resampler.decode(clip, {left, right, sourceRate, gain}, state.rate.load(std::memory_order_acquire),
                                valid))
        return false;
    clip.token = token;
    state.clips.publish();
    state.published = token;
    return true;
}

std::uint64_t Engine::requestBank() noexcept HBA_NONBLOCKING {
    return impl_
        ->update([](Intent& i) {
            i.bank = i.bank == kMaxBank ? 1 : i.bank + 1;
            if (i.sound != 0) {
                i.sound = 0;
                i.action = Action::none;
            }
        })
        .bank;
}

bool Engine::publishBank(std::uint64_t generation, std::span<const Audition> sounds) {
    auto& state = *impl_;
    const auto valid = [&] { return state.intent.load(std::memory_order_acquire).bank == generation; };
    if (generation == 0 || generation == bankGeneration() || !valid() || sounds.empty() || sounds.size() > kBankSize)
        return false;
    const double target = state.rate.load(std::memory_order_acquire);
    auto& bank = state.banks.writable();
    std::uint64_t mask = 0;
    for (std::size_t slot = 0; slot < bank.size(); ++slot) {
        auto& clip = bank[slot];
        clip.token = 0;
        if (slot >= sounds.size() || (sounds[slot].left.empty() && sounds[slot].right.empty()))
            continue;
        if (!valid() || !state.bankResampler.decode(clip, sounds[slot], target, valid))
            return false;
        clip.token = generation;
        mask |= 1ULL << slot;
    }
    if (mask == 0 || !valid())
        return false;
    state.banks.publish();
    state.ready.store((generation << kBankSize) | mask, std::memory_order_release);
    return true;
}

std::uint64_t Engine::bankGeneration() const noexcept HBA_NONBLOCKING {
    const auto generation = impl_->ready.load(std::memory_order_acquire) >> kBankSize;
    return impl_->intent.load(std::memory_order_acquire).bank == generation ? generation : 0;
}

bool Engine::triggerSlot(std::uint64_t generation, int slot, bool midi) noexcept HBA_NONBLOCKING {
    if (slot < 0 || slot >= kBankSize)
        return false;
    const auto ready = impl_->ready.load(std::memory_order_acquire);
    if ((ready >> kBankSize) != generation || (ready & (1ULL << slot)) == 0)
        return false;
    return impl_
               ->update([=](Intent& i) {
                   if (i.bank == generation) {
                       i.canceled = true;
                       i.sound = static_cast<std::uint64_t>(slot + 1);
                       i.action = midi ? Action::midi : Action::play;
                   }
               })
               .bank == generation;
}

void Engine::stop() noexcept HBA_NONBLOCKING {
    impl_->update([](Intent& i) {
        i.canceled = true;
        i.action = Action::stop;
    });
}

void Engine::clear() noexcept HBA_NONBLOCKING {
    impl_->update([](Intent& i) {
        i.solo = i.solo == kMaxSolo ? 1 : i.solo + 1;
        i.bank = i.bank == kMaxBank ? 1 : i.bank + 1;
        i.sound = 0;
        i.canceled = true;
        i.action = Action::none;
    });
}

void Engine::retrigger() noexcept HBA_NONBLOCKING {
    impl_->update([](Intent& i) { i.action = Action::play; });
}

void Engine::process(float* outL, float* outR, int numSamples, float volume) noexcept HBA_NONBLOCKING {
    if (numSamples <= 0)
        return;
    auto& state = *impl_;
    state.receive();
    const double target = std::isfinite(volume) ? std::clamp(volume, 0.0f, 1.0f) : 0.0f;
    if (state.initialLevel)
        state.level.snap(target);
    else if (state.level.target != target)
        state.level.to(target, state.volumeFrames);
    state.initialLevel = false;
    for (int i = 0; i < numSamples; ++i) {
        const auto frame = state.next();
        const float gain = static_cast<float>(state.level.next());
        outL[i] = frame.left * gain;
        outR[i] = frame.right * gain;
    }
    const double progress = state.active == nullptr
                                ? 0
                                : static_cast<double>(state.cursor) / static_cast<double>(state.active->audio.size());
    const auto position = static_cast<std::uint64_t>(progress * static_cast<double>(kPosition) + 0.5);
    const auto voice = static_cast<std::uint64_t>(state.slot + 1);
    const auto token = state.active == nullptr ? 0 : state.active->token;
    state.snapshot.store((token << 28) | (voice << 24) | (state.running ? kPlaying : 0) | position,
                         std::memory_order_release);
}

Playback Engine::playback() const noexcept HBA_NONBLOCKING {
    const auto value = impl_->snapshot.load(std::memory_order_acquire);
    return {value >> 28, static_cast<float>(value & kPosition) / static_cast<float>(kPosition), (value & kPlaying) != 0,
            static_cast<int>((value >> 24) & 15) - 1};
}

} // namespace kd
