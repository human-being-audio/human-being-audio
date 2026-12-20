// SPDX-License-Identifier: GPL-3.0-or-later
// The host's program list (hba/host/host_programs.h), built by hba_product_tests against each product's plug-in.
#include <catch2/catch_test_macros.hpp>
#include <hba/host/message_thread.h>
#include <hba/host/host_programs.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <studio/Product.h>

#include <algorithm>
#include <memory>
#include <string>
#include <thread>

namespace {
std::unique_ptr<juce::AudioProcessor> plugin() {
    std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
    REQUIRE(processor != nullptr);
    processor->prepareToPlay(48000.0, 512);
    return processor;
}

// What a VST3 host hears from the plug-in. A program change or a parameter edit reported after a session is loaded is
// taken by Live as the player's own edit, which overrides the track's automation.
struct HostEars final : juce::AudioProcessorListener {
    int edits = 0, gestures = 0, programReports = 0;
    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override { ++edits; }
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
        if (details.programChanged)
            ++programReports;
    }
    void audioProcessorParameterChangeGestureBegin(juce::AudioProcessor*, int) override { ++gestures; }
    void audioProcessorParameterChangeGestureEnd(juce::AudioProcessor*, int) override { ++gestures; }
};
} // namespace

TEST_CASE("The host's programs are the factory presets in programs.txt's order, and every one it picks loads",
          "[programs]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    const auto& programs = hba::product::programs;
    const int count = static_cast<int>(programs.size());
    REQUIRE(processor->getNumPrograms() == std::max(1, count));
    if (count == 0)
        SKIP("the product has no factory presets");
    for (int i = 0; i < count; ++i) {
        const std::string name(programs[static_cast<std::size_t>(i)]);
        INFO("program " << i << ", " << name);
        CHECK(processor->getProgramName(i).toStdString() == name);
        // A pick the product does not load leaves the program where it was (HostPrograms::apply).
        processor->setCurrentProgram(i);
        CHECK(processor->getCurrentProgram() == i);
    }

    // A session saved on a program comes back on it.
    const int last = count - 1;
    REQUIRE(processor->getCurrentProgram() == last);
    juce::MemoryBlock session;
    processor->getStateInformation(session);
    const auto restored = plugin();
    restored->setStateInformation(session.getData(), static_cast<int>(session.getSize()));
    CHECK(restored->getCurrentProgram() == last);
}

TEST_CASE("A session saved before programs were kept opens on its preset's program without telling the host of an edit",
          "[programs]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const int count = static_cast<int>(hba::product::programs.size());
    if (count < 2)
        SKIP("the product has fewer than two factory presets");
    const auto saver = plugin();
    const int fresh = saver->getCurrentProgram();
    const int program = fresh == count - 1 ? 0 : count - 1;
    saver->setCurrentProgram(program);
    REQUIRE(saver->getCurrentProgram() == program);
    juce::MemoryBlock saved;
    saver->getStateInformation(saved);

    // An older session: everything but the program it was on.
    const auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
    REQUIRE(xml != nullptr);
    REQUIRE(xml->hasAttribute(hba::host::kHostProgramProperty.toString()));
    xml->removeAttribute(hba::host::kHostProgramProperty.toString());
    juce::MemoryBlock older;
    juce::AudioProcessor::copyXmlToBinary(*xml, older);

    const auto restored = plugin();
    HostEars host;
    restored->addListener(&host);
    restored->setStateInformation(older.getData(), static_cast<int>(older.getSize()));
    const int reportsWhileLoading = host.programReports;
    host.edits = host.gestures = 0;
    // A VST3 host reads the program straight after the session is loaded (JUCE's setComponentState) and keeps it.
    const int readBack = restored->getCurrentProgram();
    hba::host::runMessageThread();
    restored->removeListener(&host);

    INFO("Loading a session must never report a program change or an edit to the host: Live takes one as the player's "
         "own and overrides every automated parameter. Resolve a session without a hostProgram to its preset's program "
         "before the host reads getCurrentProgram() (HostPrograms in hba/host/host_programs.h), and do not call "
         "updateHostDisplay(withProgramChanged) on the way.");
    CHECK(readBack == program);
    CHECK(restored->getCurrentProgram() == program);
    CHECK(reportsWhileLoading == 0);
    CHECK(host.programReports == 0);
    CHECK(host.edits == 0);
    CHECK(host.gestures == 0);
}

TEST_CASE("The last program pick or session restore wins before message dispatch", "[programs]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    const auto processor = plugin();
    if (processor->getNumPrograms() < 2)
        SKIP("the product has fewer than two factory presets");
    const int first = processor->getCurrentProgram();
    const int other = first == 0 ? 1 : 0;
    juce::MemoryBlock saved;
    processor->getStateInformation(saved);

    const auto restore = [&] {
        processor->setStateInformation(saved.getData(), static_cast<int>(saved.getSize()));
        REQUIRE(processor->getCurrentProgram() == first);
    };
    const auto enqueue = [&](int program) { std::thread([&] { processor->setCurrentProgram(program); }).join(); };
    enum class Last { dispatch, workerFirst, workerOther, restoreSession, direct };
    for (int queued : {first, other}) {
        for (auto last : {Last::dispatch, Last::workerFirst, Last::workerOther, Last::restoreSession, Last::direct}) {
            CAPTURE(first, other, queued, last);
            restore();
            enqueue(queued);
            int expected = first;
            switch (last) {
            case Last::dispatch:
                expected = queued;
                break;
            case Last::workerFirst:
                enqueue(first);
                break;
            case Last::workerOther:
                enqueue(other);
                expected = other;
                break;
            case Last::restoreSession:
                restore();
                break;
            case Last::direct:
                processor->setCurrentProgram(first);
                break;
            }
            const auto drained = std::make_shared<bool>(false);
            REQUIRE(juce::MessageManager::callAsync([drained] { *drained = true; }));
            REQUIRE(hba::host::runMessageThreadUntil([&] { return *drained; }));
            INFO("Discard earlier queued picks, even when the final request reselects the current program.");
            CHECK(processor->getCurrentProgram() == expected);
        }
    }
}
