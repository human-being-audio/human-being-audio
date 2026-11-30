// SPDX-License-Identifier: AGPL-3.0-or-later
// Main 3-Card Synth Deck:
//   Card 1: OSC 1 · HYPERSAW & SUB
//   Card 2: OSC 2 · CROSS-MOD & AIR
//   Card 3: DUAL FILTER · ADAA2 SATURATION
#include "panels.h"

#include <array>
#include <cmath>

namespace vl::ui {

namespace {
class SynthDeck final : public Panel {
  public:
    explicit SynthDeck(Context& ctx)
        : Panel(ctx),
          // Card 1: OSC 1 · HYPERSAW & SUB (10 params)
          osc1Mode_(add<Row>(ctx, ParamId::osc1Mode, colour::osc, "Mode")),
          osc1Wave_(add<Row>(ctx, ParamId::osc1Wave, colour::osc, "Bank")),
          hyperDensity_(add<Knob>(ctx, ParamId::hyperDensity, colour::osc)),
          hyperDetune_(add<Knob>(ctx, ParamId::hyperDetune, colour::osc)),
          wtMorph_(add<Knob>(ctx, ParamId::wtMorph, colour::osc)),
          hyperSpread_(add<Knob>(ctx, ParamId::hyperSpread, colour::osc)),
          osc1Shape_(add<Row>(ctx, ParamId::osc1Shape, colour::osc, "Shape / PW", true)),
          subLevel_(add<Row>(ctx, ParamId::subLevel, colour::mod, "Sub Level", true)),
          subShape_(add<Row>(ctx, ParamId::subShape, colour::mod, "Sub Shape")),
          noiseLevel_(add<Row>(ctx, ParamId::noiseLevel, colour::textDim, "Noise", true)),

          // Card 2: OSC 2 · CROSS-MOD & AIR (10 params)
          osc2Mode_(add<Row>(ctx, ParamId::osc2Mode, colour::osc2, "Mode")),
          osc2Wave_(add<Row>(ctx, ParamId::osc2Wave, colour::osc2, "Bank")),
          oscBalance_(add<Knob>(ctx, ParamId::oscBalance, colour::osc2)),
          syncAmount_(add<Knob>(ctx, ParamId::syncAmount, colour::osc2)),
          fmAmount_(add<Knob>(ctx, ParamId::fmAmount, colour::osc2)),
          ringMod_(add<Knob>(ctx, ParamId::ringMod, colour::osc2)),
          osc2Semi_(add<Row>(ctx, ParamId::osc2Semi, colour::osc2, "Semi", true)),
          osc2Fine_(add<Row>(ctx, ParamId::osc2Fine, colour::osc2, "Fine", true)),
          keyTrack_(add<Row>(ctx, ParamId::keyTrack, colour::filt, "Key Track", true)),
          vintageAir_(add<Row>(ctx, ParamId::vintageAir, colour::osc, "Character")),

          // Card 3: DUAL FILTER · ADAA2 SATURATION (14 params)
          filt1Type_(add<Row>(ctx, ParamId::filt1Type, colour::filt, "F1")),
          filt2Type_(add<Row>(ctx, ParamId::filt2Type, colour::osc, "F2")),
          filterRouting_(add<Row>(ctx, ParamId::filterRouting, colour::filt, "Route")),
          cutoff1_(add<Knob>(ctx, ParamId::cutoff1, colour::filt)), res1_(add<Knob>(ctx, ParamId::res1, colour::filt)),
          drive_(add<Knob>(ctx, ParamId::drive, colour::sat)), cutoff2_(add<Knob>(ctx, ParamId::cutoff2, colour::osc)),
          res2_(add<Row>(ctx, ParamId::res2, colour::osc, "Res 2", true)),
          filterBalance_(add<Row>(ctx, ParamId::filterBalance, colour::filt, "Balance", true)),
          satType_(add<Row>(ctx, ParamId::satType, colour::sat, "Sat Curve")),
          filtEnvAmt_(add<Row>(ctx, ParamId::filtEnvAmt, colour::mod, "Filt Env", true)),
          cutoffLink_(add<Row>(ctx, ParamId::cutoffLink, colour::filt, "Link")),
          ladderPreSat_(add<Row>(ctx, ParamId::ladderPreSat, colour::filt, "Post-P1")),
          satPost_(add<Row>(ctx, ParamId::satPost, colour::sat, "Post")) {
        // Live modulation arc providers
        cutoff1_.setModProvider(
            [this] { return toNormalised(spec(ParamId::cutoff1), context_.model.visuals().effCutoff1); });
        cutoff2_.setModProvider(
            [this] { return toNormalised(spec(ParamId::cutoff2), context_.model.visuals().effCutoff2); });
        drive_.setModProvider([this] { return toNormalised(spec(ParamId::drive), context_.model.visuals().effDrive); });
        wtMorph_.setModProvider(
            [this] { return toNormalised(spec(ParamId::wtMorph), context_.model.visuals().effMorph); });
        hyperDetune_.setModProvider(
            [this] { return toNormalised(spec(ParamId::hyperDetune), context_.model.visuals().effDetune); });
        filterBalance_.setModProvider(
            [this] { return toNormalised(spec(ParamId::filterBalance), context_.model.visuals().effFilterBal); });
    }

    void resized() override {
        const float gap = px(10.0f);
        const float cardW = std::floor((width() - 2.0f * gap) / 3.0f);

        const auto placeCard = [&](int idx, std::array<Knob*, 4> knobs, std::array<Row*, 2> colL,
                                   std::array<Row*, 2> colR) {
            const float cx = static_cast<float>(idx) * (cardW + gap);
            cardX_[static_cast<std::size_t>(idx)] = cx;
            cardW_[static_cast<std::size_t>(idx)] = (idx == 2) ? (width() - cx) : cardW;
            const float cw = cardW_[static_cast<std::size_t>(idx)];
            const float pad = px(12.0f);
            const float innerW = cw - 2.0f * pad;
            const float colGap = px(14.0f);
            const float halfW = (innerW - colGap) * 0.5f;
            const float rowH = px(23.0f);

            const float selY = px(38.0f);
            if (idx == 0) {
                osc1Mode_.setBounds(cx + pad, selY, halfW, rowH);
                osc1Wave_.setBounds(cx + pad + halfW + colGap, selY, halfW, rowH);
            } else if (idx == 1) {
                osc2Mode_.setBounds(cx + pad, selY, halfW, rowH);
                osc2Wave_.setBounds(cx + pad + halfW + colGap, selY, halfW, rowH);
            } else {
                const float triGap = px(8.0f);
                const float triW = (innerW - 2.0f * triGap) / 3.0f;
                filt1Type_.setBounds(cx + pad, selY, triW, rowH);
                filt2Type_.setBounds(cx + pad + triW + triGap, selY, triW, rowH);
                filterRouting_.setBounds(cx + pad + 2.0f * (triW + triGap), selY, triW, rowH);

                // Header right toggles (Post, Post-P1, Link)
                float tx = cx + cw - pad;
                const float wPost = px(60.0f);
                const float wP1 = px(82.0f);
                const float wLink = px(58.0f);
                satPost_.setBounds(tx - wPost, px(7.0f), wPost, px(18.0f));
                tx -= wPost + px(10.0f);
                ladderPreSat_.setBounds(tx - wP1, px(7.0f), wP1, px(18.0f));
                tx -= wP1 + px(10.0f);
                cutoffLink_.setBounds(tx - wLink, px(7.0f), wLink, px(18.0f));
            }

            // 4 Hero Knobs
            const float knobY = px(72.0f);
            const float knobH = px(84.0f);
            const float knobGap = px(6.0f);
            const float knobW = (innerW - 3.0f * knobGap) / 4.0f;
            for (int k = 0; k < 4; ++k) {
                knobs[static_cast<std::size_t>(k)]->setBounds(cx + pad + static_cast<float>(k) * (knobW + knobGap),
                                                              knobY, knobW, knobH);
            }

            // 2 columns x 2 spacious precision rows
            const float rowsTop = px(176.0f);
            const float rowPitch = px(44.0f);
            for (int r = 0; r < 2; ++r) {
                const float ry = rowsTop + static_cast<float>(r) * rowPitch;
                colL[static_cast<std::size_t>(r)]->setBounds(cx + pad, ry, halfW, rowH);
                colR[static_cast<std::size_t>(r)]->setBounds(cx + pad + halfW + colGap, ry, halfW, rowH);
            }
        };

        placeCard(0, {&hyperDensity_, &hyperDetune_, &wtMorph_, &hyperSpread_}, {&osc1Shape_, &subShape_},
                  {&subLevel_, &noiseLevel_});
        placeCard(1, {&oscBalance_, &syncAmount_, &fmAmount_, &ringMod_}, {&osc2Semi_, &keyTrack_},
                  {&osc2Fine_, &vintageAir_});
        placeCard(2, {&cutoff1_, &res1_, &drive_, &cutoff2_}, {&res2_, &satType_}, {&filterBalance_, &filtEnvAmt_});
    }

    void draw(visage::Canvas& canvas) override {
        const float sc = context_.scale;
        constexpr std::array<const char*, 3> kTitles{
            "OSC 1 \xc2\xb7 HYPERSAW & SUB",
            "OSC 2 \xc2\xb7 CROSS-MOD & AIR",
            "FILTERS \xc2\xb7 ADAA2",
        };
        constexpr std::array<unsigned, 3> kAccents{colour::osc, colour::osc2, colour::filt};

        for (std::size_t i = 0; i < 3; ++i) {
            const float cx = cardX_[i];
            const float cw = cardW_[i];
            drawPanel(canvas, context_, cx, 0.0f, cw, height(), colour::panel, metric::radius);

            canvas.setColor(colour::withAlpha(kAccents[i], 0.78f));
            canvas.rectangle(cx + px(12.0f), px(10.0f), px(3.0f), px(13.0f));
            drawLabel(canvas, context_, kTitles[i], cx + px(21.0f), px(7.0f), cw - px(220.0f), px(18.0f), kAccents[i],
                      visage::Font::kLeft, 9.6f, Weight::semibold);

            canvas.setColor(colour::withAlpha(colour::edge, 0.75f));
            canvas.rectangle(cx + px(12.0f), px(30.0f), cw - px(24.0f), 1.0f * sc);

            canvas.setColor(colour::withAlpha(colour::edge, 0.45f));
            canvas.rectangle(cx + px(12.0f), px(164.0f), cw - px(24.0f), 1.0f * sc);
        }
    }

  private:
    Row &osc1Mode_, &osc1Wave_;
    Knob &hyperDensity_, &hyperDetune_, &wtMorph_, &hyperSpread_;
    Row &osc1Shape_, &subLevel_, &subShape_, &noiseLevel_;

    Row &osc2Mode_, &osc2Wave_;
    Knob &oscBalance_, &syncAmount_, &fmAmount_, &ringMod_;
    Row &osc2Semi_, &osc2Fine_, &keyTrack_, &vintageAir_;

    Row &filt1Type_, &filt2Type_, &filterRouting_;
    Knob &cutoff1_, &res1_, &drive_, &cutoff2_;
    Row &res2_, &filterBalance_, &satType_, &filtEnvAmt_;
    Row &cutoffLink_, &ladderPreSat_, &satPost_;

    std::array<float, 3> cardX_{};
    std::array<float, 3> cardW_{};
};
} // namespace

std::unique_ptr<Panel> makeSynthDeck(Context& context) { return std::make_unique<SynthDeck>(context); }

} // namespace vl::ui
