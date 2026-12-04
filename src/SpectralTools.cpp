#include "SpectralTools.h"
#include <juce_dsp/juce_dsp.h>
#include <random>

namespace sound
{
namespace
{
constexpr int maximumFrames = 32 * 1024 * 1024;

std::shared_ptr<Clip> allocate(const Clip& source, int length)
{
    auto result = std::make_shared<Clip>();
    result->name = source.name;
    result->rate = source.rate;
    result->processed = source.processed;
    result->audio.setSize(source.audio.getNumChannels(), length);
    return result;
}

class ShortTimeTransform
{
public:
    explicit ShortTimeTransform(int order)
        : length(1 << order), hop(length / 4), bins(length / 2 + 1), frame(length),
          spectrum(length), window(length), fft(order)
    {
        for (int i = 0; i < length; ++i)
            window[i] = 0.5f - 0.5f * std::cos(static_cast<float>(2.0 * pi * i / length));
    }

    void read(const float* samples, int count, int start)
    {
        for (int i = 0; i < length; ++i)
        {
            const auto offset = start + i;
            frame[i] = offset >= 0 && offset < count ? window[i] * samples[offset] : 0.0f;
        }
        fft.perform(frame.data(), spectrum.data(), false);
    }

    void add(float* output, int count, int start)
    {
        spectrum.front().imag(0.0f);
        spectrum[bins - 1].imag(0.0f);
        for (int i = 1; i < bins - 1; ++i)
            spectrum[length - i] = std::conj(spectrum[i]);
        fft.perform(spectrum.data(), frame.data(), true);
        for (int i = std::max(0, -start); i < std::min(length, count - start); ++i)
            output[start + i] += (2.0f / 3.0f) * window[i] * frame[i].real();
    }

    const int length, hop, bins;
    std::vector<std::complex<float>> frame, spectrum;
    std::vector<float> window;

private:
    juce::dsp::FFT fft;
};

int fftOrder(double rate) { return std::clamp(static_cast<int>(std::lround(std::log2(rate * (4096.0 / 48000.0)))), 8, 14); }
}

ClipPtr applySpectralBrush(const Clip& source, std::vector<BrushStamp> marks)
{
    const auto count = source.audio.getNumSamples();
    if (count < 1 || marks.empty()) return {};

    std::sort(marks.begin(), marks.end(), [](const auto& a, const auto& b) { return a.centre < b.centre; });
    const auto widest = std::max_element(marks.begin(), marks.end(),
        [](const auto& a, const auto& b) { return a.radius < b.radius; })->radius;
    const auto result = allocate(source, count);
    ShortTimeTransform transform(fftOrder(source.rate));
    std::vector<float> mask(transform.bins);
    const auto hzPerBin = source.rate / transform.length;

    for (int ch = 0; ch < source.audio.getNumChannels(); ++ch)
    {
        const auto* in = source.audio.getReadPointer(ch);
        auto* out = result->audio.getWritePointer(ch);
        std::copy_n(in, count, out);
        auto first = marks.begin();
        for (int start = transform.hop - transform.length; start < count; start += transform.hop)
        {
            const auto time = (start + transform.length / 2) / static_cast<double>(count);
            while (first != marks.end() && first->centre + widest < time) ++first;
            if (first == marks.end()) break;
            if (first->centre - widest > time) continue;
            std::fill(mask.begin(), mask.end(), 0.0f);

            auto modified = false;
            for (auto it = first; it != marks.end() && it->centre - widest <= time; ++it)
            {
                const auto dt = (time - it->centre) / it->radius;
                if (std::abs(dt) >= 1.0) continue;
                const auto low = std::max(1.0, it->lowHz / hzPerBin);
                const auto high = std::min(static_cast<double>(transform.bins - 1), it->highHz / hzPerBin);
                if (high <= low) continue;

                const auto half = std::max(1.0, (high - low) * 0.5);
                const auto middle = (low + high) * 0.5;
                const auto lo = std::max(0, static_cast<int>(std::floor(middle - half)));
                const auto hi = std::min(transform.bins - 1, static_cast<int>(std::ceil(middle + half)));
                for (int i = lo; i <= hi; ++i)
                {
                    const auto df = (i - middle) / half;
                    const auto edge = 1.0 - dt * dt - df * df;
                    if (edge <= 0.0) continue;
                    const auto blend = std::clamp(edge / 0.35, 0.0, 1.0);
                    const auto eased = static_cast<float>(blend * blend * (3.0 - 2.0 * blend));
                    mask[i] = std::max(mask[i], eased * it->decibels);
                    modified = true;
                }
            }

            if (!modified) continue;
            transform.read(in, count, start);
            for (int bin = 0; bin < transform.bins; ++bin)
                transform.spectrum[bin] *= std::exp2(-mask[bin] / 6.0205999f) - 1.0f;
            // Add only the change made by the mask; untouched windows remain bit-identical.
            transform.add(out, count, start);
        }
    }
    return result;
}

ClipPtr renderGrains(const Clip& source, int first, int end, GrainOptions options)
{
    const auto inputLength = end - first;
    const auto requested = inputLength * static_cast<double>(options.stretch);
    if (first < 0 || end > source.audio.getNumSamples() || inputLength < 2 || requested < 2 || requested > maximumFrames) return {};

    const auto count = static_cast<int>(std::lround(requested));
    const auto result = allocate(source, count);
    result->audio.clear();
    const auto grain = std::max(8, static_cast<int>(source.rate * options.milliseconds / 1000.0f));
    const auto hop = std::max(2, grain / 4);
    std::vector<float> weights(count), window(grain);
    for (int i = 0; i < grain; ++i)
        window[i] = 0.5f - 0.5f * std::cos(static_cast<float>(2.0 * pi * i / (grain - 1)));
    std::mt19937 random(90473);
    std::uniform_real_distribution<double> uniform(0.0, 1.0);
    const auto scatter = options.scatter * 0.01 * source.rate * 0.15;
    for (int centre = 0; centre < count + grain / 2; centre += hop)
    {
        const auto inputCentre = first + centre / static_cast<double>(options.stretch) + (2.0 * uniform(random) - 1.0) * scatter;
        const auto reverse = uniform(random) * 100.0 < options.reverse;
        for (int i = 0; i < grain; ++i)
        {
            const auto to = centre - grain / 2 + i;
            const auto from = inputCentre + (reverse ? -1.0 : 1.0) * (i - grain / 2);
            if (to < 0 || to >= count || from < first || from > end - 1) continue;
            const auto a = static_cast<int>(from);
            const auto b = std::min(a + 1, end - 1);
            const auto fraction = static_cast<float>(from - a);
            const auto weight = window[i];
            weights[to] += weight;
            for (int channel = 0; channel < source.audio.getNumChannels(); ++channel)
            {
                const auto* in = source.audio.getReadPointer(channel);
                result->audio.addSample(channel, to, weight * std::lerp(in[a], in[b], fraction));
            }
        }
    }

    for (int channel = 0; channel < source.audio.getNumChannels(); ++channel)
    {
        auto* out = result->audio.getWritePointer(channel);
        const auto fade = std::max(1, std::min(count / 2, static_cast<int>(source.rate * 0.008)));
        for (int i = 0; i < count; ++i)
            out[i] = out[i] / std::max(0.3f, weights[i]) * std::min(1.0f, std::min(i, count - 1 - i) / static_cast<float>(fade));
    }
    return result;
}

ClipPtr renderSpectralFreeze(const Clip& source, int position, float seconds)
{
    const auto requested = source.rate * seconds;
    const auto length = source.audio.getNumSamples();
    if (length <= 0 || requested < 2 || requested > maximumFrames) return {};
    const auto count = static_cast<int>(std::lround(requested));
    const auto result = allocate(source, count);
    result->audio.clear();
    ShortTimeTransform transform(fftOrder(source.rate));
    std::vector<float> advance(transform.bins), phase(transform.bins), magnitude(transform.bins);
    const auto fade = std::max(1, std::min(count / 2, static_cast<int>(source.rate * 0.04)));
    for (int channel = 0; channel < source.audio.getNumChannels(); ++channel)
    {
        const auto* in = source.audio.getReadPointer(channel);
        auto* out = result->audio.getWritePointer(channel);
        const auto anchor = std::clamp(position, 0, length - 1) - transform.length / 2;
        transform.read(in, length, anchor - transform.hop);
        for (int i = 0; i < transform.bins; ++i)
            phase[i] = std::arg(transform.spectrum[i]);
        transform.read(in, length, anchor);
        for (int i = 0; i < transform.bins; ++i)
        {
            const auto expected = static_cast<float>(2.0 * pi * i * transform.hop / transform.length);
            const auto angle = std::arg(transform.spectrum[i]);
            advance[i] = expected + std::remainder(angle - phase[i] - expected, static_cast<float>(2.0 * pi));
            phase[i] = angle;
            magnitude[i] = std::abs(transform.spectrum[i]);
        }
        for (int start = transform.hop - transform.length; start < count; start += transform.hop)
        {
            for (int i = 0; i < transform.bins; ++i)
            {
                transform.spectrum[i] = std::polar(magnitude[i], phase[i]);
                phase[i] = std::remainder(phase[i] + advance[i], static_cast<float>(2.0 * pi));
            }
            transform.add(out, count, start);
        }
        for (int i = 0; i < count; ++i)
            out[i] *= std::min(1.0f, std::min(i, count - 1 - i) / static_cast<float>(fade));
    }

    const auto peak = result->audio.getMagnitude(0, count);
    if (peak > 0.98f) result->audio.applyGain(0.98f / peak);
    return result;
}
}
