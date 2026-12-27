// SPDX-License-Identifier: GPL-3.0-or-later
// The sessions a release must still open (factory/release/fixtures), built by hba_product_tests for each product that
// has one: <product>.vststate restores what parameters.json expects of it, and each earlier release's
// <product>-<version>.vststate what earlier.json expects. verify_recall.py opens the same sessions in the installed
// VST3 and Audio Unit when the product is released; this opens them on every change, as JUCE's VST3 wrapper hands a
// session to the processor.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hba/host/message_thread.h>
#include <hba/host/recall_fixture.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <studio/Product.h>

#include <memory>
#include <string_view>
#include <vector>

namespace {

// The name verify_recall.py reads a parameter by: pedalboard's, as test_recall.py writes it.
juce::String pythonName(const juce::String& name) {
    juce::String out;
    bool gap = false;
    for (const auto c : name.toLowerCase()) {
        if (juce::CharacterFunctions::isLetterOrDigit(c) && c < 128) {
            if (gap && out.isNotEmpty())
                out << '_';
            out << juce::String::charToString(c);
            gap = false;
        } else {
            gap = true;
        }
    }
    return out;
}

juce::AudioProcessorParameter* parameterNamed(juce::AudioProcessor& processor, const juce::String& key) {
    std::vector<juce::AudioProcessorParameter*> named, byId;
    for (auto* parameter : processor.getParameters()) {
        if (pythonName(parameter->getName(1024)) == key)
            named.push_back(parameter);
        if (const auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(parameter);
            withId != nullptr && withId->paramID == key)
            byId.push_back(parameter);
    }
    const auto& found = named.empty() ? byId : named;
    INFO(found.size() << " parameters answer to it");
    REQUIRE(found.size() == 1);
    return found.front();
}

struct Session {
    juce::String name;
    juce::var expected;
};

std::vector<Session> sessions() {
    const char* const product = hba::product::slug;
    std::vector<Session> found{{product, juce::JSON::parse(hba::host::recallFixture("parameters.json"))[product]}};
    const auto earlier = juce::JSON::parse(hba::host::recallFixture("earlier.json"))[product];
    if (const auto* versions = earlier.getDynamicObject())
        for (const auto& [version, expected] : versions->getProperties())
            found.push_back({juce::String(product) + "-" + version.toString(), expected});
    return found;
}
} // namespace

TEST_CASE("Every session the release must still open restores the values factory/release/fixtures expects",
          "[recall]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    for (const auto& session : sessions()) {
        INFO(session.name << ".vststate");
        const auto* expected = session.expected.getDynamicObject();
        REQUIRE(expected != nullptr);
        REQUIRE(!expected->getProperties().isEmpty());
        const std::unique_ptr<juce::AudioProcessor> processor(createPluginFilter());
        hba::host::openFixture(*processor, hba::host::recallFixture(session.name + ".vststate"));
        // What the processor does once the host lets the message thread run must not undo the session.
        hba::host::runMessageThread();
        for (const auto& [key, value] : expected->getProperties()) {
            INFO(key.toString());
            const auto* parameter = parameterNamed(*processor, key.toString());
            CHECK_THAT(parameter->getValue(), Catch::Matchers::WithinAbs(static_cast<double>(value), 1.0e-6));
        }
    }
}
