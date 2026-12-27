// SPDX-License-Identifier: GPL-3.0-or-later
// What every studio plug-in's processor answers alike, so the product's own processor holds only what is its own:
// its audio, buses, latency, tail and what its session holds. A product's processor derives from
// StudioProcessor<itself>, keeps `programs` (hba::host::HostPrograms) public, and answers midiLearn() with the
// hba::host::MidiLearn it owns.
//
// - The plug-in is named as studio.json names the product (JUCE's PRODUCT_NAME is the same), has an editor, and takes
//   MIDI and sends none: a product that sends MIDI answers producesMidi() itself.
// - The host's program list is the factory presets (hba/host/host_programs.h), which a host cannot rename.
// - The session is the state tree with the MIDI learn table, as XML: writeSession() stores one; readSession() reads
//   back one this product wrote, as a tree, and an invalid tree for anything else. A restored session starts with no
//   Undo, Redo or A/B and no preset picked in the bank: the editor reads both on the message thread, so they are reset
//   there, at once when the host restores on it. restoreSession() leaves them alone and restores everything else
//   before it returns, as the host may save the session straight away.
// - Bypassed, an instrument plays on unheard: a key, pedal, wheel or controller moved meanwhile has moved when the
//   bypass ends, and a sequencer is still in time with the host. An effect answers processBlockBypassed() itself, with
//   the audio it passes through.
// - playedRoutes() is the matrix as the engine plays it now: the session's, with each route whose depth the host holds
//   (hba/host/depth_automation.h) at the host's amount. A bounce, a tail, a level check or a picture of the sound asks
//   for these; a preset, Undo and an edit keep the routes the session holds. Any thread.
//
// Only the bypass runs on the audio thread; it adds nothing to the product's own block but the silence.
#pragma once

#include <hba/host/host_programs.h>
#include <hba/host/midi_learn.h>
#include <hba/host/route_store.h>
#include <hba/host/session_processor.h>
#include <studio/Product.h>

namespace hba::host {

template <typename Product> class StudioProcessor : public SessionProcessor, public MidiLearnHost {
  public:
    const juce::String getName() const override { return juce::String::fromUTF8(hba::product::name); }
    juce::String getPageFileName() const override { return "HBA.xml"; }
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return true; }
    bool supportsMPE() const override {
        return requires(const Product& p) { p.mpe.on(); };
    }
    bool producesMidi() const override { return false; }
    void releaseResources() override {}

    using juce::AudioProcessor::processBlockBypassed;
    void processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override {
        bypassed_ = true;
        processBlock(buffer, midi);
        bypassed_ = false;
        buffer.clear(); // every channel: a sidechain comes in on the ones the instrument plays out of
    }

    int getNumPrograms() override { return product().programs.count(); }
    int getCurrentProgram() override { return product().programs.current(); }
    void setCurrentProgram(int index) override { product().programs.select(index); }
    const juce::String getProgramName(int index) override { return product().programs.name(index); }
    void changeProgramName(int, const juce::String&) override {}

    auto playedRoutes() const { return playedRoutes(heldDepths()); }

  protected:
    using SessionProcessor::SessionProcessor;

    void sessionRestored() final {
        if (const auto* messages = juce::MessageManager::getInstanceWithoutCreating();
            messages != nullptr && !messages->isThisTheMessageThread()) {
            newSession_.triggerAsyncUpdate();
            return;
        }
        newSession_.cancelPendingUpdate();
        startSession();
    }

    // Whether the block being played goes unheard, so what the editor is told of it is the plug-in at rest.
    bool bypassed() const noexcept { return bypassed_; }

    // The depths the host holds now and the routes with them: what a tail that is kept is worked out from.
    DepthAutomation::Held heldDepths() const {
        return const_cast<StudioProcessor&>(*this).midiLearn().depths.held(); // only reads
    }
    auto playedRoutes(const DepthAutomation::Held& held) const {
        return DepthAutomation::played(detail::routesOf(static_cast<const Product&>(*this)), held);
    }

    void writeSession(juce::ValueTree session, juce::MemoryBlock& destination) {
        midiLearn().save(session);
        if (const auto xml = session.createXml())
            copyXmlToBinary(*xml, destination);
    }

    juce::ValueTree readSession(const void* data, int size) const {
        const auto xml = sessionXml(data, size);
        if (xml == nullptr || !xml->hasTagName(static_cast<const Product&>(*this).state.state.getType()))
            return {};
        return juce::ValueTree::fromXml(*xml);
    }

  private:
    struct NewSession final : juce::AsyncUpdater {
        explicit NewSession(StudioProcessor& p) : processor(p) {}
        ~NewSession() override { cancelPendingUpdate(); }
        void handleAsyncUpdate() override { processor.startSession(); }
        StudioProcessor& processor;
    };

    Product& product() noexcept { return static_cast<Product&>(*this); }

    void startSession() {
        product().history = {};
        if constexpr (requires { product().presets.reloadFromState(); })
            product().presets.reloadFromState();
    }

    NewSession newSession_{*this};
    bool bypassed_ = false;
};

} // namespace hba::host
