// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "Bouncer.h"

#include <hba/host/preset_bank.h>

namespace sb {

juce::File Bouncer::directory() { return hba::host::studioUserDirectory("Strike Body", "One-Shots"); }

Bouncer::Bouncer()
    : worker_("Strike Body bounce", [](const OneShotRequest& req, const hba::host::RenderCancel& cancel) {
          return renderOneShot(req, [&cancel] { return cancel.requested(); });
      }) {}

bool Bouncer::start(const OneShotRequest& request, const juce::String& presetName, std::uint64_t key) {
    const std::string stem = keyTaggedStem(presetName.isEmpty() ? std::string("Strike Body") : presetName.toStdString(),
                                           request.params.real(ParamId::bodyHz));
    const auto safe = juce::File::createLegalFileName(juce::String(stem));
    const auto name = safe + "_" + juce::Time::getCurrentTime().formatted("%Y%m%d-%H%M%S") + ".wav";
    OneShotRequest req = request;
    req.oversampling = 8;
    req.normalizePeak = true;
    if (!worker_.start(req, directory_.getChildFile(name), juce::roundToInt(req.sampleRate)))
        return false;
    key_ = key;
    return true;
}

} // namespace sb
