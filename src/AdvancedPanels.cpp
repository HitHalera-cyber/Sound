#include "AdvancedPanels.h"

namespace sound
{
namespace
{
void slider(juce::Slider& control, double low, double high, double step, double value, const char* suffix)
{
    control.setSliderStyle(juce::Slider::LinearHorizontal);
    control.setTextBoxStyle(juce::Slider::TextBoxRight, false, 84, 23);
    control.setRange(low, high, step);
    control.setTextValueSuffix(ru(suffix));
    control.setValue(value, juce::dontSendNotification);
    control.setDoubleClickReturnValue(true, value);
}

constexpr std::array<const char*, automationTargetCount> automationNames{
    "Исходный сигнал", "Основная цепочка", "Вторая цепочка", "Выходной уровень", "Сатурация основной", "Реверберация основной"
};
}

DynamicsPanel::DynamicsPanel()
{
    addAndMakeVisible(enabled);
    addAndMakeVisible(parallel);
    addAndMakeVisible(explanation);
    explanation.setText(ru("Динамический ЭК снижает уровень выбранной полосы после превышения порога. Фейдеры микса складывают три сигнала."),
                        juce::dontSendNotification);
    const auto offset = dynamicControls.size();
    for (std::size_t i = 0; i < sliders.size(); ++i)
    {
        if (i < offset)
        {
            const auto c = dynamicControls[i];
            labels[i].setText(ru(c.label), juce::dontSendNotification);
            slider(sliders[i], c.min, c.max, c.step, DynamicBand{}.*c.member, c.unit);
            if (i == 0) sliders[i].setSkewFactorFromMidPoint(1000.0);
        }
        else
        {
            constexpr std::array names{"Исходный", "Основная цепочка", "Вторая цепочка"};
            labels[i].setText(ru(names[i - offset]), juce::dontSendNotification);
            slider(sliders[i], 0, 100, 1, MixLevels{}.*mixLevels[i - offset], " %");
        }
        addAndMakeVisible(labels[i]);
        addAndMakeVisible(sliders[i]);
        sliders[i].onValueChange = [this] { publish(); };
    }
    enabled.onClick = [this] { publish(); };
    parallel.onClick = [this] { if (onParallel) onParallel(); };
    setSize(535, 451);
}

void DynamicsPanel::set(DynamicBand band, MixLevels mix)
{
    enabled.setToggleState(band.enabled, juce::dontSendNotification);
    for (std::size_t i = 0; i < dynamicControls.size(); ++i)
        sliders[i].setValue(band.*dynamicControls[i].member, juce::dontSendNotification);
    for (std::size_t i = 0; i < mixLevels.size(); ++i)
        sliders[dynamicControls.size() + i].setValue(mix.*mixLevels[i], juce::dontSendNotification);
}

void DynamicsPanel::publish()
{
    if (!onChange) return;
    DynamicBand band;
    MixLevels mix;
    band.enabled = enabled.getToggleState();
    for (std::size_t i = 0; i < dynamicControls.size(); ++i)
        band.*dynamicControls[i].member = static_cast<float>(sliders[i].getValue());
    for (std::size_t i = 0; i < mixLevels.size(); ++i)
        mix.*mixLevels[i] = static_cast<float>(sliders[dynamicControls.size() + i].getValue());
    onChange(band, mix);
}

void DynamicsPanel::resized()
{
    auto bounds = getLocalBounds().reduced(14);
    explanation.setBounds(bounds.removeFromTop(49));
    enabled.setBounds(bounds.removeFromTop(30));
    for (std::size_t i = 0; i < sliders.size(); ++i)
    {
        if (i == dynamicControls.size()) bounds.removeFromTop(11);
        auto row = bounds.removeFromTop(32);
        labels[i].setBounds(row.removeFromLeft(183));
        sliders[i].setBounds(row.reduced(3));
    }
    parallel.setBounds(bounds.removeFromBottom(33).removeFromRight(220));
}

AutomationPanel::AutomationPanel()
{
    for (int i = 0; i < automationTargetCount; ++i) lanes.addItem(ru(automationNames[i]), i + 1);
    lanes.setSelectedId(static_cast<int>(AutomationTarget::main) + 1, juce::dontSendNotification);
    lanes.onChange = [this] { dragging = -1; repaint(); };
    clear.onClick = [this] { values[laneIndex()] = {}; publish(); };
    hint.setText(ru("Щелчок добавляет точку, правый щелчок удаляет. Кривая действует в пределах всей рабочей записи."),
                 juce::dontSendNotification);
    for (auto* control : std::initializer_list<juce::Component*>{&lanes, &clear, &hint}) addAndMakeVisible(control);
    setSize(695, 361);
}

void AutomationPanel::set(const Automation& next, double seconds)
{
    values = next;
    duration = seconds;
    dragging = -1;
    repaint();
}

int AutomationPanel::laneIndex() const { return std::max(0, lanes.getSelectedId() - 1); }

void AutomationPanel::resized()
{
    auto bounds = getLocalBounds().reduced(14);
    auto top = bounds.removeFromTop(30);
    lanes.setBounds(top.removeFromLeft(285));
    clear.setBounds(top.removeFromRight(150));
    hint.setBounds(bounds.removeFromTop(40));
    graph = bounds.withTrimmedLeft(48).withTrimmedRight(20).withTrimmedBottom(30);
}

juce::Point<float> AutomationPanel::place(AutomationPoint point) const
{
    return {graph.getX() + graph.getWidth() * point.time, graph.getBottom() - graph.getHeight() * point.value};
}

AutomationPoint AutomationPanel::valueAt(juce::Point<float> point) const
{
    return {std::clamp((point.x - graph.getX()) / graph.getWidth(), 0.0f, 1.0f),
            std::clamp((graph.getBottom() - point.y) / graph.getHeight(), 0.0f, 1.0f)};
}

juce::String AutomationPanel::label(float fraction) const
{
    return laneIndex() == static_cast<int>(AutomationTarget::output)
        ? juce::String(-60.0f + 72.0f * fraction, 1) + ru(" дБ")
        : juce::String(fraction * 100.0f, 0) + " %";
}

void AutomationPanel::paint(juce::Graphics& g)
{
    const juce::Colour ink{0xffb3b0bd}, edge{0xff383845}, mint{0xff76e3c2};
    g.setColour(juce::Colour(0xff17181e));
    g.fillRect(graph);
    g.setFont(12.0f);
    for (int i = 0; i <= 4; ++i)
    {
        const auto fraction = i * 0.25f;
        const auto at = place({fraction, fraction});
        g.setColour(edge);
        g.drawVerticalLine(juce::roundToInt(at.x), static_cast<float>(graph.getY()), static_cast<float>(graph.getBottom()));
        g.drawHorizontalLine(juce::roundToInt(at.y), static_cast<float>(graph.getX()), static_cast<float>(graph.getRight()));
        g.setColour(ink);
        g.drawText(label(fraction), graph.getX() - 47, juce::roundToInt(at.y) - 8, 41, 16, juce::Justification::centredRight);
        g.drawText(juce::String(duration * fraction, 2) + ru(" с"), juce::roundToInt(at.x) - 27, graph.getBottom() + 4,
                   54, 18, juce::Justification::centred);
    }

    const auto& lane = values[laneIndex()];
    if (lane.count == 0)
    {
        g.setColour(ink);
        g.drawText(ru("Щёлкни на графике, чтобы добавить первую точку"), graph, juce::Justification::centred);
        return;
    }

    juce::Path line;
    line.startNewSubPath(place({0.0f, lane.points[0].value}));
    for (int i = 0; i < lane.count; ++i)
        line.lineTo(place(lane.points[i]));
    line.lineTo(place({1.0f, lane.points[lane.count - 1].value}));
    g.setColour(mint);
    g.strokePath(line, juce::PathStrokeType(2.0f));
    for (int i = 0; i < lane.count; ++i)
    {
        const auto at = place(lane.points[i]);
        g.fillEllipse(at.x - 4.0f, at.y - 4.0f, 8.0f, 8.0f);
        if (dragging == i)
            g.drawText(label(lane.points[i].value), juce::roundToInt(at.x) - 36, juce::roundToInt(at.y) - 24, 72, 18,
                       juce::Justification::centred);
    }
}

void AutomationPanel::mouseDown(const juce::MouseEvent& event)
{
    if (!graph.expanded(5).contains(event.getPosition())) return;
    auto& lane = values[laneIndex()];
    auto distance = 10.0f;
    dragging = -1;
    for (int i = 0; i < lane.count; ++i)
    {
        const auto d = place(lane.points[i]).getDistanceFrom(event.position);
        if (d < distance) { distance = d; dragging = i; }
    }

    if (event.mods.isPopupMenu())
    {
        if (dragging >= 0)
        {
            std::move(lane.points.begin() + dragging + 1, lane.points.begin() + lane.count, lane.points.begin() + dragging);
            --lane.count;
            publish();
        }
        dragging = -1;
        return;
    }
    if (dragging < 0 && lane.count < maxAutomationPoints)
    {
        const auto point = valueAt(event.position);
        const auto at = std::lower_bound(lane.points.begin(), lane.points.begin() + lane.count, point.time,
            [](AutomationPoint p, float time) { return p.time < time; });
        dragging = static_cast<int>(at - lane.points.begin());
        if (at != lane.points.begin() + lane.count && at->time == point.time)
            *at = point;
        else
        {
            std::move_backward(at, lane.points.begin() + lane.count, lane.points.begin() + lane.count + 1);
            *at = point;
            ++lane.count;
        }
        publish();
    }
}

void AutomationPanel::mouseDrag(const juce::MouseEvent& event)
{
    if (dragging < 0) return;
    auto& lane = values[laneIndex()];
    auto point = valueAt(event.position);
    const auto min = dragging > 0 ? lane.points[dragging - 1].time + 0.00001f : 0.0f;
    const auto max = dragging + 1 < lane.count ? lane.points[dragging + 1].time - 0.00001f : 1.0f;
    point.time = min <= max ? std::clamp(point.time, min, max) : lane.points[dragging].time;
    lane.points[dragging] = point;
    publish();
}

void AutomationPanel::mouseUp(const juce::MouseEvent&) { dragging = -1; repaint(); }

void AutomationPanel::publish()
{
    if (onChange) onChange(values);
    repaint();
}

TexturePanel::TexturePanel()
{
    mode.addItem(ru("Гранулярное растяжение"), 1);
    mode.addItem(ru("Спектральная заморозка"), 2);
    mode.setSelectedId(1, juce::dontSendNotification);
    mode.onChange = [this] { updateMode(); };
    addAndMakeVisible(mode);
    addAndMakeVisible(hint);
    addAndMakeVisible(apply);
    constexpr std::array names{"Размер зерна", "Растяжение", "Разброс", "Обратные зёрна", "Длительность"};
    for (std::size_t i = 0; i < sliders.size(); ++i)
    {
        labels[i].setText(ru(names[i]), juce::dontSendNotification);
        addAndMakeVisible(labels[i]);
        addAndMakeVisible(sliders[i]);
    }
    slider(sliders[0], 10.0, 240.0, 1.0, 70.0, " мс");
    slider(sliders[1], 0.25, 4.0, 0.05, 2.0, " ×");
    slider(sliders[2], 0.0, 100.0, 1.0, 25.0, " %");
    slider(sliders[3], 0.0, 100.0, 1.0, 35.0, " %");
    slider(sliders[4], 0.25, 20.0, 0.05, 3.0, " с");
    apply.onClick = [this]
    {
        if (onApply)
            onApply(mode.getSelectedId() == 2, {static_cast<float>(sliders[0].getValue()), static_cast<float>(sliders[1].getValue()),
                static_cast<float>(sliders[2].getValue()), static_cast<float>(sliders[3].getValue())},
                static_cast<float>(sliders[4].getValue()));
    };
    setSize(535, 248);
    updateMode();
}

void TexturePanel::setSelection(bool next)
{
    selected = next;
    updateMode();
}

void TexturePanel::updateMode()
{
    const auto freeze = mode.getSelectedId() == 2;
    hint.setText(freeze ? (selected ? ru("Удерживает спектр из центра выделения.") : ru("Удерживает спектр из середины записи."))
                       : (selected ? ru("Растягивает и перемешивает зёрна из выделенного участка.") : ru("Растягивает и перемешивает зёрна из всей записи.")),
                 juce::dontSendNotification);
    for (std::size_t i = 0; i < sliders.size(); ++i)
    {
        const auto show = freeze == (i == 4);
        labels[i].setVisible(show);
        sliders[i].setVisible(show);
    }
    resized();
}

void TexturePanel::resized()
{
    auto bounds = getLocalBounds().reduced(14);
    mode.setBounds(bounds.removeFromTop(31));
    hint.setBounds(bounds.removeFromTop(41));
    apply.setBounds(bounds.removeFromBottom(30).removeFromRight(147));
    for (std::size_t i = 0; i < sliders.size(); ++i)
        if (sliders[i].isVisible())
        {
            auto row = bounds.removeFromTop(29);
            labels[i].setBounds(row.removeFromLeft(175));
            sliders[i].setBounds(row.reduced(2));
        }
}
}
