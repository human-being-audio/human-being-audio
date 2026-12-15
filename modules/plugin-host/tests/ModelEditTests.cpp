// SPDX-License-Identifier: GPL-3.0-or-later
// What a session keeps beside the parameters (hba/host/route_store.h, curve_store.h), built by hba_product_tests
// against each product's plug-in: a matrix route, a Motion curve and a macro's name, set through the editor's model,
// come back in a new instance.
#include <hba/host/model_edits.h>
#include <hba/host/plugin_editor.h>

#include <catch2/catch_test_macros.hpp>
#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>

namespace {
struct Opened {
    std::unique_ptr<juce::AudioProcessor> processor{createPluginFilter()};
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    hba::kit::Model* model = nullptr;

    explicit Opened(const juce::MemoryBlock* session = nullptr) {
        REQUIRE(processor != nullptr);
        processor->prepareToPlay(48000.0, 512);
        if (session != nullptr)
            processor->setStateInformation(session->getData(), static_cast<int>(session->getSize()));
        editor.reset(processor->createEditorAndMakeActive());
        auto* host = dynamic_cast<hba::host::KitModelHost*>(editor.get());
        INFO("The editor is not an hba::host::StudioPluginEditor over a kit model, so this test cannot reach the model "
             "it draws.");
        REQUIRE(host != nullptr);
        model = host->kitModel();
        REQUIRE(model != nullptr);
    }
};
} // namespace

TEST_CASE("A route, a Motion curve and a macro's name set in the editor come back with the session",
          "[formats][state]") {
    const juce::ScopedJuceInitialiser_GUI gui;
    juce::MemoryBlock session;
    hba::host::ModelEdits edits;
    {
        const Opened before;
        edits = hba::host::editModel(*before.model);
        if (edits.slot < 0 && edits.curve < 0 && edits.macro < 0)
            SKIP("the product has no matrix, Motion curves or macros");
        for (const auto& edit : hba::host::missingEdits(*before.model, edits)) {
            INFO("The model did not take " << edit << " as the editor sets it (hba/host/model_edits.h)");
            CHECK(edit.empty());
        }
        before.processor->getStateInformation(session);
    }
    const Opened after(&session);
    for (const auto& edit : hba::host::missingEdits(*after.model, edits)) {
        INFO(edit << " did not come back with the session: keep it in the state tree (hba::host::RouteStore, "
                     "CurveStore) and read it back in setStateInformation");
        CHECK(edit.empty());
    }
}
