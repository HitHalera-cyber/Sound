#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include "Processing.h"
#include <memory>

namespace sound
{
struct Clip
{
    juce::AudioBuffer<float> audio;
    double rate{48000.0};
    juce::String name;
    bool processed{};
};

using ClipPtr = std::shared_ptr<const Clip>;

struct SampleOptions
{
    bool trim{}, normalize{}, fades{};
};

std::pair<int, int> snapSelection(const Clip& source, int first, int end);
ClipPtr transposeClip(const Clip& source, float pitch, float formants);
ClipPtr readClip(const juce::File& file);
ClipPtr makeSample(const Clip& source, int first, int end, const Processing& processing, SampleOptions options);
std::unique_ptr<juce::AudioFormatWriter> wavWriter(const juce::File& file, double rate,
                                                  int channels, int bits);
bool saveClip(const Clip& clip, const juce::File& target, int bits);
std::unique_ptr<Clip> preparePreview(const Clip& source, double deviceRate);
}
