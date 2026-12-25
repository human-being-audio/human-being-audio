// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/core/depth_controls.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

namespace hba::host {

inline juce::String depthId(int i) { return "routeDepth" + juce::String(i + 1); }

// Kept with the instance's other controller assignments. Only pull() runs on the render thread.
// It reads the live parameter directly. The saved mapping and the display name never travel through
// a preset or through the engine's route codec.
class DepthAutomation final : public hba::core::DepthControls {
    using Target = hba::core::DepthTarget;
    struct Slot {
        juce::AudioParameterFloat* parameter = nullptr;
        std::atomic<Target> key{0};
        std::string name;
        Target current = 0;
        Target applied = 0;
        float original = 0.0f;
    };
    std::array<Slot, hba::core::kDepthSlots> slots_{};
    mutable juce::CriticalSection names_;
    juce::AudioProcessor& owner_;
    juce::AudioParameterFloat* editing_ = nullptr;

  public:
    // What the host holds each slot at, from any thread, as whole numbers a TailMemo can compare: the route it holds,
    // 0 for a free slot, and the amount by its bits.
    struct Held {
        std::array<Target, hba::core::kDepthSlots> targets{};
        std::array<std::uint64_t, hba::core::kDepthSlots> amounts{};
        bool operator==(const Held&) const = default;
    };
    Held held() const noexcept {
        Held now;
        for (std::size_t i = 0; i < slots_.size(); ++i)
            if ((now.targets[i] = slots_[i].key.load(std::memory_order_acquire)) != 0)
                now.amounts[i] = std::bit_cast<std::uint32_t>(slots_[i].parameter->get());
        return now;
    }
    // Undo, Redo and A/B: every route the host holds now, moved to the depth it played at `then` with the patch's
    // `routes` of that time, each in a host gesture of its own. Which route a slot holds is the host's to keep.
    template <class Routes> void recall(const Routes& routes, const Held& then) {
        const auto was = played(routes, then);
        for (int i = 0; i < hba::core::kDepthSlots; ++i) {
            const auto key = target(i);
            const auto row = static_cast<std::size_t>(key & 0xffff);
            if (!key || row >= was.size() || hba::core::depthTarget(static_cast<int>(row), was[row]) != key ||
                std::abs(was[row].amount - amount(i)) <= 1.0e-6f)
                continue;
            move(i, was[row].amount);
            finish();
        }
    }
    // A patch's routes as the engine plays them, each one held at the host's amount.
    template <class Routes> static Routes played(Routes routes, const Held& held) {
        for (std::size_t i = 0; i < held.targets.size(); ++i) {
            const auto key = held.targets[i];
            const auto row = static_cast<std::size_t>(key & 0xffff);
            if (key && row < routes.size() && hba::core::depthTarget(static_cast<int>(row), routes[row]) == key)
                routes[row].amount = std::bit_cast<float>(static_cast<std::uint32_t>(held.amounts[i]));
        }
        return routes;
    }

    explicit DepthAutomation(juce::AudioProcessor& processor) : owner_(processor) {
        for (auto* p : processor.getParameters())
            if (auto* f = dynamic_cast<juce::AudioParameterFloat*>(p); f && f->paramID.startsWith("routeDepth"))
                for (int i = 0; i < hba::core::kDepthSlots; ++i)
                    if (f->paramID == depthId(i))
                        slots_[static_cast<std::size_t>(i)].parameter = f;
    }

    Target target(int i) const override { return slots_[static_cast<std::size_t>(i)].key.load(); }
    std::string label(int i) const override {
        const juce::ScopedLock lock(names_);
        return slots_[static_cast<std::size_t>(i)].name;
    }
    float amount(int i) const override { return slots_[static_cast<std::size_t>(i)].parameter->get(); }

    void finish() override {
        if (editing_)
            editing_->endChangeGesture();
        editing_ = nullptr;
    }

    void move(int i, float depth) override {
        auto* p = slots_[static_cast<std::size_t>(i)].parameter;
        if (editing_ != p) {
            finish();
            editing_ = p;
            p->beginChangeGesture();
        }
        p->setValueNotifyingHost(p->convertTo0to1(depth));
    }

    void assign(int i, Target key, const std::string& name, float depth) override {
        if (i < 0 || i >= hba::core::kDepthSlots)
            return;
        auto& slot = slots_[static_cast<std::size_t>(i)];
        if (!slot.parameter || (key && (target(i) || find(key) >= 0)))
            return;
        finish();
        if (key) {
            move(i, depth);
            finish();
        }
        {
            const juce::ScopedLock lock(names_);
            slot.name = name;
            slot.key.store(key);
        }
        owner_.updateHostDisplay(juce::AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
    }

    void save(juce::ValueTree& tree) const {
        const juce::ScopedLock lock(names_);
        for (int i = 0; i < hba::core::kDepthSlots; ++i) {
            const juce::Identifier property{depthId(i) + "Target"};
            if (const auto key = target(i))
                tree.setProperty(property,
                                 juce::String(static_cast<juce::int64>(key)) + ":" +
                                     juce::String(slots_[static_cast<std::size_t>(i)].name),
                                 nullptr);
            else
                tree.removeProperty(property, nullptr);
        }
    }

    void restore(const juce::ValueTree& tree) {
        const juce::ScopedLock lock(names_);
        for (auto& slot : slots_)
            slot.key.store(0);
        for (int i = 0; i < hba::core::kDepthSlots; ++i) {
            auto& slot = slots_[static_cast<std::size_t>(i)];
            const auto text = tree.getProperty(juce::Identifier{depthId(i) + "Target"}).toString();
            const auto key = static_cast<Target>(text.upToFirstOccurrenceOf(":", false, false).getLargeIntValue());
            if (key && slot.parameter && find(key) < 0 && text.containsChar(':')) {
                slot.name = text.fromFirstOccurrenceOf(":", false, false).toStdString();
                slot.key.store(key);
            } else
                slot.name.clear();
        }
    }

    // Keep the unmodified amount alongside each live override so releasing a slot restores exactly
    // what the patch supplied. A fresh mailbox read replaces the entire matrix, including these bases.
    template <class Store, class Routes> bool pull(Store& store, Routes& routes) noexcept {
        const bool fresh = store.pull(routes);
        bool changed = fresh;
        for (auto& slot : slots_) {
            const auto key = slot.key.load(std::memory_order_acquire);
            slot.current = key;
            const auto previous = slot.applied;
            if (fresh)
                slot.applied = 0;
            else if (previous && previous != key) {
                routes[previous & 0xffff].amount = slot.original;
                slot.applied = 0;
                changed = true;
            }
        }
        for (auto& slot : slots_) {
            const auto key = slot.current;
            const auto row = static_cast<std::size_t>(key & 0xffff);
            if (!key || row >= routes.size() || hba::core::depthTarget(static_cast<int>(row), routes[row]) != key)
                continue;
            auto& depth = routes[row].amount;
            if (!slot.applied) {
                slot.applied = key;
                slot.original = depth;
            }
            const float value = slot.parameter->get();
            if (value != depth) {
                depth = value;
                changed = true;
            }
        }
        return changed;
    }

    // For prepareToPlay, which never runs beside processBlock: the routes a prepared engine starts from. The first
    // pull() after it finds nothing changed, so an engine given the patch's own routes there would play them until
    // the host next moved a depth.
    template <class Store, class Routes> const Routes& prepared(Store& store, Routes& routes) noexcept {
        pull(store, routes);
        return routes;
    }
};

} // namespace hba::host
