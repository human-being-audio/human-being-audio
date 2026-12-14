// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// A session in factory/release/fixtures, as the plug-in is handed it.

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string_view>

namespace hba::host {

// A session in factory/release/fixtures: "<product>.vststate", or "<product>-<version>.vststate" for an earlier
// release.
inline juce::File recallFixture(const juce::String& name) { return juce::File(HBA_RECALL_FIXTURES).getChildFile(name); }

// The plug-in's own state as the VST3 wrapper passes it on (juce_audio_plugin_client_VST3.cpp, setStateInformation):
// the host session's IComponent, less the private data the wrapper keeps for itself at its end.
inline juce::MemoryBlock fixtureComponentState(const juce::File& file) {
    juce::MemoryBlock session;
    REQUIRE(file.loadFileAsData(session));
    const auto xml = juce::AudioProcessor::getXmlFromBinary(session.getData(), static_cast<int>(session.getSize()));
    REQUIRE(xml != nullptr);
    juce::MemoryBlock component;
    REQUIRE(component.fromBase64Encoding(xml->getChildElementAllSubText("IComponent", {})));
    static constexpr std::string_view kPrivate = "JUCEPrivateData";
    const auto* bytes = static_cast<const char*>(component.getData());
    const auto size = component.getSize();
    if (size >= kPrivate.size() + 2 * sizeof(std::uint64_t) &&
        std::string_view(bytes + size - kPrivate.size(), kPrivate.size()) == kPrivate) {
        std::uint64_t privateSize = 0;
        std::memcpy(&privateSize, bytes + size - kPrivate.size() - sizeof privateSize, sizeof privateSize);
        privateSize = juce::ByteOrder::swapIfBigEndian(privateSize);
        REQUIRE(privateSize <= size - kPrivate.size() - 2 * sizeof privateSize);
        component.setSize(size - kPrivate.size() - 2 * sizeof privateSize - privateSize);
    }
    return component;
}

// The session in `file` as XML, to open changed with openSession.
inline std::unique_ptr<juce::XmlElement> fixtureXml(const juce::File& file) {
    const auto state = fixtureComponentState(file);
    auto xml = juce::AudioProcessor::getXmlFromBinary(state.getData(), static_cast<int>(state.getSize()));
    REQUIRE(xml != nullptr);
    return xml;
}

inline void openSession(juce::AudioProcessor& processor, const juce::XmlElement& session) {
    juce::MemoryBlock state;
    juce::AudioProcessor::copyXmlToBinary(session, state);
    processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
}

// The PARAM ids the processor's next save carries that start with `prefix`.
inline juce::StringArray savedParamsStartingWith(juce::AudioProcessor& processor, const juce::String& prefix) {
    juce::MemoryBlock saved;
    processor.getStateInformation(saved);
    const auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
    REQUIRE(xml != nullptr);
    juce::StringArray ids;
    for (const auto* child : xml->getChildIterator())
        if (const auto id = child->getStringAttribute("id"); id.startsWith(prefix))
            ids.add(id);
    return ids;
}

// What `processor` saves next, as a release that kept the old lanes beside what it converted them to saved it: the
// `lane` rows of the session in `file` put back.
inline std::unique_ptr<juce::XmlElement> savedWithLegacyLanes(juce::AudioProcessor& processor, const juce::File& file) {
    juce::MemoryBlock saved;
    processor.getStateInformation(saved);
    auto xml = juce::AudioProcessor::getXmlFromBinary(saved.getData(), static_cast<int>(saved.getSize()));
    REQUIRE(xml != nullptr);
    const auto old = fixtureXml(file);
    for (const auto* child : old->getChildIterator())
        if (child->getStringAttribute("id").startsWith("lane"))
            xml->addChildElement(new juce::XmlElement(*child));
    return xml;
}

// Opens `file` in `processor` as a host would.
inline void openFixture(juce::AudioProcessor& processor, const juce::File& file) {
    const auto state = fixtureComponentState(file);
    processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
}

} // namespace hba::host
