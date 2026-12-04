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

std::pair<int, int> snapSelection(const Clip& source, int first, int end)
{
    const auto frames = source.audio.getNumSamples();
    if (frames < 2)
        return {first, end};
    const auto window = std::min(static_cast<int>(source.rate * 0.006), (end - first) / 3);
    const auto snap = [&](int index)
    {
        if (index == 0 || index == frames)
            return index;
        auto best = index;
        auto bestScore = std::numeric_limits<float>::max();
        const auto* left = source.audio.getReadPointer(0);
        const auto* right = source.audio.getReadPointer(source.audio.getNumChannels() - 1);
        for (int i = std::max(1, index - window); i <= std::min(frames - 1, index + window); ++i)
        {
            if ((left[i - 1] < 0.0f) == (left[i] < 0.0f) && left[i] != 0.0f)
                continue;
            const auto score = std::abs(left[i]) + std::abs(right[i]) + 0.00015f * std::abs(i - index);
            if (score < bestScore)
            {
                best = i;
                bestScore = score;
            }
        }
        return best;
    };
    return {snap(first), snap(end)};
}

ClipPtr makeSample(const Clip& source, int first, int end, const Processing& processing, SampleOptions options)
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
        const auto preroll = std::max(0, first - static_cast<int>(source.rate * 2.0));
        OfflineProcessor processor(processing, source.rate, length, preroll);
        const auto* inL = source.audio.getReadPointer(0);
        const auto* inR = source.audio.getReadPointer(channels - 1);
        auto* outL = clip->audio.getWritePointer(0);
        auto* outR = channels > 1 ? clip->audio.getWritePointer(1) : nullptr;
        for (int frame = preroll; frame < end; ++frame)
        {
            auto left = inL[frame];
            auto right = inR[frame];
            processor.process(left, right);
            if (frame >= first)
            {
                outL[frame - first] = left;
                if (outR != nullptr) outR[frame - first] = right;
            }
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
