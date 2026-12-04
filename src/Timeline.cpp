#include "Timeline.h"

namespace sound
{
int frequencyBand(double hz, double rate)
{
    const auto unit = std::log(std::max(hz, minimumHz) / minimumHz)
                    / std::log(maximumHz(rate) / minimumHz);
    return std::clamp(static_cast<int>(std::lround(unit * (frequencyBands - 1))), 0, frequencyBands - 1);
}

void Spectrum::reset()
{
    next = 0;
    for (auto& channel : samples) channel.fill(0.0f);
}

void Spectrum::push(float left, float right)
{
    samples[0][next] = left;
    samples[1][next] = right;
    next = (next + 1) & (fftSize - 1);
}

void Spectrum::render(Column& column, double rate)
{
    peaks.fill(0.0f);
    for (const auto& channel : samples)
    {
        std::copy(channel.begin() + next, channel.end(), work.begin());
        std::copy(channel.begin(), channel.begin() + next, work.begin() + fftSize - next);
        std::fill(work.begin() + fftSize, work.end(), 0.0f);
        window.multiplyWithWindowingTable(work.data(), fftSize);
        fft.performFrequencyOnlyForwardTransform(work.data(), true);
        for (std::size_t bin = 0; bin < peaks.size(); ++bin)
            peaks[bin] = std::max(peaks[bin], work[bin]);
    }

    const auto span = maximumHz(rate) / minimumHz;
    int previous = 0;
    for (int band = 0; band < frequencyBands; ++band)
    {
        const auto hz = minimumHz * std::pow(span, static_cast<double>(band) / (frequencyBands - 1));
        const auto bin = hz * fftSize / rate;
        const auto floor = static_cast<int>(bin);
        auto peak = peaks[floor] + (peaks[floor + 1] - peaks[floor]) * static_cast<float>(bin - floor);
        for (auto i = previous + 1; i < floor; ++i)
            peak = std::max(peak, peaks[i]);
        previous = floor;
        const auto db = juce::Decibels::gainToDecibels(peak * 4.0f / fftSize, -100.0f);
        column.spectrum[band] = static_cast<std::uint8_t>(std::clamp((db + 96.0f) * 2.55f, 0.0f, 255.0f));
    }
}

Timeline buildTimeline(const Clip& clip, const Processing& processing)
{
    Timeline view;
    view.rate = clip.rate;
    const auto frames = clip.audio.getNumSamples();
    view.seconds = frames / clip.rate;
    if (frames == 0)
        return view;

    const auto count = std::min({frames, historyColumns, std::max(1, static_cast<int>(std::ceil(view.seconds / columnSeconds)))});
    view.columns.resize(static_cast<std::size_t>(count));
    Spectrum spectrum;
    juce::ScopedNoDenormals noDenormals;
    OfflineProcessor processor(clip.processed ? Processing{} : processing, clip.rate, frames);
    const auto* left = clip.audio.getReadPointer(0);
    const auto* right = clip.audio.getReadPointer(clip.audio.getNumChannels() - 1);
    auto first = 0;
    for (int x = 0; x < count; ++x)
    {
        const auto end = static_cast<int>(static_cast<std::int64_t>(x + 1) * frames / count);
        auto& column = view.columns[static_cast<std::size_t>(x)];
        for (; first < end; ++first)
        {
            auto l = left[first];
            auto r = right[first];
            if (!clip.processed) processor.process(l, r);
            column.low = std::min({column.low, l, r});
            column.high = std::max({column.high, l, r});
            spectrum.push(l, r);
        }
        spectrum.render(column, clip.rate);
    }
    return view;
}
}
