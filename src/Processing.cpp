#include "Processing.h"

namespace sound
{
void EffectsProcessor::prepare(double sampleRate)
{
    rate = std::max(sampleRate, 1000.0);
    delay.assign(static_cast<std::size_t>(rate * 0.76) + 4, {});
    room.setSampleRate(rate);
    juce::Reverb::Parameters params;
    params.roomSize = 0.63f;
    params.damping = 0.55f;
    params.wetLevel = 0.30f;
    params.dryLevel = 0.0f;
    room.setParameters(params);
    room.reset();
    for (auto* control : {&gateStrength, &gateFloor, &deEss, &compressorStrength, &compressorFloor,
                          &limiterStrength, &ceiling, &drive, &chorus, &echo, &echoFrames, &reverb, &dryMix})
        control->reset(rate, 0.02);
    writeIndex = 0;
    roomTail = 0;
    roomTailFrames = static_cast<int>(rate * 2.0);
    phase = envelope = 0.0f;
    limiterGain = 1.0f;
    low = {};
    followAttack = 1.0f - std::exp(-1.0f / static_cast<float>(rate * 0.003));
    followRelease = 1.0f - std::exp(-1.0f / static_cast<float>(rate * 0.070));
    releaseLimiter = 1.0f - std::exp(-1.0f / static_cast<float>(rate * 0.045));
    splitCoefficient = 1.0f - std::exp(static_cast<float>(-2.0 * pi * std::min(rate * 0.20, 5500.0) / rate));
    set({}, false, true);
}

void EffectsProcessor::configure(Ramp& ramp, float value, bool immediate)
{
    if (immediate)
        ramp.setCurrentAndTargetValue(value);
    else
        ramp.setTargetValue(value);
}

void EffectsProcessor::set(const Effects& value, bool bypass, bool immediate)
{
    const auto dbGain = [](float db) { return std::pow(10.0f, db / 20.0f); };
    configure(gateStrength, value.gate > -80.0f ? 1.0f : 0.0f, immediate);
    configure(gateFloor, dbGain(value.gate), immediate);
    configure(deEss, value.deEss / 100.0f, immediate);
    configure(compressorStrength, value.compressor < 0.0f ? 1.0f : 0.0f, immediate);
    configure(compressorFloor, dbGain(value.compressor), immediate);
    configure(limiterStrength, value.limiter < 0.0f ? 1.0f : 0.0f, immediate);
    configure(ceiling, dbGain(value.limiter), immediate);
    configure(drive, value.drive / 100.0f, immediate);
    configure(chorus, value.chorus / 100.0f, immediate);
    configure(echo, value.echo / 100.0f, immediate);
    configure(echoFrames, static_cast<float>(rate * value.echoMs / 1000.0), immediate);
    configure(reverb, value.reverb / 100.0f, immediate);
    configure(dryMix, bypass ? 1.0f : 0.0f, immediate);
}

EffectsProcessor::Stereo EffectsProcessor::delayed(float frames) const noexcept
{
    const auto length = static_cast<int>(delay.size());
    const auto whole = static_cast<int>(frames);
    const auto start = writeIndex - whole;
    const auto first = start < 0 ? start + length : start;
    const auto second = first == 0 ? length - 1 : first - 1;
    const auto frac = frames - whole;
    return {std::lerp(delay[first][0], delay[second][0], frac),
            std::lerp(delay[first][1], delay[second][1], frac)};
}

void EffectsProcessor::process(float dryL, float dryR, float& left, float& right) noexcept
{
    const auto magnitude = std::max(std::abs(left), std::abs(right));
    envelope += (magnitude - envelope) * (magnitude > envelope ? followAttack : followRelease);
    const auto gateAmount = gateStrength.getNextValue();
    const auto threshold = gateFloor.getNextValue();
    const auto compress = compressorStrength.getNextValue();
    const auto knee = compressorFloor.getNextValue();
    auto gain = 1.0f;
    if (gateAmount > 0.0f)
        gain -= gateAmount * (1.0f - std::clamp((envelope / threshold - 0.3f) / 0.7f, 0.02f, 1.0f));
    if (compress > 0.0f && envelope > knee)
        gain *= std::lerp(1.0f, std::pow(knee / envelope, 2.0f / 3.0f), compress);
    left *= gain;
    right *= gain;

    low[0] += splitCoefficient * (left - low[0]);
    low[1] += splitCoefficient * (right - low[1]);
    const auto highL = left - low[0];
    const auto highR = right - low[1];
    const auto sibilance = std::max(std::abs(highL), std::abs(highR));
    const auto reduction = deEss.getNextValue() * 0.90f * std::clamp((sibilance - 0.035f) * 7.0f, 0.0f, 1.0f);
    left -= highL * reduction;
    right -= highR * reduction;

    const auto saturation = drive.getNextValue();
    if (saturation > 0.0f)
    {
        const auto push = 1.0f + 7.0f * saturation;
        const auto shape = [push](float x)
        {
            x *= push;
            return x / (1.0f + std::abs(x));
        };
        left = std::lerp(left, shape(left), saturation);
        right = std::lerp(right, shape(right), saturation);
    }

    const auto echoWet = echo.getNextValue();
    const auto echoTime = echoFrames.getNextValue();
    const auto chorusWet = chorus.getNextValue();
    Stereo repeat{};
    if (echoWet > 0.0f)
        repeat = delayed(echoTime);

    delay[writeIndex] = {left + 0.34f * echoWet * repeat[0], right + 0.34f * echoWet * repeat[1]};
    if (chorusWet > 0.0f)
    {
        const auto lfo = 1.0f - 4.0f * std::abs(phase - 0.5f);
        const auto leftTap = delayed(static_cast<float>(rate) * (0.014f + 0.004f * lfo))[0];
        const auto rightTap = delayed(static_cast<float>(rate) * (0.014f - 0.004f * lfo))[1];
        left = std::lerp(left, leftTap, 0.55f * chorusWet);
        right = std::lerp(right, rightTap, 0.55f * chorusWet);
    }
    phase += static_cast<float>(0.35 / rate);
    if (phase >= 1.0f) phase -= 1.0f;
    if (++writeIndex == static_cast<int>(delay.size())) writeIndex = 0;
    left += echoWet * repeat[0];
    right += echoWet * repeat[1];

    const auto roomWet = reverb.getNextValue();
    if (roomWet > 0.0f) roomTail = roomTailFrames;
    if (roomTail > 0)
    {
        --roomTail;
        auto roomL = roomWet > 0.0f ? left : 0.0f;
        auto roomR = roomWet > 0.0f ? right : 0.0f;
        room.processStereo(&roomL, &roomR, 1);
        left += roomWet * roomL;
        right += roomWet * roomR;
    }

    const auto limit = limiterStrength.getNextValue();
    const auto cap = ceiling.getNextValue();
    const auto peak = std::max(std::abs(left), std::abs(right));
    const auto target = peak > cap ? cap / peak : 1.0f;
    limiterGain = std::min(target, limiterGain + (1.0f - limiterGain) * releaseLimiter);
    left *= std::lerp(1.0f, limiterGain, limit);
    right *= std::lerp(1.0f, limiterGain, limit);

    const auto bypass = dryMix.getNextValue();
    left = std::lerp(left, dryL, bypass);
    right = std::lerp(right, dryR, bypass);
}
}
