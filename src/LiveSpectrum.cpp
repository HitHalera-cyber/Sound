#include "LiveSpectrum.h"

namespace sound
{
LiveSpectrum::LiveSpectrum()
{
    addAndMakeVisible(disclosure);
    disclosure.setTooltip(ru("Показывает сигнал выбранного входа до применения эффектов."));
    disclosure.onClick = [this]
    {
        expanded = !expanded;
        disclosure.setButtonText(expanded ? ru("Свернуть") : ru("Развернуть"));
        if (onToggle) onToggle();
    };
}

void LiveSpectrum::setInputAvailable(bool next)
{
    if (available == next) return;
    available = next;
    if (!available) input = {};
    if (expanded) repaint();
}

void LiveSpectrum::update(AudioEngine::InputView view)
{
    input = std::move(view);
    if (expanded) repaint();
}

void LiveSpectrum::resized()
{
    disclosure.setBounds(getLocalBounds().removeFromTop(31).reduced(12, 4).removeFromRight(100));
}

void LiveSpectrum::paint(juce::Graphics& g)
{
    const juce::Colour surface{0xff1d1e24}, plot{0xff18191e}, edge{0xff32343f};
    const juce::Colour primary{0xffeeedf2}, secondary{0xffa4a5b4}, mint{0xff76e3c2};
    g.setColour(surface);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), 9.0f);
    auto top = getLocalBounds().removeFromTop(31).withTrimmedLeft(14).withTrimmedRight(123);
    g.setColour(primary);
    g.setFont(juce::Font(juce::FontOptions(14.0f, juce::Font::bold)));
    g.drawText(ru("Спектр живого входа"), top.removeFromLeft(167), juce::Justification::centredLeft);
    g.setColour(secondary);
    g.setFont(juce::Font(juce::FontOptions(11.5f)));
    g.drawFittedText(available ? ru("До эффектов") : ru("Вход недоступен"), top, juce::Justification::centredLeft, 1);
    if (!expanded) return;

    auto graph = getLocalBounds().withTrimmedTop(31).reduced(14, 0).withTrimmedBottom(19);
    if (graph.isEmpty()) return;
    g.setColour(plot);
    g.fillRect(graph);
    if (input.rate <= 0 || !available)
    {
        g.setColour(secondary);
        g.drawText(available ? ru("Ожидание сигнала…") : ru("Выбери микрофон в «Вход / выход»"),
                   graph, juce::Justification::centred);
        return;
    }

    const auto span = maximumHz(input.rate) / minimumHz;
    for (const auto hz : {50.0, 100.0, 500.0, 1000.0, 5000.0, 10000.0})
    {
        if (hz >= maximumHz(input.rate)) continue;
        const auto x = graph.getX() + juce::roundToInt(graph.getWidth() * std::log(hz / minimumHz) / std::log(span));
        g.setColour(edge);
        g.drawVerticalLine(x, static_cast<float>(graph.getY()), static_cast<float>(graph.getBottom()));
        g.setColour(secondary);
        const auto label = hz < 1000.0 ? juce::String(static_cast<int>(hz)) + ru(" Гц")
            : juce::String(static_cast<int>(hz / 1000.0)) + ru(" кГц");
        g.drawText(label, x - 26, graph.getBottom() + 1, 52, 16, juce::Justification::centred);
    }

    juce::Path line;
    for (int bin = 0; bin < frequencyBands; ++bin)
    {
        const auto x = static_cast<float>(graph.getX()) + graph.getWidth() * (bin / static_cast<float>(frequencyBands - 1));
        const auto dbLevel = std::min(1.0f, input.spectrum[bin] / 245.0f);
        const auto y = graph.getBottom() - dbLevel * graph.getHeight();
        if (bin == 0) line.startNewSubPath(x, y);
        else line.lineTo(x, y);
    }
    auto fill = line;
    fill.lineTo(graph.getBottomRight().toFloat());
    fill.lineTo(graph.getBottomLeft().toFloat());
    fill.closeSubPath();
    g.setColour(mint.withAlpha(0.10f));
    g.fillPath(fill);
    g.setColour(mint);
    g.strokePath(line, juce::PathStrokeType(1.3f));
}
}
