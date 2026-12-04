#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Processing.h"
#include <functional>
#include <optional>

namespace sound
{
struct EffectControl
{
    const char* key;
    const char* label;
    const char* units;
    float Effects::*member;
    float min, max;
};

inline constexpr std::array effectControls{
    EffectControl{"highPass", "Срез низких частот", " Гц", &Effects::highPass, 0, 360},
    EffectControl{"gate", "Порог гейта", " дБ", &Effects::gate, -80, -12},
    EffectControl{"deEss", "Деэссер", " %", &Effects::deEss, 0, 100},
    EffectControl{"compressor", "Порог компрессора (3:1)", " дБ", &Effects::compressor, -60, 0},
    EffectControl{"limiter", "Потолок лимитера", " дБ", &Effects::limiter, -18, 0},
    EffectControl{"drive", "Сатурация", " %", &Effects::drive, 0, 100},
    EffectControl{"chorus", "Хорус", " %", &Effects::chorus, 0, 100},
    EffectControl{"echo", "Эхо", " %", &Effects::echo, 0, 100},
    EffectControl{"echoMs", "Время эха", " мс", &Effects::echoMs, 30, 750},
    EffectControl{"reverb", "Реверберация", " %", &Effects::reverb, 0, 100}
};

class EffectsPanel final : public juce::Component
{
public:
    explicit EffectsPanel(bool withHighPass = true);
    void set(const Effects& value);
    void resized() override;
    std::function<void(const Effects&)> onChange;

private:
    Effects current;
    bool highPassVisible;
    std::array<juce::Label, effectControls.size()> labels;
    std::array<juce::Slider, effectControls.size()> sliders;
    juce::Label voice, tone;
};

bool savePreset(const Processing& processing, const juce::File& path);
std::optional<Processing> loadPreset(const juce::File& path);
}
