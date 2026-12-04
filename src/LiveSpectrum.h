#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "AudioEngine.h"
#include "Russian.h"
#include <functional>

namespace sound
{
class LiveSpectrum final : public juce::Component
{
public:
    LiveSpectrum();
    bool isExpanded() const { return expanded; }
    int preferredHeight() const { return expanded ? 104 : 32; }
    void setInputAvailable(bool available);
    void update(AudioEngine::InputView view);
    void paint(juce::Graphics&) override;
    void resized() override;

    std::function<void()> onToggle;

private:
    juce::TextButton disclosure{ru("Свернуть")};
    AudioEngine::InputView input;
    bool available{}, expanded{true};
};
}
