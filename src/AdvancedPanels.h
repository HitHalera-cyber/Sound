#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Processing.h"
#include "SpectralTools.h"
#include "Russian.h"
#include <functional>

namespace sound
{
struct DynamicControl
{
    const char* key;
    const char* label;
    const char* unit;
    float DynamicBand::*member;
    float min, max, step;
};

inline constexpr std::array dynamicControls{
    DynamicControl{"hz", "Центр полосы", " Гц", &DynamicBand::hz, 20, 20000, 1},
    DynamicControl{"q", "Добротность Q", "", &DynamicBand::q, 0.5f, 20, 0.1f},
    DynamicControl{"threshold", "Порог", " дБFS", &DynamicBand::threshold, -70, -3, 1},
    DynamicControl{"reduction", "Макс. приглушение", " дБ", &DynamicBand::reduction, 1, 24, 1},
    DynamicControl{"attack", "Атака", " мс", &DynamicBand::attackMs, 1, 100, 1},
    DynamicControl{"release", "Восстановление", " мс", &DynamicBand::releaseMs, 10, 500, 1}
};

inline constexpr std::array mixLevels{&MixLevels::dry, &MixLevels::main, &MixLevels::parallel};

class DynamicsPanel final : public juce::Component
{
public:
    DynamicsPanel();
    void set(DynamicBand, MixLevels);
    void resized() override;
    std::function<void(DynamicBand, MixLevels)> onChange;
    std::function<void()> onParallel;

private:
    void publish();
    std::array<juce::Label, dynamicControls.size() + mixLevels.size()> labels;
    std::array<juce::Slider, dynamicControls.size() + mixLevels.size()> sliders;
    juce::ToggleButton enabled{ru("Включить динамический ЭК")};
    juce::TextButton parallel{ru("Эффекты второй цепочки")};
    juce::Label explanation;
};

class AutomationPanel final : public juce::Component
{
public:
    AutomationPanel();
    void set(const Automation&, double seconds);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    std::function<void(const Automation&)> onChange;

private:
    int laneIndex() const;
    void publish();
    juce::Point<float> place(AutomationPoint) const;
    AutomationPoint valueAt(juce::Point<float>) const;
    juce::String label(float normalized) const;
    juce::ComboBox lanes;
    juce::TextButton clear{ru("Очистить дорожку")};
    juce::Label hint;
    juce::Rectangle<int> graph;
    Automation values;
    double duration{};
    int dragging{-1};
};

class TexturePanel final : public juce::Component
{
public:
    TexturePanel();
    void setSelection(bool selected);
    void resized() override;
    std::function<void(bool freeze, GrainOptions, float duration)> onApply;

private:
    void updateMode();
    juce::ComboBox mode;
    juce::Label hint;
    std::array<juce::Label, 5> labels;
    std::array<juce::Slider, 5> sliders;
    juce::TextButton apply{ru("Создать звук")};
    bool selected{};
};
}
