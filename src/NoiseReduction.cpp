#include "NoiseReduction.h"
#include <juce_dsp/juce_dsp.h>

namespace sound
{
namespace
{
class SpectralDenoiser
{
public:
    explicit SpectralDenoiser(double rate)
        : order(std::clamp(static_cast<int>(std::lround(std::log2(rate * (2048.0 / 48000.0)))), 7, 13)),
          size(1 << order), hop(size / 4), bins(size / 2 + 1), fft(order),
          window(size), frame(size), spectrum(size)
    {
        for (int i = 0; i < size; ++i)
            window[i] = 0.5f - 0.5f * std::cos(static_cast<float>(2.0 * pi * i / size));
    }

    void process(const float* in, float* out, int length, const NoiseReduction& options)
    {
        const auto noise = estimateNoise(in, length, options.noiseFrames);
        if (std::none_of(noise.begin(), noise.end(), [](float power) { return power > 1.0e-12f; }))
        {
            std::copy_n(in, length, out);
            return;
        }

        const auto strength = std::clamp(options.strength, 0.0f, 1.0f);
        const auto minimumAmplitude = std::pow(10.0f, -24.0f * strength / 20.0f);
        std::vector<float> attenuation(bins), smoothed(bins, 1.0f);
        std::fill_n(out, length, 0.0f);
        for (int offset = hop - size; offset < length; offset += hop)
        {
            transform(in, length, offset);
            for (int bin = 0; bin < bins; ++bin)
            {
                const auto power = std::norm(spectrum[bin]);
                const auto residual = 1.0f - (2.1f * strength * noise[bin]) / (power + 1.0e-12f);
                attenuation[bin] = std::sqrt(std::max(minimumAmplitude * minimumAmplitude, residual));
            }
            for (int bin = 0; bin < bins; ++bin)
            {
                const auto target = 0.70f * attenuation[bin] + 0.15f * attenuation[std::max(0, bin - 1)]
                    + 0.15f * attenuation[std::min(bins - 1, bin + 1)];
                // Restore emerging signal quickly and smooth changes in suppression across frames.
                smoothed[bin] += (target - smoothed[bin]) * (target > smoothed[bin] ? 0.8f : 0.5f);
                spectrum[bin] *= smoothed[bin];
                if (bin > 0 && bin < bins - 1)
                    spectrum[size - bin] = std::conj(spectrum[bin]);
            }
            fft.perform(spectrum.data(), frame.data(), true);
            // Four periodic Hann windows squared sum to 1.5.
            for (int i = std::max(0, -offset); i < std::min(size, length - offset); ++i)
                out[offset + i] += (2.0f / 3.0f) * window[i] * frame[i].real();
        }
    }

private:
    void transform(const float* in, int length, int offset)
    {
        for (int i = 0; i < size; ++i)
        {
            const auto index = offset + i;
            frame[i] = index >= 0 && index < length ? window[i] * in[index] : 0.0f;
        }
        fft.perform(frame.data(), spectrum.data(), false);
    }

    std::vector<float> estimateNoise(const float* in, int length, const std::optional<std::pair<int, int>>& selection)
    {
        const auto [start, end] = selection.value_or(std::pair{0, length});
        const auto span = end - start;
        const auto count = std::clamp(1 + (span - size) / hop, 1, 180);
        std::vector<float> estimates;
        estimates.reserve(static_cast<std::size_t>(bins) * count);
        for (int i = 0; i < count; ++i)
        {
            const auto offset = start + (count > 1
                ? static_cast<int>(static_cast<std::int64_t>(i) * std::max(0, span - size) / (count - 1)) : 0);
            transform(in, end, offset);
            for (int bin = 0; bin < bins; ++bin)
                estimates.push_back(std::norm(spectrum[bin]));
        }
        std::vector<float> noise(bins), values(count);
        for (int bin = 0; bin < bins; ++bin)
        {
            int signalFrames = 0;
            for (int i = 0; i < count; ++i)
            {
                const auto power = estimates[static_cast<std::size_t>(i) * bins + bin];
                if (power > 1.0e-12f)
                    values[signalFrames++] = power;
            }
            if (signalFrames == 0) continue;
            const auto quantile = selection ? signalFrames / 2 : signalFrames / 4;
            std::nth_element(values.begin(), values.begin() + quantile, values.begin() + signalFrames);
            noise[bin] = values[quantile] * (selection ? 1.35f : 2.45f);
        }

        if (!selection)
        {
            // In automatic mode preserve peaks that stand above the local floor,
            // such as sustained notes. A measured profile may include tonal noise.
            const auto measured = noise;
            for (int bin = 0; bin < bins; ++bin)
            {
                float nearby = 0.0f;
                int neighbours = 0;
                for (int delta : {-7, -6, -5, -4, 4, 5, 6, 7})
                    if (bin + delta >= 0 && bin + delta < bins)
                    {
                        nearby += measured[bin + delta];
                        ++neighbours;
                    }
                noise[bin] = std::min(measured[bin], 4.0f * nearby / neighbours);
            }
        }
        return noise;
    }

    int order, size, hop, bins;
    juce::dsp::FFT fft;
    std::vector<float> window;
    std::vector<std::complex<float>> frame, spectrum;
};
}

ClipPtr reduceNoise(const Clip& source, const NoiseReduction& options)
{
    const auto length = source.audio.getNumSamples();
    const auto channels = source.audio.getNumChannels();
    if (length <= 0 || channels <= 0 || !std::isfinite(source.rate) || source.rate < 1000.0 || !std::isfinite(options.strength))
        return {};
    if (options.noiseFrames)
    {
        const auto [first, end] = *options.noiseFrames;
        if (first < 0 || end > length || end - first < static_cast<int>(source.rate * 0.2))
            return {};
    }

    auto result = std::make_shared<Clip>();
    result->name = source.name;
    result->rate = source.rate;
    result->processed = source.processed;
    result->audio.setSize(channels, length);
    SpectralDenoiser denoiser(source.rate);
    for (int channel = 0; channel < channels; ++channel)
        denoiser.process(source.audio.getReadPointer(channel), result->audio.getWritePointer(channel), length, options);
    return result;
}
}
