// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace hba::host {

class SessionProcessor : public juce::AudioProcessor {
  public:
    virtual bool restoreSession(const void* data, int size) = 0;

    void setStateInformation(const void* data, int size) final {
        if (restoreSession(data, size))
            sessionRestored();
    }

  protected:
    using juce::AudioProcessor::AudioProcessor;

    // Once a session has loaded, on the thread the host loaded it on.
    virtual void sessionRestored() {}

    static std::unique_ptr<juce::XmlElement> sessionXml(const void* data, int size) {
        if (!data || size <= 8 ||
            juce::ByteOrder::littleEndianInt(static_cast<const char*>(data) + 4) > static_cast<unsigned>(size - 8))
            return {};
        return getXmlFromBinary(data, size);
    }
};

} // namespace hba::host
