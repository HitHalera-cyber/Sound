#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "Dsp.h"
#include <vector>

namespace sound
{
struct Effects
{
    float highPass{};
    float gate{-80.0f};
    float deEss{};
    float compressor{};
    float limiter{};
    float drive{};
    float chorus{};
    float echo{};
    float echoMs{280.0f};
    float reverb{};
};

struct Processing
{
    Eq eq;
    Effects effects;
    bool bypass{};

    FilterDesign design(double rate) const { return designFilters(eq, rate, effects.highPass); }
};

class EffectsProcessor
{
public:
    void prepare(double sampleRate);
    void set(const Effects& value, bool bypass, bool immediate = false);
    void process(float dryL, float dryR, float& left, float& right) noexcept;

private:
    using Stereo = std::array<float, 2>;
    using Ramp = juce::SmoothedValue<float>;

    void configure(Ramp& ramp, float value, bool immediate);
    Stereo delayed(float frames) const noexcept;
    std::vector<Stereo> delay;
    int writeIndex{}, roomTail{}, roomTailFrames{};
    double rate{48000.0};
    float envelope{}, limiterGain{1.0f}, phase{};
    float followAttack{}, followRelease{}, releaseLimiter{}, splitCoefficient{};
    Stereo low{};
    juce::Reverb room;
    Ramp gateStrength, gateFloor, deEss, compressorStrength, compressorFloor, limiterStrength, ceiling;
    Ramp drive, chorus, echo, echoFrames, reverb, dryMix;
};

class OfflineProcessor
{
public:
    OfflineProcessor(const Processing& processing, double rate)
    {
        bank.reset(processing.design(rate));
        effects.prepare(rate);
        effects.set(processing.effects, processing.bypass, true);
    }

    void process(float& left, float& right)
    {
        const auto dryL = left;
        const auto dryR = right;
        left = bank.process(0, left);
        right = bank.process(1, right);
        effects.process(dryL, dryR, left, right);
    }

private:
    FilterBank bank;
    EffectsProcessor effects;
};
}
