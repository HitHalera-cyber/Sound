#include "Clips.h"
#include <juce_dsp/juce_dsp.h>

namespace sound
{
namespace
{
constexpr int order = 11;
constexpr int size = 1 << order;
constexpr int hop = size / 4;
constexpr int bins = size / 2 + 1;

void shiftChannel(const float* input, float* output, int frames, double rate, float pitch, float formants)
{
    using Complex = std::complex<float>;
    const auto pitchRatio = std::exp2(pitch / 12.0f);
    const auto formantRatio = std::exp2(formants / 12.0f);
    const auto smoothing = std::clamp(static_cast<int>(330.0 * size / rate), 3, 64);
    juce::dsp::FFT fft(order);
    std::array<Complex, size> windowed{}, frequency{}, remapped{}, time{};
    std::array<float, size> window{};
    std::array<float, bins> previous{}, phase{}, magnitude{}, envelope{};
    std::array<int, bins> peaks{};
    std::array<float, bins + 1> integral{};
    std::fill_n(output, frames, 0.0f);
    for (int i = 0; i < size; ++i)
        window[i] = 0.5f - 0.5f * std::cos(static_cast<float>(2.0 * pi * i / size));

    for (int start = hop - size; start < frames; start += hop)
    {
        for (int i = 0; i < size; ++i)
        {
            const auto frame = start + i;
            windowed[i] = frame >= 0 && frame < frames ? window[i] * input[frame] : 0.0f;
        }
        fft.perform(windowed.data(), frequency.data(), false);

        for (int i = 0; i < bins; ++i)
        {
            const auto angle = std::arg(frequency[i]);
            const auto expected = static_cast<float>(2.0 * pi * i * hop / size);
            const auto delta = std::remainder(angle - previous[i] - expected, static_cast<float>(2.0 * pi));
            previous[i] = angle;
            phase[i] = start == hop - size ? angle
                : std::remainder(phase[i] + (expected + delta) * pitchRatio, static_cast<float>(2.0 * pi));
            magnitude[i] = std::abs(frequency[i]);
            integral[i + 1] = integral[i] + magnitude[i];
        }
        for (int i = 0; i < bins; ++i)
        {
            const auto lo = std::max(0, i - smoothing);
            const auto hi = std::min(bins, i + smoothing + 1);
            envelope[i] = std::max(1.0e-5f, (integral[hi] - integral[lo]) / (hi - lo));
        }

        // Lock bins around each spectral peak to a shared phase trajectory.
        // This keeps neighboring bins of the same harmonic coherent after remapping.
        int peakCount = 0;
        for (int i = 1; i + 1 < bins; ++i)
            if (magnitude[i] > magnitude[i - 1] && magnitude[i] >= magnitude[i + 1])
                peaks[peakCount++] = i;
        if (peakCount == 0)
            peaks[peakCount++] = static_cast<int>(std::max_element(magnitude.begin(), magnitude.end()) - magnitude.begin());

        remapped.fill({});
        int nearest = 0;
        for (int i = 0; i < bins; ++i)
        {
            const auto origin = i / pitchRatio;
            if (origin > bins - 1) continue;
            const auto lo = static_cast<int>(origin);
            const auto hi = std::min(lo + 1, bins - 1);
            const auto blend = origin - lo;
            const auto src = std::clamp(static_cast<int>(std::lround(origin)), 0, bins - 1);
            const auto formantBin = std::clamp(static_cast<int>(std::lround(i / formantRatio)), 0, bins - 1);
            const auto ratio = std::clamp(envelope[formantBin] / envelope[src], 0.25f, 4.0f);
            const auto strength = std::lerp(magnitude[lo], magnitude[hi], blend) * ratio;
            while (nearest + 1 < peakCount && src - peaks[nearest] > peaks[nearest + 1] - src)
                ++nearest;
            const auto peak = peaks[nearest];
            const auto lockedPhase = phase[peak] + previous[src] - previous[peak];
            remapped[i] = std::polar(strength, lockedPhase);
            if (i > 0 && i < bins - 1)
                remapped[size - i] = std::conj(remapped[i]);
            else
                remapped[i].imag(0.0f);
        }

        fft.perform(remapped.data(), time.data(), true);
        for (int i = std::max(0, -start); i < std::min(size, frames - start); ++i)
            output[start + i] += (2.0f / 3.0f) * window[i] * time[i].real();
    }
}
}

ClipPtr transposeClip(const Clip& source, float pitch, float formants)
{
    const auto channels = source.audio.getNumChannels();
    const auto frames = source.audio.getNumSamples();
    if (frames == 0) return {};
    auto clip = std::make_shared<Clip>();
    clip->rate = source.rate;
    clip->name = source.name;
    clip->audio.setSize(channels, frames);
    double inputPower = 0.0, outputPower = 0.0;
    for (int channel = 0; channel < channels; ++channel)
    {
        const auto* in = source.audio.getReadPointer(channel);
        auto* out = clip->audio.getWritePointer(channel);
        shiftChannel(in, out, frames, source.rate, pitch, formants);
        for (int frame = 0; frame < frames; ++frame)
        {
            inputPower += static_cast<double>(in[frame]) * in[frame];
            outputPower += static_cast<double>(out[frame]) * out[frame];
        }
    }

    const auto outputPeak = clip->audio.getMagnitude(0, frames);
    if (outputPower > 1.0e-12 && outputPeak > 0.0f)
    {
        const auto matched = static_cast<float>(std::clamp(std::sqrt(inputPower / outputPower), 0.125, 8.0));
        const auto safePeak = std::max(1.0f, source.audio.getMagnitude(0, frames));
        clip->audio.applyGain(std::min(matched, safePeak / outputPeak));
    }
    return clip;
}
}
