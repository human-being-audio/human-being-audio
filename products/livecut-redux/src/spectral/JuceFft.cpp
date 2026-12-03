// SPDX-License-Identifier: GPL-3.0-or-later
#include "SpectralKernel.h"
#include <complex>
#include <juce_dsp/juce_dsp.h>
#include <vector>
namespace livecut::spectral
{
namespace
{
// Whether juce::dsp::FFT's real-only transforms would take their scratch from the heap: its fallback engine
// (juce_FFT.cpp) uses alloca below 256 KiB and a HeapBlock above it, an FFT of 32768 (384 kHz). vDSP never does.
bool juceRealOnlyAllocates(int order) {
#if (JUCE_MAC || JUCE_IOS) && JUCE_USE_VDSP_FRAMEWORK
    juce::ignoreUnused(order);
    return false;
#else
    return 16 + (std::size_t{1} << order) * sizeof(std::complex<float>) >= 256 * 1024;
#endif
}
class JuceFft final : public FftPlan
{
  public:
    JuceFft(int order, bool ownScratch) : fft(order) {
        if (ownScratch)
            scratch.resize(static_cast<std::size_t>(fft.getSize()));
    }
    // juce::dsp::FFT's transforms carry no effect attributes; these calls are audited. Apple's engine is vDSP on a
    // setup made at construction; the fallback engine's complex transform works in place in its own setup. Where
    // the real-only transforms would allocate, this plan does their work (juce_FFT.cpp's FallbackFFT, step for
    // step) in scratch made at construction.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wfunction-effects"
#endif
    void forward(float* data) noexcept HBA_NONBLOCKING override {
        if (scratch.empty()) {
            fft.performRealOnlyForwardTransform(data, true);
            return;
        }
        for (std::size_t i = 0; i < scratch.size(); ++i)
            scratch[i] = {data[i], 0.0f};
        fft.perform(scratch.data(), reinterpret_cast<std::complex<float>*>(data), false);
    }
    void inverse(float* data) noexcept HBA_NONBLOCKING override {
        if (scratch.empty()) {
            fft.performRealOnlyInverseTransform(data);
            return;
        }
        const auto size = scratch.size();
        auto* spectrum = reinterpret_cast<std::complex<float>*>(data);
        for (auto i = size / 2; i < size; ++i)
            spectrum[i] = std::conj(spectrum[size - i]);
        fft.perform(spectrum, scratch.data(), true);
        for (std::size_t i = 0; i < size; ++i) {
            data[i] = scratch[i].real();
            data[i + size] = scratch[i].imag();
        }
    }
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

  private:
    juce::dsp::FFT fft;
    std::vector<std::complex<float>> scratch; // only where the real-only transforms would allocate
};
} // namespace
std::unique_ptr<FftPlan> makeJuceFft (int order)
{
    return std::make_unique<JuceFft>(order, juceRealOnlyAllocates(order));
}
std::unique_ptr<FftPlan> makeJuceFftWithOwnScratch(int order) { return std::make_unique<JuceFft>(order, true); }
} // namespace livecut::spectral
