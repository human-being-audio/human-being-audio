// SPDX-License-Identifier: AGPL-3.0-or-later
#include "StateStore.h"

#include "dt/preset.h"

#include <algorithm>
#include <cmath>

namespace dt {

namespace {
const juce::Identifier kBundleProp{"DatumStateJson"};
const juce::Identifier kRoutesProp{"DatumRoutesJson"};
const juce::Identifier kCurvesProp{"DatumModCurvesJson"};
const juce::Identifier kNamesProp{"DatumMacroNamesJson"};
const juce::Identifier kParamType{"PARAM"};
const juce::Identifier kIdProp{"id"};
const juce::Identifier kValueProp{"value"};

std::string text(const juce::ValueTree& tree, const juce::Identifier& prop) {
    return tree.getProperty(prop).toString().toStdString();
}

juce::ValueTree findParamNode(juce::ValueTree& session, std::string_view key) {
    for (int i = 0; i < session.getNumChildren(); ++i) {
        auto child = session.getChild(i);
        if (child.hasType(kParamType) && child.getProperty(kIdProp).toString() == juce::String(std::string(key)))
            return child;
    }
    return {};
}
} // namespace

StateStore::StateStore(juce::AudioProcessorValueTreeState& state) : state_(state) {
    writeToTree(mailbox_.get());
    setMacroNames(macroNames_);
}

void StateStore::setPitchCurve(hba::dsp::EnvelopeCurve c) {
    hba::dsp::sanitizeEnvelope(c);
    auto cur = mailbox_.get();
    cur.pitchCurve = c;
    mailbox_.set(cur);
    writeToTree(cur);
}

void StateStore::setAmpCurve(hba::dsp::EnvelopeCurve c) {
    hba::dsp::sanitizeEnvelope(c);
    auto cur = mailbox_.get();
    cur.ampCurve = c;
    mailbox_.set(cur);
    writeToTree(cur);
}

void StateStore::setPattern(ComposePattern p) {
    sanitizePattern(p);
    auto cur = mailbox_.get();
    cur.pattern = p;
    mailbox_.set(cur);
    writeToTree(cur);
}

void StateStore::setRoutes(const ModRoutes& routes) {
    auto cur = mailbox_.get();
    cur.routes = routes;
    mailbox_.set(cur);
    writeToTree(cur);
}

void StateStore::setModCurves(const ModCurves& curves) {
    auto cur = mailbox_.get();
    cur.curves = curves;
    mailbox_.set(cur);
    writeToTree(cur);
}

void StateStore::setAll(AudioStateBundle bundle) {
    hba::dsp::sanitizeEnvelope(bundle.pitchCurve);
    hba::dsp::sanitizeEnvelope(bundle.ampCurve);
    sanitizePattern(bundle.pattern);
    mailbox_.set(bundle);
    writeToTree(bundle);
}

void StateStore::setMacroNames(const MacroNames& names) {
    macroNames_ = names;
    state_.state.setProperty(kNamesProp, juce::String(serializeMacroNames(names)), nullptr);
}

void StateStore::writeToTree(const AudioStateBundle& bundle) {
    Preset wrapper;
    wrapper.pitchCurve = bundle.pitchCurve;
    wrapper.ampCurve = bundle.ampCurve;
    wrapper.pattern = bundle.pattern;
    wrapper.routes = bundle.routes;
    wrapper.curves = bundle.curves;
    state_.state.setProperty(kBundleProp, juce::String(serializePreset(wrapper)), nullptr);
    state_.state.setProperty(kRoutesProp, juce::String(serializeRoutes(bundle.routes)), nullptr);
    state_.state.setProperty(kCurvesProp, juce::String(serializeModCurves(bundle.curves)), nullptr);
}

void StateStore::reloadFromState() {
    const auto& tree = state_.state;
    AudioStateBundle next;
    if (tree.hasProperty(kBundleProp)) {
        if (auto parsed = parsePreset(text(tree, kBundleProp))) {
            next.pitchCurve = parsed->pitchCurve;
            next.ampCurve = parsed->ampCurve;
            next.pattern = parsed->pattern;
        }
    }
    if (tree.hasProperty(kRoutesProp))
        next.routes = parseRoutes(text(tree, kRoutesProp));
    if (tree.hasProperty(kCurvesProp))
        if (const auto curves = parseModCurves(text(tree, kCurvesProp)))
            next.curves = *curves;
    mailbox_.set(next);
    MacroNames names = defaultMacroNames();
    if (tree.hasProperty(kNamesProp))
        if (const auto parsed = parseMacroNames(text(tree, kNamesProp)))
            names = *parsed;
    macroNames_ = names;
}

bool StateStore::migrateLegacySession(juce::ValueTree& session) {
    if (session.hasProperty(kRoutesProp))
        return false;
    // Each 1.x value read in its 1.x range, carried to 2.0's meaning and clamped to 2.0's range.
    const auto carry = [&session](std::string_view key, float lo, float hi, float scale) {
        auto node = findParamNode(session, key);
        if (!node.isValid())
            return;
        const float old = static_cast<float>(node.getProperty(kValueProp));
        if (!std::isfinite(old))
            return;
        const auto id = findParam(key);
        node.setProperty(kValueProp, clampParam(spec(*id), std::clamp(old, lo, hi) * scale), nullptr);
    };
    carry("beaterTone", 250.0f, 12000.0f, legacy::kBeaterFullVelocity);
    carry("noiseHz", 400.0f, 14000.0f, legacy::kNoiseFullVelocity);
    carry("fmDecayMs", 2.0f, 65.0f, legacy::kDecayToT60);
    carry("noiseDecayMs", 3.0f, 120.0f, legacy::kDecayToT60);
    float velToPunch = kDefaultVelToPunch;
    if (auto node = findParamNode(session, "velToPunch"); node.isValid()) {
        const float v = static_cast<float>(node.getProperty(kValueProp));
        if (std::isfinite(v))
            velToPunch = std::clamp(v, 0.0f, 1.0f);
        session.removeChild(node, nullptr);
    }
    session.setProperty(kRoutesProp, juce::String(serializeRoutes(defaultRoutes(velToPunch))), nullptr);
    return true;
}

} // namespace dt
