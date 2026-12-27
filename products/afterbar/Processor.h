// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Score.h"
#include <hba/host/effect_buses.h>
#include "Routing.h"
#include "Services.h"
#include "Preview.h"
#include "MidiOut.h"
#include "Kit.h"
#include <hba/host/session_processor.h>
#include <deque>
#include <mutex>
#include <hba/host/peak_meter.h>

namespace afterbar {
class Account;
class Processor final : public hba::host::SessionProcessor, private juce::AsyncUpdater {
    void monitorInput(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& midi);
    void addSent(juce::MidiBuffer& midi, int count);
    void handleAsyncUpdate() override;
    juce::MidiBuffer passing;

  public:
    // The player's settings file, which createPluginFilter alone asks for. The tests answer with none.
    static juce::File (*playerSettings)();
    explicit Processor(juce::File settings = {});
    ~Processor() override;
    std::shared_ptr<Work> running, completed;
    // Paid takes a host recall overtook, the first one first: each is kept until the player has opened it.
    std::deque<Song> recovered;
    std::function<void()> notifyEditor;
    void begin(std::shared_ptr<Work>, bool review);

    const juce::String getName() const override { return "Afterbar"; }
    juce::String getPageFileName() const override { return "HBA.xml"; }
    void prepareToPlay(double rate, int) override {
        if (standaloneApp())
            click.prepare(rate);
        passing.ensureSize(MidiOut::reservedBytes);
        sampleRate.store(rate);
    }
    void releaseResources() override { sampleRate.store(0); }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override;
    using juce::AudioProcessor::processBlockBypassed;
    void processBlockBypassed(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override;
    bool isBusesLayoutSupported(const BusesLayout& layout) const override {
        return hba::host::isEffectLayoutSupported(layout);
    }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;
    void getStateInformation(juce::MemoryBlock&) override;
    bool restoreSession(const void*, int) override;

    KitMemory lastKit;
    Book book;
    Capture capture;
    struct InputMonitor {
        std::atomic<bool> enabled{false};
        hba::host::PeakSinceLastRead left, right;
        std::atomic<int> note{0};
        void clear() {
            left.takePeak();
            right.takePeak();
            note = 0;
        }
    } monitor;
    ClickTrack click;
    Preview preview;
    MidiOut output;
    bool standaloneApp() const { return wrapperType == wrapperType_Standalone; }
    void syncOutput(const Song& s) {
        std::lock_guard lock(outputLock);
        try {
            output.publish(s, s.send, standaloneApp());
        } catch (...) {
            output.publish(s, Send::off);
            throw;
        }
    }
    std::mutex outputLock, stateLock;
    std::uint64_t captureRevision = 0, stateRevision = 0;
    juce::AudioParameterFloat* auditionLevel;
    std::atomic<double> sampleRate{0};
    Services services;
    juce::SharedResourcePointer<Account> account;
    std::atomic<bool> stateError{false}, outputMuted{false};
    int guide = hostGuide();
    bool skipWelcome = false;
    std::atomic<bool> cancelCapture{false};
    int firstBend = 0;
    int captureLane = 0, captureSlot = 0;
    Source printTarget;
};
} // namespace afterbar
