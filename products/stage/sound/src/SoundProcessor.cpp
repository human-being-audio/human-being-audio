// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "SoundProcessor.h"

#include <embedded/st_brand.h>

#include <hba/host/host_transport.h>
#include <hba/host/studio_text.h>
#include <hba/ui/theme.h>

#include "st/engine.h"

namespace st {

namespace {

// The mark, what it does, and whether the Screen hears it. In JUCE alone: with nothing to set there is no surface to
// play, and a Visage view here would load a second copy of Stage's own classes into the host.
class SoundEditor final : public juce::AudioProcessorEditor, private juce::Timer {
  public:
    explicit SoundEditor(SoundProcessor& processor)
        : AudioProcessorEditor(processor), processor_(processor),
          tile_(juce::Drawable::createFromImageData(ui::brand::stage_tile_svg.data,
                                                    static_cast<std::size_t>(ui::brand::stage_tile_svg.size))),
          connected_(processor.screenConnected()) {
        setTitle("Stage Sound");
        setDescription("Passes the song through and sends it to the Stage Screen.");
        setSize(420, 132);
        startTimerHz(4);
    }
    ~SoundEditor() override { stopTimer(); }

    void paint(juce::Graphics& g) override {
        g.fillAll(juce::Colour(0xff09090b));
        if (tile_ != nullptr)
            tile_->drawWithin(g, juce::Rectangle<float>(24.0f, 30.0f, 72.0f, 72.0f), juce::RectanglePlacement::centred,
                              1.0f);
        line(g, hba::ui::fonts::Inter_Medium_ttf, 17.0f, 38.0f, 0.96f, "Stage Sound");
        line(g, hba::ui::fonts::Inter_Regular_ttf, 12.5f, 60.0f, 0.66f, "Passes the song through untouched.");
        line(g, hba::ui::fonts::Inter_Medium_ttf, 12.5f, 82.0f, connected_ ? 0.96f : 0.66f,
             connected_ ? "The Stage Screen hears it." : "Open Stage Screen to use it.");
    }

  private:
    static void line(juce::Graphics& g, const visage::EmbeddedFile& file, float points, float y, float alpha,
                     const juce::String& text) {
        const auto font = hba::host::studioFont(file, points);
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(font, text, 116.0f, y + points * 0.8f);
        g.setColour(juce::Colour(0xfff3f1ec).withAlpha(alpha));
        hba::host::drawStudioText(g, glyphs, font, text);
    }

    void timerCallback() override {
        if (const bool now = processor_.screenConnected(); now != connected_) {
            connected_ = now;
            repaint();
        }
    }

    SoundProcessor& processor_;
    std::unique_ptr<juce::Drawable> tile_;
    bool connected_;
};

} // namespace

SoundProcessor::SoundProcessor(const juce::File& hub)
    : SessionProcessor(BusesProperties()
                           .withInput("Input", juce::AudioChannelSet::stereo(), true)
                           .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      link_(*wire_, hub) {
    link_.setRole(kSongRole);
}

void SoundProcessor::prepareToPlay(double sampleRate, int) {
    sampleRate_ = sampleRate > 8000.0 ? sampleRate : 48000.0;
    ear_.prepare(sampleRate_);
    link_.setSampleRate(sampleRate_);
}

bool SoundProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (in == mono || in == stereo) && (out == in || out == stereo);
}

void SoundProcessor::passThrough(juce::AudioBuffer<float>& buffer) const noexcept {
    for (int ch = getMainBusNumInputChannels(); ch < getMainBusNumOutputChannels(); ++ch)
        buffer.copyFrom(ch, 0, buffer, 0, 0, buffer.getNumSamples());
}

void SoundProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) { passThrough(buffer); }

void SoundProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
    const juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0 || getMainBusNumInputChannels() < 1)
        return;
    passThrough(buffer);
    const float* left = buffer.getReadPointer(0);
    const float* right = buffer.getReadPointer(getMainBusNumInputChannels() > 1 ? 1 : 0);
    Transport transport;
    hba::host::readClockTransport(getPlayHead(), transport);
    ear_.listen({}, left, right, numSamples);
    sender_.begin(getPlayHead(), sampleRate_, left, right, numSamples);
    sender_.setTransport(transport.bpm, transport.ppq, transport.playing);
    TelemetrySnapshot played{};
    played.heard = ear_.heard();
    for (int k = 0; k < kKnobCount; ++k)
        played.played[static_cast<std::size_t>(knobParam(k))] = spec(knobParam(k)).def;
    sender_.send(played);
}

void SoundProcessor::getStateInformation(juce::MemoryBlock& destination) {
    copyXmlToBinary(juce::XmlElement("StageSound"), destination);
}

juce::AudioProcessorEditor* SoundProcessor::createEditor() { return new SoundEditor(*this); }

} // namespace st
