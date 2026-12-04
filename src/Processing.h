#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "Dsp.h"
#include "Automation.h"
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

struct DynamicBand
{
    bool enabled{};
    float hz{2500.0f};
    float q{3.0f};
    float threshold{-24.0f};
    float reduction{12.0f};
    float attackMs{5.0f};
    float releaseMs{90.0f};
};

struct MixLevels
{
    float dry{};
    float main{100.0f};
    float parallel{};
};

struct RoutingSettings
{
    Effects effects;
    bool bypass{};
    DynamicBand dynamic;
    Effects parallelEffects;
    MixLevels mix;
};

struct Processing : RoutingSettings
{
    Eq eq;
    Automation automation;

    FilterDesign design(double rate) const { return designFilters(eq, rate, effects.highPass); }
};

class EffectsProcessor
{
public:
    void prepare(double sampleRate);
    void set(const Effects& value, bool immediate = false);
    void process(float& left, float& right, float automatedDrive = -1.0f, float automatedReverb = -1.0f) noexcept;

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
    Ramp drive, chorus, echo, echoFrames, reverb;
};

class DynamicEq
{
public:
    void prepare(double sampleRate);
    void set(DynamicBand band, bool immediate);
    void process(float& left, float& right) noexcept;

private:
    struct State { float z1{}, z2{}; };
    std::array<State, 2> state{};
    juce::SmoothedValue<float> amount, frequency, damping;
    float envelope{}, attenuation{}, threshold{0.063f};
    float attack{}, release{};
    double rate{48000.0};
};

class RoutingProcessor
{
public:
    void prepare(double rate);
    void set(const RoutingSettings& settings, bool immediate = false);
    void process(float dryL, float dryR, float& left, float& right, const AutomationValues* automation = nullptr) noexcept;

private:
    EffectsProcessor main, parallel;
    DynamicEq dynamics;
    juce::SmoothedValue<float> dryLevel, mainLevel, parallelLevel, bypass;
};

class OfflineProcessor
{
public:
    OfflineProcessor(const Processing&, double rate, int frames = 0, int firstFrame = 0);
    void process(float& left, float& right);

private:
    FilterBank bank;
    RoutingProcessor routing;
    Automation automation;
    int position{}, length{};
    bool automated{};
};
}
