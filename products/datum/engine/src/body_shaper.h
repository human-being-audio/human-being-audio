// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// The engine's body shaper, in a header of its own so the truth tests probe the class the engine runs.
#pragma once

#include "dt/params.h"
#include "dt/shaper.h"

#include <hba/dsp/adaa.h>
#include <hba/dsp/control.h>
#include <hba/dsp/gain.h>
#include <hba/dsp/nonblocking.h>
#include <hba/dsp/oversampling.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace dt::engine_detail {

// Oversampled ADAA2 body shaper plus the matched paths for everything that bypasses it. The body
// always runs through the oversampler, even at zero drive (where the shaper is an identity), and the
// dry sub and impact paths run through the same up/down filter pair with nothing in between, so every
// path has the same magnitude and phase response (the shaper's ADAA adds one oversampled sample to the body).
struct BodyShaper {
    hba::dsp::Oversampler os;
    hba::dsp::Oversampler dryL;
    hba::dsp::Oversampler dryR;
    hba::dsp::Adaa2<hba::dsp::TanhShaper> tube;
    hba::dsp::Adaa2<hba::dsp::TapeShaper> tape;
    hba::dsp::Adaa2<hba::dsp::SoftShaper> soft;
    hba::dsp::Adaa2<hba::dsp::HardClipShaper> hard;
    hba::dsp::Adaa2<hba::dsp::SineFoldShaper> fold;
    hba::dsp::Adaa2<hba::dsp::ParabolicClipShaper> parabolic;
    hba::dsp::Adaa2<hba::dsp::AsymSoftShaper> asymSoft;
    hba::dsp::Adaa2<hba::dsp::AsymMiddleShaper> asymTube;
    hba::dsp::Adaa2<hba::dsp::ModuloWrapShaper> wrap;
    hba::dsp::Adaa2<hba::dsp::RectifierShaper> rectifier;
    hba::dsp::Adaa2<hba::dsp::SoftBounceShaper> bounce;
    std::array<hba::dsp::DcBlocker, 12> dc{};

    void prepare(int factor, double baseSampleRate) {
        os.prepare(factor);
        dryL.prepare(factor);
        dryR.prepare(factor);
        const double osRate = baseSampleRate * static_cast<double>(os.factor());
        for (std::size_t t = 0; t < shaper::kStages.size(); ++t)
            if (shaper::kStages[t].dcBlockHz > 0.0)
                dc[t].prepare(shaper::kStages[t].dcBlockHz, osRate);
        reset();
    }

    void reset() noexcept HBA_NONBLOCKING {
        os.reset();
        dryL.reset();
        dryR.reset();
        tube.reset();
        tape.reset();
        soft.reset();
        hard.reset();
        fold.reset();
        parabolic.reset();
        asymSoft.reset();
        asymTube.reset();
        wrap.reset();
        rectifier.reset();
        bounce.reset();
        for (auto& d : dc)
            d.reset();
    }

    int factor() const noexcept HBA_NONBLOCKING { return os.factor(); }
    int latencySamples() const noexcept HBA_NONBLOCKING { return os.latencySamples(); }

    static double passThrough(hba::dsp::Oversampler& o, double x) noexcept HBA_NONBLOCKING {
        float buf[hba::dsp::kMaxOversampling]{};
        o.up(static_cast<float>(x), buf);
        return static_cast<double>(o.down(buf));
    }

    // The shared model through its own ADAA2 state.
    double tick(hba::dsp::ShaperModel model, double u) noexcept HBA_NONBLOCKING {
        using M = hba::dsp::ShaperModel;
        switch (model) {
        case M::tube:
            return tube.process(u);
        case M::tape:
            return tape.process(u);
        case M::soft:
            return soft.process(u);
        case M::clip:
            return hard.process(u);
        case M::sine:
            return fold.process(u);
        case M::parabolic:
            return parabolic.process(u);
        case M::asymSoft:
            return asymSoft.process(u);
        case M::asymTube:
            return asymTube.process(u);
        case M::wrap:
            return wrap.process(u);
        case M::rectifier:
            return rectifier.process(u);
        case M::bounce:
            return bounce.process(u);
        case M::fold:
        case M::buchla:
            break;
        }
        return u;
    }

    double shape(double x, double envAmp, double drive, int shaperType) noexcept HBA_NONBLOCKING {
        const auto type = static_cast<ShaperType>(std::clamp(shaperType, 0, static_cast<int>(ShaperType::bounce)));
        const auto st = shaper::staging(drive);
        const auto& stage = shaper::stage(type);
        const double asymDc = stage.asym ? shaper::asymDc(st.asym, envAmp, st.gain) : 0.0;
        auto& blocker = dc[static_cast<std::size_t>(type)];
        float osBuf[hba::dsp::kMaxOversampling]{};
        os.up(static_cast<float>(x * st.gain), osBuf);
        const int fac = os.factor();
        for (int s = 0; s < fac; ++s) {
            const double u = static_cast<double>(osBuf[s]);
            double y = stage.asym ? hba::dsp::analyticAsymShapeWithDc(u, st.asym, asymDc)
                                  : tick(stage.model, stage.pre == 1.0 ? u : u * stage.pre) * stage.post;
            if (stage.dcBlockHz > 0.0)
                y = blocker.process(y);
            osBuf[s] = static_cast<float>(u + st.wet * (y - u));
        }
        return static_cast<double>(os.down(osBuf)) * st.makeup;
    }
};

} // namespace dt::engine_detail
