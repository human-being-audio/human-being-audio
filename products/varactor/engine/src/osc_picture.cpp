// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
#include "vr/osc_picture.h"

#include "oscillator.h"

#include <algorithm>
#include <cmath>

namespace vr {

OscPicture::Settings OscPicture::settingsOf(const Params& played) {
    return {static_cast<OscShape>(played.choice(ParamId::oscShape)),
            static_cast<XModMode>(played.choice(ParamId::xmodMode)),
            static_cast<double>(played[ParamId::oscSym]),
            modFreqMultiplier(played[ParamId::modRatio], played[ParamId::modFine], played.on(ParamId::modRatioLock)),
            static_cast<double>(played[ParamId::fmIndex]),
            static_cast<double>(played[ParamId::fbAmount]),
            static_cast<double>(played[ParamId::modLevel])};
}

OscPicture::OscPicture() : layer_(std::make_unique<dsp::ComplexOscLayer>()) {}
OscPicture::~OscPicture() = default;
OscPicture::OscPicture(OscPicture&&) noexcept = default;
OscPicture& OscPicture::operator=(OscPicture&&) noexcept = default;

const OscPicture::Wave& OscPicture::of(const Settings& settings) {
    if (drawn_ == settings)
        return wave_;
    drawn_ = settings;
    constexpr int kTicksPerPoint = 2;
    constexpr int kTicksPerCycle = (kPoints - 1) * kTicksPerPoint;
    constexpr double kCarrierHz = 110.0;
    constexpr double kRate = kCarrierHz * kTicksPerCycle;
    const double modHz = std::clamp(kCarrierHz * settings.ratio, 4.0, kRate * 0.43);
    const auto tick = [&] {
        return layer_->tick(kCarrierHz, modHz, kRate, settings.shape, settings.xmod, settings.symmetry,
                            settings.fmIndex, settings.feedback, settings.modLevel);
    };

    // A cycle in, the feedback paths have settled; the Feedback shape is a tuned loop, which takes longer to fill.
    // Whole modulator turns bring the FM's carrier back to where a struck note's is.
    const double ratio = modHz / kCarrierHz;
    const double fillTurns = std::ceil((settings.shape == OscShape::feedback ? kLoopCycles : 1) * ratio);
    const int fillTicks = static_cast<int>(std::ceil(fillTurns / ratio * kTicksPerCycle));
    // A tick moves the carrier before it plays and the modulator after, so a struck note's modulator is a tick behind.
    const double cyclesBefore = static_cast<double>(fillTicks + 1) / kTicksPerCycle;
    layer_->reset(-cyclesBefore);
    layer_->modPhase = std::ceil(cyclesBefore * ratio) - cyclesBefore * ratio;
    for (int i = 0; i < fillTicks; ++i)
        tick();

    for (int i = 0; i <= kTicksPerCycle; ++i) {
        const auto played = tick();
        if (i % kTicksPerPoint == 0) {
            const auto at = static_cast<std::size_t>(i / kTicksPerPoint);
            wave_.main[at] = static_cast<float>(played.mainSig);
            wave_.modulator[at] = static_cast<float>(layer_->prevMod);
        }
    }
    return wave_;
}

} // namespace vr
