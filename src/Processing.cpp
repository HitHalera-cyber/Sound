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
                          &limiterStrength, &ceiling, &drive, &chorus, &echo, &echoFrames, &reverb})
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
    set({}, true);
}

void EffectsProcessor::configure(Ramp& ramp, float value, bool immediate)
{
    if (immediate)
        ramp.setCurrentAndTargetValue(value);
    else
        ramp.setTargetValue(value);
}

void EffectsProcessor::set(const Effects& value, bool immediate)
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

void EffectsProcessor::process(float& left, float& right, float automatedDrive, float automatedReverb) noexcept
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

    const auto driveSetting = drive.getNextValue();
    const auto saturation = automatedDrive >= 0.0f ? automatedDrive : driveSetting;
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

    const auto roomSetting = reverb.getNextValue();
    const auto roomWet = automatedReverb >= 0.0f ? automatedReverb : roomSetting;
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
}

void DynamicEq::prepare(double sampleRate)
{
    rate = std::max(sampleRate, 1000.0);
    state = {};
    envelope = attenuation = 0.0f;
    for (auto* control : {&amount, &frequency, &damping}) control->reset(rate, 0.02);
    set({}, true);
}

void DynamicEq::set(DynamicBand band, bool immediate)
{
    const auto setRamp = [immediate](auto& ramp, float value)
    {
        if (immediate) ramp.setCurrentAndTargetValue(value);
        else ramp.setTargetValue(value);
    };
    setRamp(amount, band.enabled ? 1.0f - std::pow(10.0f, -band.reduction / 20.0f) : 0.0f);
    setRamp(frequency, static_cast<float>(std::tan(pi * std::clamp<double>(band.hz, 20.0, rate * 0.45) / rate)));
    setRamp(damping, 1.0f / band.q);
    threshold = std::pow(10.0f, band.threshold / 20.0f);
    attack = 1.0f - std::exp(-1000.0f / static_cast<float>(band.attackMs * rate));
    release = 1.0f - std::exp(-1000.0f / static_cast<float>(band.releaseMs * rate));
}

void DynamicEq::process(float& left, float& right) noexcept
{
    const auto depth = amount.getNextValue();
    const auto g = frequency.getNextValue();
    const auto k = damping.getNextValue();
    if (depth <= 0.0f)
    {
        if (attenuation > 0.0f || envelope > 0.0f)
        {
            state = {};
            envelope = attenuation = 0.0f;
        }
        return;
    }

    // Topology-preserving state-variable filter. k normalizes band-pass gain at the center.
    const auto a = 1.0f / (1.0f + g * (g + k));
    const auto band = [a, g, k](State& memory, float input)
    {
        const auto v = a * (memory.z1 + g * (input - memory.z2));
        const auto low = memory.z2 + g * v;
        memory.z1 = 2.0f * v - memory.z1;
        memory.z2 = 2.0f * low - memory.z2;
        return k * v;
    };
    const auto l = band(state[0], left);
    const auto r = band(state[1], right);
    const auto peak = std::max(std::abs(l), std::abs(r));
    envelope += (peak - envelope) * (peak > envelope ? attack : release);
    const auto target = depth * std::clamp((envelope - threshold) / threshold, 0.0f, 1.0f);
    attenuation += (target - attenuation) * (target > attenuation ? attack : release);
    left -= l * attenuation;
    right -= r * attenuation;
}

void RoutingProcessor::prepare(double rate)
{
    main.prepare(rate);
    parallel.prepare(rate);
    dynamics.prepare(rate);
    for (auto* control : {&dryLevel, &mainLevel, &parallelLevel, &bypass}) control->reset(rate, 0.02);
    set({}, true);
}

void RoutingProcessor::set(const RoutingSettings& settings, bool immediate)
{
    main.set(settings.effects, immediate);
    parallel.set(settings.parallelEffects, immediate);
    dynamics.set(settings.dynamic, immediate);
    const auto setRamp = [immediate](auto& ramp, float value)
    {
        if (immediate) ramp.setCurrentAndTargetValue(value);
        else ramp.setTargetValue(value);
    };
    setRamp(dryLevel, settings.mix.dry * 0.01f);
    setRamp(mainLevel, settings.mix.main * 0.01f);
    setRamp(parallelLevel, settings.mix.parallel * 0.01f);
    setRamp(bypass, settings.bypass ? 1.0f : 0.0f);
}

void RoutingProcessor::process(float dryL, float dryR, float& left, float& right, const AutomationValues* values) noexcept
{
    const auto automated = [values](AutomationTarget target, float fallback)
    {
        if (values == nullptr) return fallback;
        const auto value = (*values)[static_cast<int>(target)];
        return value >= 0.0f ? value : fallback;
    };
    const auto dry = automated(AutomationTarget::dry, dryLevel.getNextValue());
    const auto mainGain = automated(AutomationTarget::main, mainLevel.getNextValue());
    const auto parallelGain = automated(AutomationTarget::parallel, parallelLevel.getNextValue());
    const auto dryMix = bypass.getNextValue();
    auto extraL = dryL;
    auto extraR = dryR;

    dynamics.process(left, right);
    main.process(left, right, automated(AutomationTarget::drive, -1.0f), automated(AutomationTarget::reverb, -1.0f));
    if (parallelGain > 0.0f)
        parallel.process(extraL, extraR);
    const auto fader = automated(AutomationTarget::output, -1.0f);
    const auto output = fader < 0.0f ? 1.0f : outputGain(fader);
    left = std::lerp(output * (dry * dryL + mainGain * left + parallelGain * extraL), dryL, dryMix);
    right = std::lerp(output * (dry * dryR + mainGain * right + parallelGain * extraR), dryR, dryMix);
}

OfflineProcessor::OfflineProcessor(const Processing& processing, double rate, int frames, int firstFrame)
    : automation(processing.automation), position(firstFrame), length(std::max(1, frames - 1)),
      automated(frames > 0 && std::any_of(automation.begin(), automation.end(), [](const auto& lane) { return lane.count > 0; }))
{
    bank.reset(processing.design(rate));
    routing.prepare(rate);
    routing.set(processing, true);
}

void OfflineProcessor::process(float& left, float& right)
{
    const auto dryL = left;
    const auto dryR = right;
    left = bank.process(0, left);
    right = bank.process(1, right);
    if (!automated)
    {
        routing.process(dryL, dryR, left, right);
        return;
    }

    AutomationValues values;
    const auto time = static_cast<float>(position++) / length;
    for (int i = 0; i < automationTargetCount; ++i)
        values[i] = automation[i].at(time);
    routing.process(dryL, dryR, left, right, &values);
}
}
