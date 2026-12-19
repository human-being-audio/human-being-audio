// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#pragma once
#include "Compose.h"
#include "Find.h"
#include "Processor.h"
#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

namespace afterbar::test {
using Json = nlohmann::json;

struct Ask {
    Mode mode;
    int bars;
    bool drums;
    std::string direction;
    operator Plan() const { return {mode, bars, drums}; }
};

inline std::string request(const Clip& a, const Clip& b, const Ask& plan) {
    Song s;
    s.mode = plan.mode;
    s.focus = plan.drums ? 0 : 1;
    s.bars = plan.bars;
    s.brief = plan.direction;
    if (a.bars)
        s.lanes[size_t(a.drums ? 0 : s.focus)].a = std::make_shared<Clip>(a);
    if (b.bars)
        s.lane().b = std::make_shared<Clip>(b);
    return proposal(s, false).body;
}

inline std::string reply(std::string text) {
    Json value = Json::parse(
        R"({"status":"completed","output":[{"type":"reasoning"},{"type":"message","content":[{"type":"output_text"}]}]})");
    value["output"][1]["content"][0]["text"] = text;
    return value.dump();
}

struct Transport : juce::AudioPlayHead {
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};

using Window = std::unique_ptr<juce::AudioProcessorEditor>;
inline void picture(juce::Component& window, juce::String name) {
    auto img = window.createComponentSnapshot(window.getLocalBounds());
    juce::MemoryOutputStream png;
    REQUIRE(juce::PNGImageFormat().writeImageToStream(img, png));
    REQUIRE(juce::File::getCurrentWorkingDirectory()
                .getChildFile(name + ".png")
                .replaceWithData(png.getData(), png.getDataSize()));
}
template <typename T = juce::Button> T& control(juce::Component& root, const char* id) {
    INFO(id);
    auto* c = dynamic_cast<T*>(test::byId(root, id));
    REQUIRE(c);
    REQUIRE(c->isVisible());
    REQUIRE(c->isEnabled());
    return *c;
}
template <class Ready> void untilUI(Ready ready) {
    auto end = juce::Time::getMillisecondCounterHiRes() / 1000. + 1.;
    while (!ready() && juce::Time::getMillisecondCounterHiRes() / 1000. < end)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    REQUIRE(ready());
}
struct Session {
    Transport head;
    Processor p;
    juce::AudioBuffer<float> buffer{2, 480};
    Window window;
    Session(Song song = {}) {
        head.info.setBpm(120.);
        head.info.setTimeSignature(juce::AudioPlayHead::TimeSignature{4, 4});
        head.info.setPpqPositionOfLastBarStart(0.);
        head.info.setPpqPosition(0.);
        head.info.setIsPlaying(false);
        p.setPlayHead(&head);
        p.prepareToPlay(48000, 480);
        p.book.restore(song);
        open();
    }
    void open() {
        window.reset();
        window.reset(p.createEditor());
        window->setSize(1192, 820);
        window->setVisible(true);
    }
    void play(int begin, int end, bool audio, bool midi, bool silence = false) {
        head.info.setIsPlaying(true);
        for (int i = begin; i < end; ++i) {
            head.info.setPpqPosition(i / 50.);
            head.info.setPpqPositionOfLastBarStart(i / 200 * 4.);
            juce::MidiBuffer events;
            buffer.clear();
            if (audio && !silence)
                for (int j = 0; j < 480; ++j) {
                    double t = (i * 480 + j) / 48000.;
                    double a = .70 * std::exp(-5. * std::fmod(t, .25)) + .07;
                    buffer.setSample(0, j, float(a * std::sin(t * 1382.3)));
                    buffer.setSample(1, j, float(a * .72 * std::cos(t * 1727.9)));
                }
            if (midi && !silence) {
                if (i % 25 == 0) {
                    events.addEvent(
                        juce::MidiMessage::noteOn(2, 57 + (i / 25 * 7) % 12, juce::uint8(58 + i / 25 % 3 * 22)), 100);
                    events.addEvent(juce::MidiMessage::pitchWheel(2, 8800), 200);
                }
                if (i % 25 == 18)
                    events.addEvent(juce::MidiMessage::noteOff(2, 57 + (i / 25 * 7) % 12), 0);
            }
            p.processBlock(buffer, events);
        }
    }
};
} // namespace afterbar::test
