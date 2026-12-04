#include "EffectsPanel.h"
#include "AdvancedPanels.h"
#include "Russian.h"

namespace sound
{
EffectsPanel::EffectsPanel(bool withHighPass) : highPassVisible(withHighPass)
{
    voice.setText(ru("Голос и динамика"), juce::dontSendNotification);
    tone.setText(ru("Окраска и пространство"), juce::dontSendNotification);
    for (auto* title : {&voice, &tone})
    {
        title->setFont(juce::Font(juce::FontOptions(15.0f, juce::Font::bold)));
        addAndMakeVisible(title);
    }

    for (std::size_t i = 0; i < effectControls.size(); ++i)
    {
        const auto control = effectControls[i];
        labels[i].setText(ru(control.label), juce::dontSendNotification);
        if (i > 0 || highPassVisible) addAndMakeVisible(labels[i]);
        auto& slider = sliders[i];
        slider.setSliderStyle(juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 78, 24);
        slider.setRange(control.min, control.max, 1.0);
        const auto defaultValue = Effects{}.*control.member;
        slider.setDoubleClickReturnValue(true, defaultValue);
        if (control.member == &Effects::echoMs)
        {
            slider.setTextValueSuffix(ru(control.units));
        }
        else
        {
            slider.textFromValueFunction = [control, defaultValue](double value)
            {
                return value == defaultValue ? ru("Выкл.") : juce::String(value, 0) + ru(control.units);
            };
            slider.valueFromTextFunction = [defaultValue](const juce::String& value)
            {
                const auto number = value.trim().initialSectionContainingOnly("0123456789-.,").replaceCharacter(',', '.');
                return number.isEmpty() ? static_cast<double>(defaultValue) : number.getDoubleValue();
            };
        }
        slider.onValueChange = [this, i, control]
        {
            current.*control.member = static_cast<float>(sliders[i].getValue());
            if (onChange) onChange(current);
        };
        if (i > 0 || highPassVisible) addAndMakeVisible(slider);
    }
    set({});
    setSize(510, 430);
}

void EffectsPanel::set(const Effects& value)
{
    current = value;
    for (std::size_t i = 0; i < effectControls.size(); ++i)
    {
        sliders[i].setValue(value.*effectControls[i].member, juce::dontSendNotification);
        sliders[i].updateText();
    }
}

void EffectsPanel::resized()
{
    auto bounds = getLocalBounds().reduced(16);
    voice.setBounds(bounds.removeFromTop(25));
    for (std::size_t i = 0; i < sliders.size(); ++i)
    {
        if (i == 5)
        {
            bounds.removeFromTop(8);
            tone.setBounds(bounds.removeFromTop(25));
        }
        if (i == 0 && !highPassVisible) continue;
        auto row = bounds.removeFromTop(33);
        labels[i].setBounds(row.removeFromLeft(188));
        sliders[i].setBounds(row.reduced(3));
    }
}

namespace
{
double bounded(const juce::XmlElement& xml, const char* key, double fallback, double min, double max)
{
    const auto v = xml.getDoubleAttribute(key, fallback);
    return std::isfinite(v) ? std::clamp(v, min, max) : fallback;
}
}

bool savePreset(const Processing& processing, const juce::File& path)
{
    juce::XmlElement xml("SoundPreset");
    xml.setAttribute("version", 1);
    auto* effects = xml.createNewChildElement("Effects");
    for (const auto& control : effectControls)
        effects->setAttribute(control.key, processing.effects.*control.member);
    auto* parallel = xml.createNewChildElement("ParallelEffects");
    for (const auto& control : effectControls)
        parallel->setAttribute(control.key, processing.parallelEffects.*control.member);
    auto* dynamic = xml.createNewChildElement("DynamicEQ");
    dynamic->setAttribute("enabled", processing.dynamic.enabled);
    for (const auto& control : dynamicControls)
        dynamic->setAttribute(control.key, processing.dynamic.*control.member);
    auto* mix = xml.createNewChildElement("Mix");
    mix->setAttribute("dry", processing.mix.dry);
    mix->setAttribute("main", processing.mix.main);
    mix->setAttribute("parallel", processing.mix.parallel);
    for (int i = 0; i < automationTargetCount; ++i)
        for (int j = 0; j < processing.automation[i].count; ++j)
        {
            const auto point = processing.automation[i].points[j];
            auto* child = xml.createNewChildElement("Automation");
            child->setAttribute("lane", i);
            child->setAttribute("time", point.time);
            child->setAttribute("value", point.value);
        }

    for (int i = 0; i < processing.eq.count; ++i)
    {
        const auto& zone = processing.eq.zones[i];
        auto* child = xml.createNewChildElement("Zone");
        child->setAttribute("low", zone.low);
        child->setAttribute("high", zone.high);
        child->setAttribute("gain", zone.gain);
        child->setAttribute("cut", zone.cut);
    }
    for (int i = 0; i < processing.eq.pointCount; ++i)
    {
        const auto& point = processing.eq.points[i];
        auto* child = xml.createNewChildElement("Peak");
        child->setAttribute("hz", point.hz);
        child->setAttribute("gain", point.gain);
        child->setAttribute("q", point.q);
    }
    for (int i = 0; i < curvePoints; ++i)
        if (processing.eq.curve[i] != 0.0f)
        {
            auto* child = xml.createNewChildElement("Curve");
            child->setAttribute("index", i);
            child->setAttribute("gain", processing.eq.curve[i]);
        }
    juce::TemporaryFile temp(path);
    return xml.writeTo(temp.getFile()) && temp.overwriteTargetFileWithTemporary();
}

std::optional<Processing> loadPreset(const juce::File& path)
{
    if (path.getSize() > 128 * 1024) return {};
    const auto xml = juce::XmlDocument::parse(path.loadFileAsString());
    if (!xml || !xml->hasTagName("SoundPreset") || xml->getIntAttribute("version") != 1)
        return {};

    Processing preset;
    if (const auto* effects = xml->getChildByName("Effects"))
        for (const auto& control : effectControls)
            preset.effects.*control.member = static_cast<float>(bounded(*effects, control.key,
                preset.effects.*control.member, control.min, control.max));

    if (const auto* effects = xml->getChildByName("ParallelEffects"))
        for (const auto& control : effectControls)
            preset.parallelEffects.*control.member = static_cast<float>(bounded(*effects, control.key,
                preset.parallelEffects.*control.member, control.min, control.max));

    if (const auto* dynamic = xml->getChildByName("DynamicEQ"))
    {
        preset.dynamic.enabled = dynamic->getBoolAttribute("enabled");
        for (const auto& control : dynamicControls)
            preset.dynamic.*control.member = static_cast<float>(bounded(*dynamic, control.key,
                preset.dynamic.*control.member, control.min, control.max));
    }
    if (const auto* mix = xml->getChildByName("Mix"))
        preset.mix = {static_cast<float>(bounded(*mix, "dry", 0.0, 0.0, 100.0)),
                      static_cast<float>(bounded(*mix, "main", 100.0, 0.0, 100.0)),
                      static_cast<float>(bounded(*mix, "parallel", 0.0, 0.0, 100.0))};
    for (auto* child : xml->getChildWithTagNameIterator("Automation"))
    {
        const auto index = child->getIntAttribute("lane", -1);
        if (index < 0 || index >= automationTargetCount) continue;
        auto& lane = preset.automation[index];
        const auto time = static_cast<float>(bounded(*child, "time", 0.0, 0.0, 1.0));
        const auto value = static_cast<float>(bounded(*child, "value", 0.0, 0.0, 1.0));
        const auto end = lane.points.begin() + lane.count;
        const auto where = std::lower_bound(lane.points.begin(), end, time,
            [](AutomationPoint point, float position) { return point.time < position; });
        if (where != end && where->time == time)
            where->value = value;
        else if (lane.count < maxAutomationPoints)
        {
            std::move_backward(where, end, end + 1);
            *where = {time, value};
            ++lane.count;
        }
    }

    for (auto* child : xml->getChildWithTagNameIterator("Zone"))
    {
        if (preset.eq.count == maxZones) break;
        const auto low = bounded(*child, "low", minimumHz, minimumHz, 20000.0);
        const auto high = bounded(*child, "high", low, low, 20000.0);
        if (high - low >= 1.0)
            preset.eq.zones[preset.eq.count++] = {low, high,
                static_cast<float>(bounded(*child, "gain", 0.0, -60.0, 12.0)), child->getBoolAttribute("cut")};
    }
    for (auto* child : xml->getChildWithTagNameIterator("Peak"))
    {
        if (preset.eq.pointCount == maxEqPoints) break;
        preset.eq.points[preset.eq.pointCount++] = {bounded(*child, "hz", 1000.0, minimumHz, 20000.0),
            static_cast<float>(bounded(*child, "gain", 0.0, -60.0, 12.0)),
            static_cast<float>(bounded(*child, "q", 8.0, 0.5, 40.0))};
    }
    for (auto* child : xml->getChildWithTagNameIterator("Curve"))
        if (const auto i = child->getIntAttribute("index", -1); i >= 0 && i < curvePoints)
            preset.eq.curve[i] = static_cast<float>(bounded(*child, "gain", 0.0, -60.0, 12.0));
    return preset;
}
}
