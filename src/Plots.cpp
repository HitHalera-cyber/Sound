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
    const auto changedRate = timeline.rate != next.rate;
    timeline = std::move(next);
    if (changedRate) updateResponse();
    updateImage();
    repaint();
}

void Plots::setProcessing(const Processing& next, std::bitset<maxZones> selected)
{
    processing = next;
    selectedZones = selected;
    updateResponse();
    if (draggedPoint >= processing.eq.pointCount)
        draggedPoint = -1;
    repaint();
}

void Plots::setWaveformSource(ClipPtr clip, bool preserveZoom)
{
    waveformSource = std::move(clip);
    if (!preserveZoom)
    {
        viewStart = 0.0;
        viewEnd = 1.0;
        clearBrush();
    }
    repaint();
}

void Plots::toggleZoom()
{
    if (!waveformSource) return;
    if (viewEnd - viewStart < 1.0)
    {
        viewStart = 0.0;
        viewEnd = 1.0;
    }
    else
    {
        const auto [left, right] = range();
        if (right - left < 1.0)
        {
            viewStart = std::max(0.0, left - (right - left) * 0.08);
            viewEnd = std::min(1.0, right + (right - left) * 0.08);
        }
        else
        {
            viewStart = 0.25;
            viewEnd = 0.75;
        }
    }
    repaint();
}

double Plots::viewUnit(double time) const
{
    return (time - viewStart) / (viewEnd - viewStart);
}

juce::Point<float> Plots::pointPosition(EqPoint point) const
{
    return {spectrumArea.getX() + position(point.hz) * spectrumArea.getWidth(),
            spectrumArea.getY() + (12.0f - point.gain) * spectrumArea.getHeight() / 72.0f};
}

int Plots::pointAt(juce::Point<float> at) const
{
    auto found = -1;
    auto distance = 14.0f;
    for (int i = 0; i < processing.eq.pointCount; ++i)
    {
        const auto d = pointPosition(processing.eq.points[i]).getDistanceFrom(at);
        if (d < distance)
        {
            distance = d;
            found = i;
        }
    }
    return found;
}

float Plots::gainAt(juce::Point<float> at) const
{
    return std::clamp(12.0f - 72.0f * (at.y - spectrumArea.getY()) / spectrumArea.getHeight(), -60.0f, 12.0f);
}

void Plots::setTool(Tool mode)
{
    tool = mode;
    brushCursor.reset();
    gesture = Gesture::none;
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    repaint();
}

void Plots::setLogarithmic(bool useLog)
{
    logarithmic = useLog;
    updateResponse();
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

bool Plots::hasSelection() const
{
    return std::abs(timeStart - timeEnd) >= 0.00000001;
}

std::pair<double, double> Plots::range() const
{
    if (!hasSelection())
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
    updateResponse();
}

void Plots::updateResponse()
{
    design = processing.design(timeline.rate);
    response.clear();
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

    const auto& eq = processing.eq;
    for (int index = 0; index < eq.count; ++index)
    {
        const auto& zone = eq.zones[index];
        drawBand(zone.low, zone.high, selectedZones.test(index) ? lavender : quietInk);
    }
    if (gesture == Gesture::horizontalBand || gesture == Gesture::verticalBand)
        drawBand(frequency(std::min(bandStart, bandEnd)), frequency(std::max(bandStart, bandEnd)), lavender);

    for (auto rect : {spectrogramArea, waveArea})
    {
        if (timeStart != timeEnd)
        {
            const auto left = rect.getX() + static_cast<float>(std::clamp(viewUnit(std::min(timeStart, timeEnd)), 0.0, 1.0)) * rect.getWidth();
            const auto right = rect.getX() + static_cast<float>(std::clamp(viewUnit(std::max(timeStart, timeEnd)), 0.0, 1.0)) * rect.getWidth();
            const auto width = right - left;
            const juce::Rectangle<float> highlight(left, static_cast<float>(rect.getY()), width, static_cast<float>(rect.getHeight()));
            g.setColour(mint.withAlpha(0.18f));
            g.fillRect(highlight);
            g.setColour(mint);
            g.drawRect(highlight);
        }
        if (playhead >= viewStart && playhead <= viewEnd)
        {
            g.setColour(ink);
            g.drawVerticalLine(rect.getX() + juce::roundToInt(viewUnit(playhead) * rect.getWidth()),
                               static_cast<float>(rect.getY()), static_cast<float>(rect.getBottom()));
        }
    }
}

void Plots::paint(juce::Graphics& g)
{
    for (const auto& [bounds, name] : {std::pair{spectrumPanel, ru("Спектр редактора")},
                                      std::pair{spectrogramPanel, ru("Спектрограмма")}, std::pair{wavePanel, viewEnd - viewStart < 1.0 ? ru("Исходная волна · масштаб") : ru("Волновая форма")}})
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
        const auto count = spectrogramImage.getWidth();
        const auto start = std::min(count - 1, static_cast<int>(viewStart * count));
        const auto end = std::clamp(static_cast<int>(std::ceil(viewEnd * count)), start + 1, count);
        g.drawImage(spectrogramImage, spectrogramArea.getX(), spectrogramArea.getY(), spectrogramArea.getWidth(),
                    spectrogramArea.getHeight(), start, 0, end - start, spectrogramImage.getHeight());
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
            const auto t = std::lerp(viewStart, viewEnd, static_cast<double>(x) / waveArea.getWidth());
            const auto& column = timeline.columns[static_cast<std::size_t>(std::min(count - 1, static_cast<int>(t * count)))];
            auto low = column.low;
            auto high = column.high;
            if (waveformSource && viewEnd - viewStart < 1.0)
            {
                const auto frames = waveformSource->audio.getNumSamples();
                const auto start = std::min(frames - 1, static_cast<int>(t * frames));
                const auto end = std::min(frames, start + std::max(1, static_cast<int>(frames * (viewEnd - viewStart) / waveArea.getWidth())));
                const auto* left = waveformSource->audio.getReadPointer(0);
                const auto* right = waveformSource->audio.getReadPointer(waveformSource->audio.getNumChannels() - 1);
                low = high = (left[start] + right[start]) * 0.5f;
                for (int frame = start; frame < end; frame += std::max(1, (end - start) / 64))
                {
                    low = std::min({low, left[frame], right[frame]});
                    high = std::max({high, left[frame], right[frame]});
                }
            }
            const auto y = middle - std::clamp(high, -1.0f, 1.0f) * amplitude;
            g.drawVerticalLine(waveArea.getX() + x, y,
                                std::max(y + 1.0f, middle - std::clamp(low, -1.0f, 1.0f) * amplitude));
        }
    }

    if (tool == Tool::draw || tool == Tool::point)
    {
        const auto zeroY = spectrumArea.getY() + spectrumArea.getHeight() / 6;
        g.setColour(lavender.withAlpha(0.50f));
        g.drawHorizontalLine(zeroY, static_cast<float>(spectrumArea.getX()), static_cast<float>(spectrumArea.getRight()));
        g.setColour(lavender);
        g.setFont(font(11.0f));
        g.drawText(ru("0 дБ — без изменений"), spectrumArea.getRight() - 150, zeroY - 15, 145, 14,
                   juce::Justification::centredRight);
    }
    g.setFont(font(11.0f));
    g.setColour(quietInk);
    g.drawText(ru("Частоты во времени"), spectrogramPanel.withHeight(32).withTrimmedRight(16), juce::Justification::centredRight);
    g.drawText(ru("Амплитуда во времени · границы нарезки"), wavePanel.withHeight(32).withTrimmedRight(16),
               juce::Justification::centredRight);

    paintSelections(g);
    paintBrush(g);
    if (processing.eq.count != 0 || design.count != 0 || tool == Tool::draw || tool == Tool::point)
    {
        g.setColour(lavender);
        g.strokePath(response, juce::PathStrokeType(1.6f));
        for (int i = 0; i < processing.eq.pointCount; ++i)
        {
            const auto point = processing.eq.points[i];
            if (point.hz > maximumHz(timeline.rate)) continue;
            const auto center = pointPosition(point);
            g.fillEllipse(center.x - 4.5f, center.y - 4.5f, 9.0f, 9.0f);
        }
        if (draggedPoint >= 0)
        {
            const auto point = processing.eq.points[draggedPoint];
            g.drawText(frequencyText(point.hz) + "  " + juce::String(point.gain, 1) + ru(" дБ"),
                       spectrumPanel.withHeight(32), juce::Justification::centred);
        }
        g.setFont(font(10.5f));
        g.drawText(ru("ЭК  +12 / −60 дБ"), spectrumPanel.withHeight(32).withTrimmedLeft(149), juce::Justification::centredLeft);
    }

    g.setColour(quietInk);
    g.setFont(font(10.5f));
    for (const auto rect : {spectrogramArea, waveArea})
    {
        for (int tick = 0; tick <= 4; ++tick)
        {
            const auto centre = rect.getX() + rect.getWidth() * tick / 4;
            g.drawText(juce::String(timeline.seconds * std::lerp(viewStart, viewEnd, tick / 4.0), 2) + ru(" с"), centre - 25, rect.getBottom() + 3,
                       50, 16, juce::Justification::centred);
        }
    }
}

void Plots::clearBrush()
{
    stamps.clear();
    strokes.clear();
    repaint();
}

void Plots::stampBrush(juce::Point<float> at)
{
    if (stamps.size() >= 4096) return;
    const auto time = std::lerp(viewStart, viewEnd, unitX(at, spectrogramArea));
    const auto radius = std::max((viewEnd - viewStart) * brushSize / spectrogramArea.getWidth(),
                                 0.012 / std::max(0.01, timeline.seconds));
    const auto high = frequency(unitY(at.translated(0.0f, -brushSize * 0.65f)));
    const auto low = frequency(unitY(at.translated(0.0f, brushSize * 0.65f)));
    stamps.push_back({time, radius, low, high, 36.0f});
}

void Plots::paintBrush(juce::Graphics& g) const
{
    if (stamps.empty() && !brushCursor) return;
    juce::Graphics::ScopedSaveState save(g);
    g.reduceClipRegion(spectrogramArea);
    juce::Path mask;
    for (const auto& stamp : stamps)
    {
        const auto start = spectrogramArea.getX() + static_cast<float>(viewUnit(stamp.centre - stamp.radius)) * spectrogramArea.getWidth();
        const auto end = spectrogramArea.getX() + static_cast<float>(viewUnit(stamp.centre + stamp.radius)) * spectrogramArea.getWidth();
        if (end < spectrogramArea.getX() || start > spectrogramArea.getRight()) continue;
        const auto top = spectrogramArea.getBottom() - position(stamp.highHz) * spectrogramArea.getHeight();
        const auto bottom = spectrogramArea.getBottom() - position(stamp.lowHz) * spectrogramArea.getHeight();
        mask.addEllipse(start, top, end - start, bottom - top);
    }
    mask.setUsingNonZeroWinding(true);
    g.setColour(juce::Colour(0x9ee69c61));
    g.fillPath(mask);
    if (brushCursor)
    {
        const auto w = brushSize * 2.0f;
        const auto h = brushSize * 1.3f;
        g.setColour(juce::Colour(0xffe69c61));
        g.drawEllipse(brushCursor->x - w / 2.0f, brushCursor->y - h / 2.0f, w, h, 1.2f);
    }
}

void Plots::mouseMove(const juce::MouseEvent& event)
{
    const auto at = event.getPosition();
    if (tool == Tool::brush && spectrogramArea.contains(at))
    {
        brushCursor = event.position;
        repaint(spectrogramArea);
    }
    else if (brushCursor)
    {
        brushCursor.reset();
        repaint(spectrogramArea);
    }
    if (wavePanel.withHeight(32).contains(at))
        setTooltip(ru("Волновая форма показывает громкие и тихие места. Выдели по горизонтали участок для нарезки."));
    else if (spectrogramPanel.withHeight(32).contains(at))
        setTooltip(ru("Спектрограмма показывает, когда звучат частоты. Длинная горизонтальная линия — постоянный тон, короткая вертикальная — щелчок или резкий удар."));
    else if (spectrumPanel.withHeight(32).contains(at))
        setTooltip(ru("Спектр показывает текущие частоты рабочего источника. Фиолетовая линия показывает, как эквалайзер их усиливает или приглушает."));
    else
        setTooltip({});
}

void Plots::mouseExit(const juce::MouseEvent&)
{
    if (!brushCursor) return;
    brushCursor.reset();
    repaint(spectrogramArea);
}

void Plots::mouseDown(const juce::MouseEvent& event)
{
    const auto pt = event.position;
    if (tool == Tool::brush && spectrogramArea.contains(event.getPosition()))
    {
        if (event.mods.isPopupMenu())
        {
            if (!strokes.empty())
            {
                stamps.resize(strokes.back());
                strokes.pop_back();
                repaint();
            }
            return;
        }

        if (stamps.size() >= 4096 || (beginRegion && !beginRegion())) return;
        grabKeyboardFocus();
        gesture = Gesture::brush;
        strokes.push_back(stamps.size());
        lastStamp = pt;
        stampBrush(pt);
    }
    else if (waveArea.contains(event.getPosition()) || (tool == Tool::region && spectrogramArea.contains(event.getPosition())))
    {
        if (beginRegion && !beginRegion())
            return;
        gesture = Gesture::time;
        timeStart = timeEnd = std::lerp(viewStart, viewEnd, unitX(pt, waveArea));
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
    else if (tool == Tool::point && spectrumArea.contains(event.getPosition()) && editPoint && event.getNumberOfClicks() == 1)
    {
        draggedPoint = pointAt(pt);
        if (event.mods.isPopupMenu())
        {
            if (draggedPoint >= 0 && editPointDetails) editPointDetails(draggedPoint);
            draggedPoint = -1;
            return;
        }
        if (draggedPoint < 0)
            draggedPoint = editPoint(-1, {frequency(unitX(pt, spectrumArea)), gainAt(pt), 8.0f});
        if (draggedPoint >= 0) gesture = Gesture::point;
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
        case Gesture::time: timeEnd = std::lerp(viewStart, viewEnd, unitX(pt, waveArea)); break;
        case Gesture::horizontalBand: bandEnd = unitX(pt, spectrumArea); break;
        case Gesture::verticalBand: bandEnd = unitY(pt); break;
        case Gesture::curve:
        {
            const auto hz = frequency(unitX(pt, spectrumArea));
            const auto point = std::clamp(juce::roundToInt(std::log(hz / minimumHz) / std::log(1000.0) * (curvePoints - 1)),
                                          0, curvePoints - 1);
            const auto db = gainAt(pt);
            if (drawCurve && (point != previousPoint || std::abs(db - previousGain) > 0.3f))
                drawCurve(point, previousPoint, db);
            previousPoint = point;
            previousGain = db;
            break;
        }
        case Gesture::point:
            if (draggedPoint >= 0 && editPoint)
            {
                auto point = processing.eq.points[draggedPoint];
                point.hz = frequency(unitX(pt, spectrumArea));
                point.gain = gainAt(pt);
                editPoint(draggedPoint, point);
            }
            break;
        case Gesture::brush:
        {
            brushCursor = spectrogramArea.contains(pt.toInt()) ? std::optional{pt} : std::nullopt;
            const auto distance = lastStamp.getDistanceFrom(pt);
            const auto step = std::max(3.0f, brushSize * 0.4f);
            if (distance < step) break;
            const auto pieces = std::max(1, static_cast<int>(distance / step));
            for (int i = 1; i <= pieces; ++i)
            {
                const auto t = i / static_cast<float>(pieces);
                stampBrush({std::lerp(lastStamp.x, pt.x, t), std::lerp(lastStamp.y, pt.y, t)});
            }
            lastStamp = pt;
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
    if (gesture != Gesture::point || event.mouseWasDraggedSinceMouseDown())
        updateGesture(event.position);
    if (gesture == Gesture::horizontalBand || gesture == Gesture::verticalBand)
    {
        const auto add = event.mods.isShiftDown() || event.mods.isCtrlDown() || event.mods.isCommandDown();
        if (event.mouseWasDraggedSinceMouseDown() && addZone && std::abs(bandStart - bandEnd) > 0.00015)
            addZone(frequency(std::min(bandStart, bandEnd)), frequency(std::max(bandStart, bandEnd)), add);
        else if (selectZone)
        {
            const auto hz = frequency(bandEnd);
            auto found = -1;
            auto width = maximumHz(timeline.rate);
            for (int i = 0; i < processing.eq.count; ++i)
            {
                const auto& zone = processing.eq.zones[i];
                if (hz >= zone.low && hz <= zone.high && zone.high - zone.low <= width)
                {
                    width = zone.high - zone.low;
                    found = i;
                }
            }
            selectZone(found, add);
        }
    }
    gesture = Gesture::none;
    draggedPoint = -1;
    repaint();
}

void Plots::mouseDoubleClick(const juce::MouseEvent& event)
{
    if (tool == Tool::point && spectrumArea.contains(event.getPosition()) && removePoint)
        if (const auto i = pointAt(event.position); i >= 0) removePoint(i);
}

void Plots::mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (tool == Tool::brush && spectrogramArea.contains(event.getPosition()) && !event.mods.isShiftDown())
    {
        brushSize = std::clamp(brushSize * std::exp2(wheel.deltaY), 5.0f, 60.0f);
        brushCursor = event.position;
        repaint(spectrogramArea);
        return;
    }

    if (tool == Tool::point && spectrumArea.contains(event.getPosition()) && editPoint)
    {
        if (const auto i = pointAt(event.position); i >= 0)
        {
            auto point = processing.eq.points[i];
            point.q = std::clamp(point.q * std::exp2(wheel.deltaY), 0.5f, 40.0f);
            editPoint(i, point);
        }
        return;
    }

    if (!waveformSource || (!waveArea.contains(event.getPosition()) && !spectrogramArea.contains(event.getPosition())))
        return;

    const auto focus = unitX(event.position, waveArea);
    const auto time = std::lerp(viewStart, viewEnd, focus);
    const auto width = std::clamp((viewEnd - viewStart) * std::exp2(-wheel.deltaY * 2.0),
                                  std::min(1.0, 16.0 / waveformSource->audio.getNumSamples()), 1.0);
    viewStart = std::clamp(time - focus * width, 0.0, 1.0 - width);
    viewEnd = viewStart + width;
    repaint();
}

}
