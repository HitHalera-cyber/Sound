#include "Workspace.h"

namespace sound
{
namespace
{
const juce::Colour panel{0xff1d1e24}, plot{0xff18191e}, edge{0xff32343f};
const juce::Colour ink{0xffeeedf2}, quietInk{0xff808395}, mint{0xff76e3c2}, lavender{0xffb7a5fc};

juce::Font font(float height, bool bold = false)
{
    return juce::Font(juce::FontOptions(height, bold ? juce::Font::bold : juce::Font::plain));
}

void heading(juce::Graphics& g, juce::String text, juce::Rectangle<int> r)
{
    g.setColour(ink);
    g.setFont(font(14.0f, true));
    g.drawText(text, r, juce::Justification::centredLeft);
}

juce::String frequencyText(double hz)
{
    return hz < 1000.0 ? juce::String(juce::roundToInt(hz)) + ru(" Гц")
                        : juce::String(hz / 1000.0, std::fmod(hz, 1000.0) < 0.1 ? 0 : 1) + ru(" кГц");
}

}

void Plots::setTimeline(Timeline next)
{
    timeline = std::move(next);
    design = designFilters(eq, timeline.rate);
    updateImage();
    repaint();
}

void Plots::setEq(const Eq& next, int selected)
{
    eq = next;
    selectedZone = selected;
    design = designFilters(eq, timeline.rate);
    repaint();
}

void Plots::setTool(Tool mode)
{
    tool = mode;
    gesture = Gesture::none;
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    repaint();
}

void Plots::setLogarithmic(bool useLog)
{
    logarithmic = useLog;
    updateImage();
    repaint();
}

void Plots::clearSelection()
{
    timeStart = timeEnd = 0.0;
    repaint();
}

void Plots::setPlayhead(double unit)
{
    if (playhead == unit)
        return;
    playhead = unit;
    repaint();
}

std::pair<double, double> Plots::range() const
{
    if (std::abs(timeStart - timeEnd) < 0.001)
        return {0.0, 1.0};
    return std::minmax(timeStart, timeEnd);
}

double Plots::frequency(double unit) const
{
    const auto high = maximumHz(timeline.rate);
    return logarithmic ? minimumHz * std::pow(high / minimumHz, unit)
                       : minimumHz + (high - minimumHz) * unit;
}

float Plots::position(double hz) const
{
    const auto high = maximumHz(timeline.rate);
    return static_cast<float>(logarithmic ? std::log(hz / minimumHz) / std::log(high / minimumHz)
                                         : (hz - minimumHz) / (high - minimumHz));
}

double Plots::unitX(juce::Point<float> pt, juce::Rectangle<int> rect) const
{
    return std::clamp((pt.x - rect.getX()) / rect.getWidth(), 0.0f, 1.0f);
}

double Plots::unitY(juce::Point<float> pt) const
{
    return std::clamp((spectrogramArea.getBottom() - pt.y) / spectrogramArea.getHeight(), 0.0f, 1.0f);
}

void Plots::updateImage()
{
    constexpr auto height = 220;
    const auto count = static_cast<int>(timeline.columns.size());
    if (count == 0)
    {
        spectrogramImage = {};
        return;
    }

    if (!spectrogramImage.isValid() || spectrogramImage.getWidth() != count)
        spectrogramImage = juce::Image(juce::Image::RGB, count, height, false);
    static const auto palette = []
    {
        std::array<juce::PixelRGB, 256> colours;
        for (int i = 0; i < 256; ++i)
        {
            const auto v = i / 255.0f;
            auto colour = v < 0.42f ? plot.interpolatedWith(juce::Colour(0xff563481), v / 0.42f)
              : (v < 0.76f ? juce::Colour(0xff563481).interpolatedWith(juce::Colour(0xffdf6395), (v - 0.42f) / 0.34f)
                           : juce::Colour(0xffdf6395).interpolatedWith(juce::Colour(0xffffd39e), (v - 0.76f) / 0.24f));
            colours[static_cast<std::size_t>(i)].set(colour.getPixelARGB());
        }
        return colours;
    }();

    juce::Image::BitmapData pixels(spectrogramImage, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < height; ++y)
    {
        const auto band = frequencyBand(frequency(1.0 - y / (height - 1.0)), timeline.rate);
        auto* row = pixels.getLinePointer(y);
        for (int x = 0; x < count; ++x)
        {
            const auto value = timeline.columns[static_cast<std::size_t>(x)].spectrum[static_cast<std::size_t>(band)];
            std::memcpy(row + x * pixels.pixelStride, &palette[value], sizeof(juce::PixelRGB));
        }
    }
}

void Plots::resized()
{
    auto area = getLocalBounds();
    spectrumPanel = area.removeFromTop(juce::roundToInt(getHeight() * 0.43));
    area.removeFromTop(9);
    wavePanel = area.removeFromBottom(juce::roundToInt(getHeight() * 0.22));
    area.removeFromBottom(9);
    spectrogramPanel = area;
    const auto inner = [](juce::Rectangle<int> bounds)
    {
        bounds.removeFromLeft(55);
        bounds.removeFromRight(18);
        bounds.removeFromTop(34);
        bounds.removeFromBottom(26);
        return bounds;
    };
    spectrumArea = inner(spectrumPanel);
    spectrogramArea = inner(spectrogramPanel);
    waveArea = inner(wavePanel);
}

void Plots::paintFrequencyGrid(juce::Graphics& g) const
{
    constexpr std::array<double, 10> logTicks{20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000};
    constexpr std::array<double, 10> linearTicks{20, 2000, 4000, 6000, 8000, 10000, 12000, 14000, 16000, 20000};
    const auto& ticks = logarithmic ? logTicks : linearTicks;
    g.setFont(font(10.5f));
    float last{-100.0f};
    for (auto hz : ticks)
    {
        if (hz > maximumHz(timeline.rate))
            continue;
        const auto x = spectrumArea.getX() + position(hz) * spectrumArea.getWidth();
        g.setColour(edge);
        g.drawVerticalLine(juce::roundToInt(x), static_cast<float>(spectrumArea.getY()), static_cast<float>(spectrumArea.getBottom()));
        if (x - last >= 37.0f)
        {
            g.setColour(quietInk);
            g.drawText(frequencyText(hz), juce::roundToInt(x) - 25, spectrumArea.getBottom() + 3, 50, 16, juce::Justification::centred);
            last = x;
        }
    }

    for (int db = 0; db >= -96; db -= 24)
    {
        const auto y = spectrumArea.getY() - db * spectrumArea.getHeight() / 96;
        g.setColour(edge);
        g.drawHorizontalLine(y, static_cast<float>(spectrumArea.getX()), static_cast<float>(spectrumArea.getRight()));
        g.setColour(quietInk);
        g.drawText(juce::String(db), spectrumPanel.getX() + 12, y - 7, 35, 14, juce::Justification::centredRight);
    }

    for (double hz : {50.0, 200.0, 1000.0, 5000.0, 15000.0})
    {
        if (hz > maximumHz(timeline.rate))
            continue;
        const auto y = spectrogramArea.getBottom() - juce::roundToInt(position(hz) * spectrogramArea.getHeight());
        if (logarithmic || hz == 1000.0 || hz >= 5000.0)
        {
            g.setColour(quietInk);
            g.drawText(frequencyText(hz), spectrogramPanel.getX() + 4, y - 7, 47, 14, juce::Justification::centredRight);
        }
    }
}

void Plots::paintSelections(juce::Graphics& g) const
{
    auto drawBand = [&](double low, double high, juce::Colour tint)
    {
        const auto x0 = std::clamp(position(low), 0.0f, 1.0f);
        const auto x1 = std::clamp(position(high), 0.0f, 1.0f);
        const juce::Rectangle<float> vertical(spectrumArea.getX() + x0 * spectrumArea.getWidth(),
             static_cast<float>(spectrumArea.getY()), (x1 - x0) * spectrumArea.getWidth(), static_cast<float>(spectrumArea.getHeight()));
        const juce::Rectangle<float> horizontal(static_cast<float>(spectrogramArea.getX()),
             spectrogramArea.getBottom() - x1 * spectrogramArea.getHeight(),
             static_cast<float>(spectrogramArea.getWidth()), (x1 - x0) * spectrogramArea.getHeight());
        g.setColour(tint.withAlpha(0.13f));
        g.fillRect(vertical);
        g.fillRect(horizontal);
        g.setColour(tint.withAlpha(0.7f));
        g.drawRect(vertical);
        g.drawRect(horizontal);
    };

    for (int index = 0; index < eq.count; ++index)
    {
        const auto& zone = eq.zones[index];
        drawBand(zone.low, zone.high, index == selectedZone ? lavender : quietInk);
    }
    if (gesture == Gesture::horizontalBand || gesture == Gesture::verticalBand)
        drawBand(frequency(std::min(bandStart, bandEnd)), frequency(std::max(bandStart, bandEnd)), lavender);

    for (auto rect : {spectrogramArea, waveArea})
    {
        if (timeStart != timeEnd)
        {
            const auto left = rect.getX() + static_cast<float>(std::min(timeStart, timeEnd)) * rect.getWidth();
            const auto width = static_cast<float>(std::abs(timeStart - timeEnd)) * rect.getWidth();
            const juce::Rectangle<float> highlight(left, static_cast<float>(rect.getY()), width, static_cast<float>(rect.getHeight()));
            g.setColour(mint.withAlpha(0.18f));
            g.fillRect(highlight);
            g.setColour(mint);
            g.drawRect(highlight);
        }
        if (playhead >= 0.0 && playhead <= 1.0)
        {
            g.setColour(ink);
            g.drawVerticalLine(rect.getX() + juce::roundToInt(playhead * rect.getWidth()),
                               static_cast<float>(rect.getY()), static_cast<float>(rect.getBottom()));
        }
    }
}

void Plots::paint(juce::Graphics& g)
{
    for (const auto& [bounds, name] : {std::pair{spectrumPanel, ru("Спектр")},
                                      std::pair{spectrogramPanel, ru("Спектрограмма")}, std::pair{wavePanel, ru("Волновая форма")}})
    {
        g.setColour(panel);
        g.fillRoundedRectangle(bounds.toFloat(), 9.0f);
        heading(g, name, bounds.withHeight(32).withTrimmedLeft(16));
    }

    g.setColour(plot);
    g.fillRect(spectrumArea);
    g.fillRect(spectrogramArea);
    g.fillRect(waveArea);
    g.setColour(quietInk);
    g.setFont(font(11.0f));
    g.drawText(ru("FFT 8192  /  дБFS"), spectrumPanel.withHeight(32).withTrimmedRight(16), juce::Justification::centredRight);
    if (spectrogramImage.isValid())
    {
        g.setImageResamplingQuality(juce::Graphics::lowResamplingQuality);
        g.drawImage(spectrogramImage, spectrogramArea.toFloat());
    }
    paintFrequencyGrid(g);

    if (!timeline.columns.empty() && spectrumArea.getWidth() > 0)
    {
        const auto count = static_cast<int>(timeline.columns.size());
        auto unit = timeline.live ? 1.0 : 0.5;
        if (playhead >= 0.0)
            unit = playhead;
        else if (timeStart != timeEnd)
            unit = (timeStart + timeEnd) * 0.5;
        const auto& spectrum = timeline.columns[static_cast<std::size_t>(std::clamp(static_cast<int>(unit * count), 0, count - 1))].spectrum;
        juce::Path outline;
        for (int x = 0; x <= spectrumArea.getWidth(); ++x)
        {
            const auto hz = frequency(static_cast<double>(x) / spectrumArea.getWidth());
            const auto magnitude = spectrum[static_cast<std::size_t>(frequencyBand(hz, timeline.rate))] / 245.0f;
            const auto y = spectrumArea.getBottom() - std::clamp(magnitude, 0.0f, 1.0f) * spectrumArea.getHeight();
            if (x == 0) outline.startNewSubPath(static_cast<float>(spectrumArea.getX()), y);
            else outline.lineTo(static_cast<float>(spectrumArea.getX() + x), y);
        }
        auto fill = outline;
        fill.lineTo(spectrumArea.getBottomRight().toFloat());
        fill.lineTo(spectrumArea.getBottomLeft().toFloat());
        fill.closeSubPath();
        g.setGradientFill(juce::ColourGradient(mint.withAlpha(0.24f), 0.0f, static_cast<float>(spectrumArea.getY()),
                                               mint.withAlpha(0.02f), 0.0f, static_cast<float>(spectrumArea.getBottom()), false));
        g.fillPath(fill);
        g.setColour(mint);
        g.strokePath(outline, juce::PathStrokeType(1.35f));

        const auto middle = static_cast<float>(waveArea.getCentreY());
        const auto amplitude = waveArea.getHeight() * 0.5f;
        g.setColour(edge);
        g.drawHorizontalLine(waveArea.getCentreY(), static_cast<float>(waveArea.getX()), static_cast<float>(waveArea.getRight()));
        g.setColour(mint);
        for (int x = 0; x < waveArea.getWidth(); ++x)
        {
            const auto& column = timeline.columns[static_cast<std::size_t>(x * count / waveArea.getWidth())];
            g.drawVerticalLine(waveArea.getX() + x, middle - std::min(1.0f, column.high) * amplitude,
                                middle - std::max(-1.0f, column.low) * amplitude);
        }
    }

    paintSelections(g);
    if (eq.count != 0 || design.count != 0 || tool == Tool::draw)
    {
        juce::Path response;
        for (int step = 0; step <= 240; ++step)
        {
            const auto unit = step / 240.0;
            const auto db = juce::Decibels::gainToDecibels(design.response(frequency(unit), timeline.rate), -60.0);
            const auto positionY = static_cast<float>(std::clamp((12.0 - db) / 72.0, 0.0, 1.0));
            const juce::Point<float> pt{spectrumArea.getX() + static_cast<float>(unit) * spectrumArea.getWidth(),
                                       spectrumArea.getY() + positionY * spectrumArea.getHeight()};
            if (step == 0) response.startNewSubPath(pt);
            else response.lineTo(pt);
        }
        g.setColour(lavender);
        g.strokePath(response, juce::PathStrokeType(1.6f));
        g.setFont(font(10.5f));
        g.drawText(ru("ЭК  +12 / −60 дБ"), spectrumPanel.withHeight(32).withTrimmedLeft(94), juce::Justification::centredLeft);
    }

    g.setColour(quietInk);
    g.setFont(font(10.5f));
    for (const auto rect : {spectrogramArea, waveArea})
    {
        for (int tick = 0; tick <= 4; ++tick)
        {
            const auto centre = rect.getX() + rect.getWidth() * tick / 4;
            g.drawText(juce::String(timeline.seconds * tick / 4.0, 2) + ru(" с"), centre - 25, rect.getBottom() + 3,
                       50, 16, juce::Justification::centred);
        }
    }
}

void Plots::mouseDown(const juce::MouseEvent& event)
{
    const auto pt = event.position;
    if (waveArea.contains(event.getPosition()) || (tool == Tool::region && spectrogramArea.contains(event.getPosition())))
    {
        if (beginRegion && !beginRegion())
            return;
        gesture = Gesture::time;
        timeStart = timeEnd = unitX(pt, waveArea);
    }
    else if (tool == Tool::band && spectrumArea.contains(event.getPosition()))
    {
        gesture = Gesture::horizontalBand;
        bandStart = bandEnd = unitX(pt, spectrumArea);
    }
    else if (tool == Tool::band && spectrogramArea.contains(event.getPosition()))
    {
        gesture = Gesture::verticalBand;
        bandStart = bandEnd = unitY(pt);
    }
    else if (tool == Tool::draw && spectrumArea.contains(event.getPosition()))
    {
        gesture = Gesture::curve;
        previousPoint = -1;
        updateGesture(pt);
    }
    repaint();
}

void Plots::updateGesture(juce::Point<float> pt)
{
    switch (gesture)
    {
        case Gesture::time: timeEnd = unitX(pt, waveArea); break;
        case Gesture::horizontalBand: bandEnd = unitX(pt, spectrumArea); break;
        case Gesture::verticalBand: bandEnd = unitY(pt); break;
        case Gesture::curve:
        {
            const auto hz = frequency(unitX(pt, spectrumArea));
            const auto point = std::clamp(juce::roundToInt(std::log(hz / minimumHz) / std::log(1000.0) * (curvePoints - 1)),
                                          0, curvePoints - 1);
            const auto db = std::clamp(12.0f - 72.0f * (pt.y - spectrumArea.getY()) / spectrumArea.getHeight(), -60.0f, 12.0f);
            if (drawCurve && (point != previousPoint || std::abs(db - previousGain) > 0.3f))
                drawCurve(point, previousPoint, db);
            previousPoint = point;
            previousGain = db;
            break;
        }
        case Gesture::none: break;
    }
}

void Plots::mouseDrag(const juce::MouseEvent& event)
{
    updateGesture(event.position);
    repaint();
}

void Plots::mouseUp(const juce::MouseEvent& event)
{
    updateGesture(event.position);
    if (addZone && (gesture == Gesture::horizontalBand || gesture == Gesture::verticalBand)
        && std::abs(bandStart - bandEnd) > 0.002)
        addZone(frequency(std::min(bandStart, bandEnd)), frequency(std::max(bandStart, bandEnd)));
    gesture = Gesture::none;
    repaint();
}

}
