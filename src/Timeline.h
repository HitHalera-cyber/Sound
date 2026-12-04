#pragma once

#include "Clips.h"
#include <juce_dsp/juce_dsp.h>
#include <vector>

namespace sound
{
constexpr int fftOrder = 13;
constexpr int fftSize = 1 << fftOrder;
constexpr int historyColumns = 300;
constexpr int frequencyBands = 360;
constexpr double columnSeconds = 0.04;

struct Column
{
    std::array<std::uint8_t, frequencyBands> spectrum{};
    float low{}, high{};
};

struct Timeline
{
    std::vector<Column> columns;
    double rate{48000.0};
    double seconds{};
    bool live{};
};

struct Frame
{
    std::int64_t index{};
    float left{}, right{}, rawLeft{}, rawRight{};
    int rate{};
};

class Spectrum
{
public:
    void reset();
    void push(float left, float right);
    void render(Column&, double rate);

private:
    juce::dsp::FFT fft{fftOrder};
    juce::dsp::WindowingFunction<float> window{fftSize, juce::dsp::WindowingFunction<float>::hann, false};
    std::array<std::array<float, fftSize>, channelCount> samples{};
    std::array<float, fftSize / 2 + 1> peaks{};
    std::array<float, fftSize * 2> work{};
    int next{};
};

Timeline buildTimeline(const Clip& clip, const Processing& processing);
int frequencyBand(double hz, double rate);
}
