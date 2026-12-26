// SPDX-License-Identifier: GPL-3.0-or-later
#include <juce_audio_processors/juce_audio_processors.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
using Processor = juce::AudioProcessor;
using Parameter = juce::AudioProcessorParameter;

void require(bool ok, const char* reason) {
    if (!ok)
        throw std::runtime_error(reason);
}

std::unique_ptr<Processor> instance() {
    Processor::setTypeOfNextNewPlugin(Processor::wrapperType_AAX);
    return std::unique_ptr<Processor>(createPluginFilter());
}

std::vector<Parameter*> controls(Processor& processor) {
    juce::StringArray ids{"macro1", "macro2"};
    if (processor.getName() == "Afterbar")
        ids = {"audition"};
    if (processor.getName() == "Livecut Redux")
        ids = {"activity", "grainActivity", "sliceAttack", "transientAttack", "rollCurve", "sliceCurve", "tapeCurve"};
    if (processor.getName() == "Peak Mantle")
        ids = {"limRelease", "ottRelease"};
    const juce::StringArray editorOnly{"grainActivity", "transientAttack", "sliceCurve", "tapeCurve"};
    std::vector<Parameter*> result;
    for (const auto& id : ids) {
        Parameter* match = nullptr;
        for (auto* param : processor.getParameters()) {
            auto* named = dynamic_cast<juce::AudioProcessorParameterWithID*>(param);
            if (named && named->paramID == id) {
                require(!match, "duplicate control");
                match = named;
            }
        }
        require(match && match->isAutomatable() != editorOnly.contains(id), "missing control or wrong automation flag");
        result.push_back(match);
    }
    return result;
}

void ramp(const std::vector<Parameter*>& params, int step) {
    std::vector<float> values;
    for (auto* p : params)
        values.push_back(p->getValue());
    for (size_t i = 0; i < params.size(); ++i) {
        auto* p = params[i];
        const float value = static_cast<float>((step + 5 * i) % 33) / 32;
        if (p->isAutomatable()) {
            p->beginChangeGesture();
            p->setValueNotifyingHost(value);
            p->endChangeGesture();
        } else {
            p->setValue(value);
        }
        values[i] = p->getValue();
        require(std::isfinite(values[i]) && ((value != 0 && value != 1) || std::abs(values[i] - value) < 1.0e-5f),
                "automation endpoint mismatch");
        for (size_t j = 0; j < params.size(); ++j)
            require(params[j]->getValue() == values[j], "coupled automation");
    }
}

float signal(int n, int channel) {
    if (n < 0 || n >= 4096)
        return 0;
    if (!n)
        return channel ? -0.4f : 0.5f;
    return 0.1f * std::sin(static_cast<float>(n) * (channel ? 0.073f : 0.031f));
}

void editors() {
    auto first = instance();
    auto second = instance();
    for (auto* p : {first.get(), second.get()}) {
        p->setRateAndBufferSizeDetails(48000, 256);
        p->prepareToPlay(48000, 256);
    }
    std::atomic<int> blocks{};
    std::atomic<bool> finite{true};
    std::atomic<bool> stop{};
    auto run = [&] {
        juce::AudioBuffer<float> audio(2, 256);
        juce::MidiBuffer midi;
        while (!stop.load()) {
            for (auto* p : {first.get(), second.get()}) {
                audio.clear();
                midi.clear();
                if (JucePlugin_IsSynth && blocks % 32 == 0)
                    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 0.7f), 0);
                if (JucePlugin_IsSynth && blocks % 32 == 16)
                    midi.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
                if (!JucePlugin_IsSynth)
                    audio.setSample(0, 0, 0.25f);
                const juce::ScopedLock lock(p->getCallbackLock());
                p->processBlock(audio, midi);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < audio.getNumSamples(); ++i)
                        if (!std::isfinite(audio.getSample(ch, i)))
                            finite.store(false);
            }
            ++blocks;
            juce::Thread::sleep(5);
        }
    };
    std::thread worker(run);
    juce::ScopeGuard join{[&] {
        stop.store(true);
        worker.join();
        first->releaseResources();
        second->releaseResources();
    }};
    std::unique_ptr<juce::AudioProcessorEditor> held(second->createEditorAndMakeActive());
    require(held != nullptr, "missing second editor");
    juce::ScopeGuard closeHeld{[&] { second->editorBeingDeleted(held.get()); }};
    for (int n = 0; n < 3; ++n) {
        std::unique_ptr<juce::AudioProcessorEditor> editor(first->createEditorAndMakeActive());
        require(editor != nullptr, "missing editor");
        juce::ScopeGuard close{[&] { first->editorBeingDeleted(editor.get()); }};
        const auto size = editor->getLocalBounds();
        require(!size.isEmpty(), "empty editor");
        editor->setSize(size.getWidth() * 3 / 4, size.getHeight() * 3 / 4);
        if (first->getNumPrograms() > 1)
            first->setCurrentProgram((n + 1) % first->getNumPrograms());
        editor->setSize(size.getWidth(), size.getHeight());
        const int before = blocks;
        for (int attempt = 0; attempt < 200 && blocks == before; ++attempt)
            juce::Thread::sleep(5);
        require(blocks > before && finite, "audio stalled or nonfinite during editor changes");
    }
}

enum class Mode { realtime, offline, bypass, transition };

void render(int rate, int block, int inputs, int outputs, int key, Mode mode) {
    const bool bypass = mode == Mode::bypass;
    const bool offline = mode == Mode::offline;
    auto p = instance();
    auto layout = p->getBusesLayout();
    auto channels = juce::AudioChannelSet::canonicalChannelSet;
    if (!layout.inputBuses.isEmpty())
        layout.inputBuses.set(0, channels(inputs));
    if (layout.inputBuses.size() > 1)
        layout.inputBuses.set(1, channels(key));
    layout.outputBuses.set(0, channels(outputs));
    for (int b = 1; b < layout.outputBuses.size(); ++b)
        layout.outputBuses.set(b, juce::AudioChannelSet::disabled());
    require(p->setBusesLayout(layout), "rejected layout");
    p->setNonRealtime(offline);
    p->setRateAndBufferSizeDetails(rate, block);
    p->prepareToPlay(rate, block);
    const int latency = p->getLatencySamples();
    require(latency >= 0 && latency < rate * 10, "invalid latency");
    auto params = controls(*p);
    juce::AudioBuffer<float> audio(std::max(inputs + key, outputs), block);
    juce::MidiBuffer midi;
    float peak = 0, residual = 0, tail = 0;
    for (int n = 0; n < latency + 4096 + rate / 2; n += block) {
        audio.clear();
        midi.clear();
        if (JucePlugin_IsSynth && !n)
            for (int note : {36, 60})
                midi.addEvent(juce::MidiMessage::noteOn(1, note, 0.8f), 0);
        if (JucePlugin_IsSynth && n == 4096)
            for (int note : {36, 60})
                midi.addEvent(juce::MidiMessage::noteOff(1, note), 0);
        for (int ch = 0; ch < inputs + key; ++ch)
            for (int i = 0; i < block; ++i)
                audio.setSample(ch, i, signal(n + i - (ch >= inputs ? 1024 : 0), ch));
        if (bypass || (mode == Mode::transition && n >= 1024 && n < 3072))
            p->processBlockBypassed(audio, midi);
        else {
            if (n < 4096)
                ramp(params, n / block * (block == 512 ? 5 : 1));
            p->processBlock(audio, midi);
        }
        for (int ch = 0; ch < outputs; ++ch)
            for (int i = 0; i < block; ++i) {
                float sample = audio.getSample(ch, i);
                require(std::isfinite(sample), "nonfinite output");
                peak = std::max(peak, std::abs(sample));
                if (n + i >= latency + 4096)
                    tail = std::max(tail, std::abs(sample));
                if (bypass)
                    residual = std::max(residual, std::abs(sample - signal(n + i - latency, ch % inputs)));
            }
    }
    p->releaseResources();
    std::cout << p->getName() << ',' << rate << ',' << block << ',' << inputs << ',' << outputs << ',' << key << ','
              << bypass << ',' << offline << ',' << (mode == Mode::transition) << ',' << latency << ',' << peak << ','
              << tail << ',' << residual << std::endl;
    require(peak > 0 || p->getName() == "Kindred", "unexpected silence");
    require(residual < 1.0e-6f, "bypass or latency mismatch");
}
} // namespace

int main() {
    juce::ScopedJuceInitialiser_GUI gui;
    try {
        editors();
        auto p = instance();
        const bool synth = JucePlugin_IsSynth;
        std::cout << "product,rate,block,in,out,key,bypass,offline,transition,latency,peak,tail,residual\n";
        for (int rate : {44100, 48000, 96000})
            for (int block : {64, 512}) {
                if (synth) {
                    const bool sidechain = p->getBusCount(true) > 0;
                    for (int in = sidechain ? 1 : 0; in <= (sidechain ? 2 : 0); ++in)
                        for (int out = p->getName() == "Kindred" ? 2 : 1; out <= 2; ++out)
                            render(rate, block, in, out, 0, Mode::realtime);
                    continue;
                }
                require(p->getBusCount(true) >= 1, "missing effect input");
                for (int in : {1, 2})
                    for (int out = in; out <= 2; ++out)
                        for (int key = 0; key < p->getBusCount(true); ++key)
                            for (auto mode : {Mode::bypass, Mode::realtime, Mode::offline, Mode::transition})
                                render(rate, block, in, out, key, mode);
            }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
