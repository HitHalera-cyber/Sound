#include "Clips.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <limits>

namespace sound
{
ClipPtr readClip(const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    constexpr auto maxDecodedValues = 64 * 1024 * 1024;
    if (!reader || reader->numChannels < 1 || reader->numChannels > channelCount
        || reader->lengthInSamples <= 0 || reader->lengthInSamples > maxDecodedValues / reader->numChannels
        || reader->sampleRate < 1000.0 || reader->sampleRate > 768000.0)
        return {};

    auto clip = std::make_shared<Clip>();
    clip->rate = reader->sampleRate;
    clip->name = file.getFileNameWithoutExtension();
    const auto length = static_cast<int>(reader->lengthInSamples);
    clip->audio.setSize(static_cast<int>(reader->numChannels), length);
    if (!reader->read(&clip->audio, 0, length, 0, true, true))
        return {};

    for (int channel = 0; channel < clip->audio.getNumChannels(); ++channel)
    {
        auto* samples = clip->audio.getWritePointer(channel);
        for (int i = 0; i < length; ++i)
            if (!std::isfinite(samples[i]))
                samples[i] = 0.0f;
    }
    return clip;
}

ClipPtr makeSample(const Clip& source, int first, int end, const Eq& eq, SampleOptions options)
{
    const auto length = source.audio.getNumSamples();
    first = std::clamp(first, 0, length);
    end = std::clamp(end, first, length);
    if (end == first)
        return {};

    auto clip = std::make_shared<Clip>();
    clip->rate = source.rate;
    clip->name = source.name;
    clip->processed = true;
    const auto channels = source.audio.getNumChannels();
    clip->audio.setSize(channels, end - first);

    if (source.processed)
    {
        for (int channel = 0; channel < channels; ++channel)
            clip->audio.copyFrom(channel, 0, source.audio, channel, first, end - first);
    }
    else
    {
        juce::ScopedNoDenormals noDenormals;
        FilterBank bank;
        bank.reset(designFilters(eq, source.rate));
        // Give the minimum-phase filters context before the edit boundary.
        const auto preroll = std::max(0, first - static_cast<int>(source.rate));
        for (int channel = 0; channel < channels; ++channel)
        {
            const auto* in = source.audio.getReadPointer(channel);
            auto* out = clip->audio.getWritePointer(channel);
            for (int i = preroll; i < first; ++i)
                bank.process(channel, in[i]);
            for (int i = first; i < end; ++i)
                out[i - first] = bank.process(channel, in[i]);
        }
    }

    if (options.trim)
    {
        constexpr float threshold = 0.001f; // -60 dBFS
        auto audible = [&](int frame)
        {
            for (int channel = 0; channel < channels; ++channel)
                if (std::abs(clip->audio.getSample(channel, frame)) >= threshold)
                    return true;
            return false;
        };

        auto left = 0;
        auto right = clip->audio.getNumSamples();
        while (left < right && !audible(left)) ++left;
        while (right > left && !audible(right - 1)) --right;
        if (right == left)
            return {};

        for (int channel = 0; channel < channels; ++channel)
        {
            auto* data = clip->audio.getWritePointer(channel);
            std::memmove(data, data + left, static_cast<std::size_t>(right - left) * sizeof(float));
        }
        clip->audio.setSize(channels, right - left, true, true, true);
    }

    if (options.fades)
    {
        const auto frames = clip->audio.getNumSamples();
        const auto fade = std::min(frames / 2, static_cast<int>(source.rate * 0.005));
        for (int channel = 0; channel < channels; ++channel)
        {
            auto* data = clip->audio.getWritePointer(channel);
            for (int i = 0; i < fade; ++i)
            {
                const auto gain = static_cast<float>(i) / static_cast<float>(fade);
                data[i] *= gain;
                data[frames - 1 - i] *= gain;
            }
        }
    }

    if (options.normalize)
    {
        const auto magnitude = clip->audio.getMagnitude(0, clip->audio.getNumSamples());
        if (magnitude > 0.0f)
            clip->audio.applyGain(juce::Decibels::decibelsToGain(-1.0f) / magnitude);
    }
    return clip;
}

std::unique_ptr<juce::AudioFormatWriter> wavWriter(const juce::File& file, double rate,
                                                  int channels, int bits)
{
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (!stream || (bits != 16 && bits != 24 && bits != 32))
        return {};

    juce::WavAudioFormat wav;
    using Options = juce::AudioFormatWriterOptions;
    return wav.createWriterFor(stream, Options{}.withSampleRate(rate).withNumChannels(channels)
                               .withBitsPerSample(bits).withSampleFormat(bits == 32
                                   ? Options::SampleFormat::floatingPoint : Options::SampleFormat::integral));
}

bool saveClip(const Clip& clip, const juce::File& target, int bits)
{
    juce::TemporaryFile temporary(target);
    auto writer = wavWriter(temporary.getFile(), clip.rate, clip.audio.getNumChannels(), bits);
    if (!writer || !writer->writeFromAudioSampleBuffer(clip.audio, 0, clip.audio.getNumSamples()) || !writer->flush())
        return false;
    writer.reset();
    return temporary.overwriteTargetFileWithTemporary();
}

std::unique_ptr<Clip> preparePreview(const Clip& source, double deviceRate)
{
    if (deviceRate < 1000.0)
        return {};

    const auto length = source.audio.getNumSamples();
    const auto ratio = source.rate / deviceRate;
    const auto requested = std::ceil(length / ratio);
    const auto channels = source.audio.getNumChannels();
    if (length == 0 || requested > (64 * 1024 * 1024) / channels)
        return {};

    const auto count = static_cast<int>(requested);
    auto clip = std::make_unique<Clip>();
    clip->rate = deviceRate;
    clip->audio.setSize(channels, count);
    for (int channel = 0; channel < channels; ++channel)
    {
        if (source.rate == deviceRate)
        {
            clip->audio.copyFrom(channel, 0, source.audio, channel, 0, length);
            continue;
        }
        // Render the resampling off the audio callback, including an anti-aliasing filter.
        juce::LagrangeInterpolator interpolator;
        juce::IIRFilter antiAlias;
        if (ratio > 1.0)
        {
            juce::AudioBuffer<float> filtered(1, length);
            filtered.copyFrom(0, 0, source.audio, channel, 0, length);
            antiAlias.setCoefficients(juce::IIRCoefficients::makeLowPass(source.rate, deviceRate * 0.43));
            antiAlias.processSamples(filtered.getWritePointer(0), length);
            interpolator.process(ratio, filtered.getReadPointer(0), clip->audio.getWritePointer(channel),
                                 count, length, 0);
        }
        else
        {
            interpolator.process(ratio, source.audio.getReadPointer(channel), clip->audio.getWritePointer(channel),
                                 count, length, 0);
        }
    }
    return clip;
}
}
