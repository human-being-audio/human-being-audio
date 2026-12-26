// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <hba/dsp/crossover.h>
#include <hba/dsp/limiter.h>
#include <hba/dsp/nonblocking.h>

#include "engine/EngineSettings.h"
#include "engine/Primitives.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cmath>

namespace livecut
{
// Global Sub-Anchor LR4 crossover (mono dry sub passthrough below subAnchorHz),
// linear wet/dry, output trim (smoothed 20 ms), and optional zero-latency C^2-smooth
// linked stereo safety limiter (identity <= -1.1 dBFS, asymptotes strictly under 0 dBFS).
class OutputMixer
{
public:
  void prepare(double newSampleRate, float wet, float trimDb, float subAnchorHz = 0.0f, bool limiterOn = false) {
      sampleRate = std::max(newSampleRate, 1.0);
      mix.reset(sampleRate, 0.02);
      gain.reset(sampleRate, 0.02);
      subMix.reset(sampleRate, 0.01);
      mix.setCurrentAndTargetValue(wet);
      gain.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(trimDb));
      for (auto& s : drySplit)
          s.reset();
      for (auto& s : wetSplit)
          s.reset();
      cachedSubHz = -1.0f;
      cachedWet = -1.0f;
      cachedTrimDb = -999.0f;
      targetsInitialized = false;
      setTargets(wet, trimDb, subAnchorHz, limiterOn);
      anchoring = anchorOn && wet > 0.0f;
      subMix.setCurrentAndTargetValue(anchoring ? 1.0f : 0.0f);
      resetGainReductionMeter();
  }

  void setTargets(float wet, float trimDb, float subAnchorHz = 0.0f, bool limiterOn = false) noexcept HBA_NONBLOCKING {
      limiterEnabled = limiterOn;
      if (!targetsInitialized || wet != cachedWet) {
          cachedWet = wet;
          mix.setTargetValue(wet);
      }
      if (!targetsInitialized || trimDb != cachedTrimDb) {
          cachedTrimDb = trimDb;
          gain.setTargetValue(juce::Decibels::decibelsToGain(trimDb));
      }
      anchorOn = static_cast<double>(subAnchorHz) >= engine::kSubAnchorOnHz;
      if (anchorOn) {
          const float clamped = std::clamp(subAnchorHz, static_cast<float>(engine::kSubAnchorOnHz),
                                           static_cast<float>(engine::kSubAnchorMaxHz));
          if (std::abs(clamped - cachedSubHz) > 0.05f) {
              cachedSubHz = clamped;
              subCoefs = hba::dsp::butterworth(static_cast<double>(clamped), sampleRate);
          }
      }
      targetsInitialized = true;
  }

  void process(float dryLeft, float dryRight, float& left, float& right) noexcept HBA_NONBLOCKING {
      const auto wet = mix.getNextValue();
      const auto outputGain = gain.getNextValue();
      // At Mix 0 there are no cuts to anchor, and the output is the input itself.
      if (const bool wanted = anchorOn && wet > 0.0f; wanted != anchoring) {
          anchoring = wanted;
          subMix.setTargetValue(wanted ? 1.0f : 0.0f);
      }
      const auto anchor = subMix.getNextValue();

      if (anchor > 0.0f && cachedSubHz >= 40.0f) {
          double dryLoL = 0.0, dryHiL = 0.0, dryLoR = 0.0, dryHiR = 0.0;
          double wetLoL = 0.0, wetHiL = 0.0, wetLoR = 0.0, wetHiR = 0.0;
          drySplit[0].process(subCoefs, static_cast<double>(dryLeft), dryLoL, dryHiL);
          drySplit[1].process(subCoefs, static_cast<double>(dryRight), dryLoR, dryHiR);
          wetSplit[0].process(subCoefs, static_cast<double>(left), wetLoL, wetHiL);
          wetSplit[1].process(subCoefs, static_cast<double>(right), wetLoR, wetHiR);
          const double drySubMono = 0.5 * (dryLoL + dryLoR);
          const auto anchoredL = static_cast<float>(drySubMono + wetHiL);
          const auto anchoredR = static_cast<float>(drySubMono + wetHiR);
          left += anchor * (anchoredL - left);
          right += anchor * (anchoredR - right);
          // The split turns the phase, by half a cycle at its frequency: the dry side of Mix takes the same turn.
          dryLeft += anchor * (static_cast<float>(dryLoL + dryHiL) - dryLeft);
          dryRight += anchor * (static_cast<float>(dryLoR + dryHiR) - dryRight);
          anchorWasActive = true;
      } else if (anchorWasActive) {
          for (auto& s : drySplit)
              s.reset();
          for (auto& s : wetSplit)
              s.reset();
          anchorWasActive = false;
      }

      if (juce::exactlyEqual(wet, 0.0f)) {
          left = dryLeft;
          right = dryRight;
      } else if (!juce::exactlyEqual(wet, 1.0f)) {
          left = dryLeft + wet * (left - dryLeft);
          right = dryRight + wet * (right - dryRight);
      }

      if (!juce::exactlyEqual(outputGain, 1.0f)) {
          left *= outputGain;
          right *= outputGain;
      }

      if (limiterEnabled) {
          double l = static_cast<double>(left);
          double r = static_cast<double>(right);
          // Identity below 0.88 (-1.1 dBFS); C^2-smooth linked shoulder asymptoting to 0.985 (-0.13 dBFS).
          const double gr = hba::dsp::softClipLinked(l, r, engine::kLimiterKnee, engine::kLimiterCeiling);
          left = static_cast<float>(l);
          right = static_cast<float>(r);
          minLimiterGain = std::min(minLimiterGain, gr);
      }
  }

  // Limiter gain reduction in dB (>= 0) at the most-limited sample since the meter
  // was last reset; the processor resets it every block so the display sees each peak.
  float gainReductionDb() const noexcept {
      return minLimiterGain < 0.9999 ? static_cast<float>(-20.0 * std::log10(std::max(minLimiterGain, 1.0e-6))) : 0.0f;
  }
  void resetGainReductionMeter() noexcept HBA_NONBLOCKING { minLimiterGain = 1.0; }

private:
  double sampleRate = 48000.0;
  float cachedSubHz = -1.0f;
  float cachedWet = -1.0f;
  float cachedTrimDb = -999.0f;
  double minLimiterGain = 1.0;
  bool limiterEnabled = true;
  bool anchorOn = false;
  bool anchoring = false;
  bool targetsInitialized = false;
  bool anchorWasActive = false;
  hba::dsp::SvfCoefs subCoefs{};
  hba::dsp::Lr4Split drySplit[2]{};
  hba::dsp::Lr4Split wetSplit[2]{};
  engine::LinearSmoother mix{1.0f}, gain{1.0f}, subMix{0.0f};
};
} // namespace livecut
