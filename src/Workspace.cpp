#include "Workspace.h"
#include <SoundManual.h>

namespace sound
{
namespace
{
const juce::Colour background{0xff141519}, panel{0xff1d1e24}, plot{0xff18191e}, edge{0xff32343f};
const juce::Colour ink{0xffeeedf2}, muted{0xffa4a5b4};
const juce::Colour mint{0xff76e3c2}, lavender{0xffb7a5fc}, red{0xfffb817d};

juce::Font font(float height, bool bold = false)
{
    return juce::Font(juce::FontOptions(height, bold ? juce::Font::bold : juce::Font::plain));
}

juce::String frequencyText(double hz)
{
    return hz < 1000.0 ? juce::String(juce::roundToInt(hz)) + ru(" Гц")
                        : juce::String(hz / 1000.0, std::fmod(hz, 1000.0) < 0.1 ? 0 : 1) + ru(" кГц");
}

juce::File dataDirectory()
{
    const auto overridePath = juce::SystemStats::getEnvironmentVariable("SOUND_DATA_DIR", {});
    return (juce::File::isAbsolutePath(overridePath) ? juce::File(overridePath)
        : juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)).getChildFile("Sound");
}

class PanelWindow final : public juce::DialogWindow
{
public:
    explicit PanelWindow(juce::String title) : DialogWindow(std::move(title), background, true, true)
    {
        setUsingNativeTitleBar(true);
    }

    void closeButtonPressed() override
    {
        exitModalState(0);
        setVisible(false);
    }
};

class AudioSettingsPanel final : public juce::Component
{
public:
    explicit AudioSettingsPanel(AudioEngine& engine)
        : selector(engine.devices(), 0, channelCount, 0, channelCount, false, false, false, false)
    {
        addAndMakeVisible(levelLabel);
        addAndMakeVisible(level);
        addAndMakeVisible(hint);
        selectorView.setViewedComponent(&selector, false);
        selectorView.setScrollBarsShown(true, false);
        addAndMakeVisible(selectorView);

        levelLabel.setText(ru("Громкость мониторинга"), juce::dontSendNotification);
        levelLabel.attachToComponent(&level, true);
        level.setSliderStyle(juce::Slider::LinearHorizontal);
        level.setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 25);
        level.setRange(-60.0, 0.0, 1.0);
        level.setTextValueSuffix(ru(" дБ"));
        level.setValue(AudioEngine::defaultMonitoringDb, juce::dontSendNotification);
        level.setDoubleClickReturnValue(true, AudioEngine::defaultMonitoringDb);
        level.onValueChange = [&engine, this] { engine.setMonitoringLevel(static_cast<float>(level.getValue())); };
        hint.setText(ru("Для раздельного входа и выхода в Windows выберите Windows Audio. ASIO использует каналы выбранного интерфейса."),
                     juce::dontSendNotification);
        hint.setFont(font(13.0f));
        hint.setMinimumHorizontalScale(1.0f);
        hint.setColour(juce::Label::textColourId, muted);
        setSize(620, 480);
    }

    void resized() override
    {
        auto body = getLocalBounds();
        auto levelRow = body.removeFromTop(50).reduced(18, 12);
        levelRow.removeFromLeft(198);
        level.setBounds(levelRow);
        hint.setBounds(body.removeFromBottom(52).reduced(12, 4));
        selectorView.setBounds(body);
        selector.setSize(body.getWidth() - selectorView.getScrollBarThickness(), body.getHeight());
    }

private:
    juce::AudioDeviceSelectorComponent selector;
    juce::Viewport selectorView;
    juce::Slider level;
    juce::Label levelLabel, hint;
};

class PitchPanel final : public juce::Component
{
public:
    PitchPanel()
    {
        title.setText(ru("Обработка всего открытого файла или снимка входа"), juce::dontSendNotification);
        pitchLabel.setText(ru("Высота тона"), juce::dontSendNotification);
        formantsLabel.setText(ru("Форманты"), juce::dontSendNotification);
        for (auto* component : std::initializer_list<juce::Component*>{&title, &pitchLabel, &formantsLabel, &pitch, &formants, &apply})
            addAndMakeVisible(component);
        for (auto* slider : {&pitch, &formants})
        {
            slider->setSliderStyle(juce::Slider::LinearHorizontal);
            slider->setTextBoxStyle(juce::Slider::TextBoxRight, false, 85, 24);
            slider->setTextValueSuffix(ru(" пт."));
            slider->setDoubleClickReturnValue(true, 0.0);
        }
        pitch.setRange(-12.0, 12.0, 1.0);
        formants.setRange(-8.0, 8.0, 1.0);
        pitch.setValue(0.0);
        formants.setValue(0.0);
        apply.onClick = [this]
        {
            if (onApply) onApply(static_cast<float>(pitch.getValue()), static_cast<float>(formants.getValue()));
        };
        setSize(485, 174);
    }

    void resized() override
    {
        auto body = getLocalBounds().reduced(14);
        title.setBounds(body.removeFromTop(31));
        auto row = body.removeFromTop(32);
        pitchLabel.setBounds(row.removeFromLeft(124));
        pitch.setBounds(row);
        row = body.removeFromTop(32);
        formantsLabel.setBounds(row.removeFromLeft(124));
        formants.setBounds(row);
        apply.setBounds(body.removeFromBottom(30).removeFromRight(145));
    }

    std::function<void(float, float)> onApply;

private:
    juce::Label title, pitchLabel, formantsLabel;
    juce::Slider pitch, formants;
    juce::TextButton apply{ru("Обработать")};
};

juce::juce_wchar shortcutKey(juce::juce_wchar character)
{
    const auto key = juce::CharacterFunctions::toLowerCase(character);
    switch (key)
    {
        case U'ь': return 'm';
        case U'к': return 'r';
        case U'ы': return 's';
        case U'з': return 'p';
        case U'д': return 'l';
        case U'в': return 'd';
        case U'с': return 'c';
        case U'щ': return 'o';
        case U'у': return 'e';
        default: return key;
    }
}

void placeRow(juce::Rectangle<int> row, std::initializer_list<std::pair<juce::Component*, int>> items)
{
    for (const auto& [widget, width] : items)
    {
        widget->setBounds(row.removeFromLeft(width));
        row.removeFromLeft(7);
    }
}
}

Workspace::Workspace()
    : libraryPath(dataDirectory().getChildFile("Samples"))
{
    setWantsKeyboardFocus(true);
    configureWidgets();
    refreshLibrary();
    updateControls();

    juce::Component::SafePointer<Workspace> safe(this);
    if (juce::RuntimePermissions::isRequired(juce::RuntimePermissions::recordAudio)
        && !juce::RuntimePermissions::isGranted(juce::RuntimePermissions::recordAudio))
    {
        juce::RuntimePermissions::request(juce::RuntimePermissions::recordAudio,
            [safe](bool allowed) { if (safe != nullptr) safe->initialiseAudio(allowed); });
    }
    else
    {
        initialiseAudio(true);
    }
    startTimerHz(30);
}

Workspace::~Workspace()
{
    stopTimer();
    pointEditor.reset();
    pitchWindow.reset();
    effectsWindow.reset();
    guideWindow.reset();
    settingsWindow.reset();
    const auto folder = libraryPath.getParentDirectory();
    if (const auto setup = engine.devices().createStateXml(); setup && folder.createDirectory().wasOk())
        setup->writeTo(folder.getChildFile("Audio settings.xml"));
    library.setModel(nullptr);
    setLookAndFeel(nullptr);
}

void Workspace::initialiseAudio(bool permitted)
{
    const auto savedSetup = juce::XmlDocument::parse(libraryPath.getParentDirectory().getChildFile("Audio settings.xml"));
    const auto error = engine.open(permitted, savedSetup.get());
    if (error.isNotEmpty())
        report(error + ru("  /  Выберите устройство в «Вход / выход»"));
    else if (!permitted)
        report(ru("Доступ к микрофону отключён в настройках системы"));
    updateBufferOptions();
    updateControls();
}

void Workspace::configureWidgets()
{
    theme.setColour(juce::ResizableWindow::backgroundColourId, background);
    theme.setColour(juce::TextButton::buttonColourId, panel);
    theme.setColour(juce::TextButton::buttonOnColourId, mint);
    theme.setColour(juce::TextButton::textColourOffId, ink);
    theme.setColour(juce::TextButton::textColourOnId, background);
    theme.setColour(juce::ComboBox::backgroundColourId, plot);
    theme.setColour(juce::ComboBox::outlineColourId, edge);
    theme.setColour(juce::ComboBox::textColourId, ink);
    theme.setColour(juce::Label::textColourId, ink);
    theme.setColour(juce::Slider::trackColourId, lavender);
    theme.setColour(juce::Slider::thumbColourId, lavender);
    theme.setColour(juce::ToggleButton::textColourId, ink);
    theme.setColour(juce::ToggleButton::tickColourId, mint);
    theme.setColour(juce::ListBox::backgroundColourId, plot);
    theme.setColour(juce::ListBox::outlineColourId, edge);
    setLookAndFeel(&theme);

    for (auto* component : std::initializer_list<juce::Component*>{
        &live, &open, &device, &guide, &monitor, &record, &audition, &exportSource,
        &regions, &bands, &draw, &removeZone, &clearCurve, &create, &playSample, &exportSample,
        &cut, &normalize, &trim, &fade, &buffer, &axis, &zoneList, &bitDepth, &gain,
        &sourceLabel, &deviceLabel, &statusLabel, &eqHeading, &sampleHeading, &libraryHeading, &library, &plots,
        &pointTool, &allZones, &effectsButton, &presetButton, &dryButton, &slotA, &slotB, &pitchButton,
        &zoomButton, &batchButton, &loop, &snap})
        addAndMakeVisible(component);

    deviceLabel.setFont(font(11.0f));
    deviceLabel.setColour(juce::Label::textColourId, ink);
    deviceLabel.setJustificationType(juce::Justification::centredRight);
    deviceLabel.setTooltip(ru("~мс — суммарная задержка по данным драйвера. "
                              "2 пер. — длительность двух периодов буфера, если данных драйвера недостаточно."));
    statusLabel.setFont(font(11.5f));
    statusLabel.setColour(juce::Label::textColourId, muted);
    sourceLabel.setFont(font(13.0f, true));
    sourceLabel.setText(ru("Живой вход"), juce::dontSendNotification);
    eqHeading.setText(ru("Обработка частот"), juce::dontSendNotification);
    sampleHeading.setText(ru("Создание семпла"), juce::dontSendNotification);
    libraryHeading.setText(ru("Библиотека семплов"), juce::dontSendNotification);
    for (auto* label : {&eqHeading, &sampleHeading, &libraryHeading})
        label->setFont(font(14.5f, true));

    gain.setSliderStyle(juce::Slider::LinearHorizontal);
    gain.setTextBoxStyle(juce::Slider::TextBoxRight, false, 66, 24);
    gain.setRange(-60, 12, 0.1);
    gain.setTextValueSuffix(ru(" дБ"));
    gain.setDoubleClickReturnValue(true, 0.0);
    zoneList.setTextWhenNothingSelected(ru("Выберите зону"));
    zoneList.onChange = [this]
    {
        if (const auto i = zoneList.getSelectedId() - 1; i >= 0 && i < processing.eq.count)
        {
            selectedZones.reset();
            selectedZones.set(i);
            updateZone();
        }
    };

    axis.addItem(ru("Лог. шкала"), 1);
    axis.addItem(ru("Лин. шкала"), 2);
    axis.setSelectedId(1, juce::dontSendNotification);
    axis.onChange = [this] { plots.setLogarithmic(axis.getSelectedId() == 1); };
    buffer.setTextWhenNothingSelected(ru("Буфер"));
    buffer.onChange = [this]
    {
        pendingBuffer = buffer.getSelectedId();
        if (pendingBuffer != 0)
        {
            engine.setMonitoring(false);
            engine.stopPreview();
        }
    };
    bitDepth.addItem(ru("16 бит PCM"), 16);
    bitDepth.addItem(ru("24 бит PCM"), 24);
    bitDepth.addItem(ru("32 бит float"), 32);
    bitDepth.setSelectedId(24, juce::dontSendNotification);
    fade.setToggleState(true, juce::dontSendNotification);
    library.setModel(this);
    library.setMultipleSelectionEnabled(true);
    dryButton.setClickingTogglesState(true);
    dryButton.onClick = [this]
    {
        processing.bypass = dryButton.getToggleState();
        if (source && engine.isPlaying() && !libraryPreview)
        {
            replayAfterEdit = true;
            engine.stopPreview();
        }
        syncProcessing();
    };
    slotA.setToggleState(true, juce::dontSendNotification);
    slotA.onClick = [this] { switchSlot(0); };
    slotB.onClick = [this] { switchSlot(1); };
    effectsButton.onClick = [this] { openEffects(); };
    presetButton.onClick = [this] { presetMenu(); };
    pitchButton.onClick = [this] { pitchDialog(); };
    zoomButton.onClick = [this] { if (freezeCapture()) plots.toggleZoom(); };
    loop.onClick = [this] { engine.setLoop(loop.getToggleState()); };
    batchButton.onClick = [this] { exportBatch(); };
    library.setRowHeight(29);
    library.setOutlineThickness(1);

    live.onClick = [this] { goLive(); };
    open.onClick = [this] { openFile(); };
    device.onClick = [this] { openDeviceSettings(); };
    guide.onClick = [this] { openGuide(); };
    monitor.onClick = [this] { toggleMonitor(); };
    record.onClick = [this] { toggleRecord(); };
    exportSource.onClick = [this] { exportAudio(false); };
    audition.onClick = [this] { previewSource(); };

    regions.onClick = [this] { chooseTool(Plots::Tool::region); };
    bands.onClick = [this] { chooseTool(Plots::Tool::band); };
    draw.onClick = [this] { chooseTool(Plots::Tool::draw); };
    pointTool.onClick = [this] { chooseTool(Plots::Tool::point); };
    allZones.onClick = [this]
    {
        const auto allSelected = static_cast<int>(selectedZones.count()) == processing.eq.count;
        for (int i = 0; i < processing.eq.count; ++i)
            selectedZones.set(i, !allSelected);
        updateZone();
    };
    gain.onValueChange = [this]
    {
        for (int i = 0; i < processing.eq.count; ++i)
            if (selectedZones.test(i))
            {
                processing.eq.zones[i].gain = static_cast<float>(gain.getValue());
                processing.eq.zones[i].cut = false;
            }
        syncProcessing();
    };
    cut.onClick = [this]
    {
        for (int i = 0; i < processing.eq.count; ++i)
            if (selectedZones.test(i)) processing.eq.zones[i].cut = cut.getToggleState();
        updateZone();
        syncProcessing();
    };
    removeZone.onClick = [this]
    {
        if (selectedZones.none()) return;
        auto& eq = processing.eq;
        int remaining = 0;
        for (int i = 0; i < eq.count; ++i)
            if (!selectedZones.test(i))
                eq.zones[remaining++] = eq.zones[i];
        eq.count = remaining;
        selectedZones.reset();
        updateZone();
        syncProcessing();
    };
    clearCurve.onClick = [this]
    {
        processing.eq.curve.fill(0.0f);
        processing.eq.pointCount = 0;
        syncProcessing();
    };

    create.onClick = [this] { createSample(); };
    playSample.onClick = [this] { previewLibrary(); };
    exportSample.onClick = [this] { exportAudio(true); };

    plots.beginRegion = [this] { return freezeCapture(); };
    plots.addZone = [this](double low, double high, bool add)
    {
        auto& eq = processing.eq;
        if (high - low < 1.0) return;
        if (eq.count >= maxZones)
        {
            report(ru("Можно использовать до 12 зон"));
            return;
        }
        if (!add) selectedZones.reset();
        selectedZones.set(eq.count);
        eq.zones[eq.count++] = {low, high, -6.0f, false};
        updateZone();
        syncProcessing();
    };
    plots.selectZone = [this](int index, bool add)
    {
        if (!add) selectedZones.reset();
        if (index >= 0)
            selectedZones.flip(index);
        updateZone();
    };
    plots.editPoint = [this](int index, EqPoint point)
    {
        auto& eq = processing.eq;
        if (index < 0)
        {
            if (eq.pointCount == maxEqPoints)
            {
                report(ru("Можно использовать до 16 точек ЭК"));
                return -1;
            }
            index = eq.pointCount++;
        }
        eq.points[index] = point;
        syncProcessing();
        return index;
    };
    plots.editPointDetails = [this](int i) { pointDialog(i); };
    plots.removePoint = [this](int index)
    {
        auto& eq = processing.eq;
        for (int i = index; i + 1 < eq.pointCount; ++i)
            eq.points[i] = eq.points[i + 1];
        --eq.pointCount;
        syncProcessing();
    };
    plots.drawCurve = [this](int point, int previous, float db)
    {
        if (previous >= 0 && point != previous)
        {
            const auto priorGain = processing.eq.curve[previous];
            for (auto i = std::min(point, previous); i <= std::max(point, previous); ++i)
                processing.eq.curve[i] = priorGain + (db - priorGain) * (i - previous) / (point - previous);
        }
        processing.eq.curve[point] = db;
        syncProcessing();
    };

    const auto tooltipKeys = std::initializer_list<std::pair<juce::TextButton*, const char*>>{
        {&monitor, "M / Ь"}, {&record, "R / К"}, {&audition, "Пробел"}, {&open, "Ctrl/Cmd+O / Щ"},
        {&exportSource, "Ctrl/Cmd+E / У"}, {&live, "L / Д"}, {&create, "S / Ы"}, {&guide, "F1"},
        {&regions, "1"}, {&bands, "Ctrl/Shift + щелчок или перетаскивание"}, {&draw, "3"}, {&pointTool, "4: колесо меняет ширину, двойной щелчок удаляет"}, {&removeZone, "Delete"},
        {&playSample, "P / З"}, {&exportSample, "Ctrl/Cmd+Shift+E / У"}, {&clearCurve, "Shift+C / С"}};
    for (const auto& [button, key] : tooltipKeys)
        button->setTooltip(ru(key));
    device.setTooltip(ru("Выбор аудиодрайвера, микрофона и наушников (D / В)"));

    chooseTool(Plots::Tool::region);
    updateZone();
    updateAudioStatus();
    report(ru("Выделите время на волновой форме или спектрограмме. Справка — F1."));
}

void Workspace::paint(juce::Graphics& g)
{
    g.fillAll(background);
    g.setColour(edge);
    g.drawHorizontalLine(67, 0.0f, static_cast<float>(getWidth()));
    g.drawHorizontalLine(getHeight() - 28, 0.0f, static_cast<float>(getWidth()));

    const auto mark = juce::Rectangle<float>{20.0f, 19.0f, 30.0f, 30.0f};
    g.setColour(mint);
    g.fillRoundedRectangle(mark, 8.0f);
    g.setColour(background);
    for (int i = 0; i < 5; ++i)
    {
        constexpr std::array<float, 5> heights{7.0f, 12.0f, 18.0f, 11.0f, 6.0f};
        g.fillRoundedRectangle(mark.getX() + 6.0f + i * 4.0f, mark.getCentreY() - heights[i] / 2.0f,
                               2.0f, heights[i], 1.0f);
    }
    g.setColour(ink);
    g.setFont(font(24.0f, true));
    g.drawText("Sound", 59, 16, 105, 34, juce::Justification::centredLeft);
    g.setColour(panel);
    g.fillRoundedRectangle(sidebar.toFloat(), 9.0f);
    g.setColour(edge);
    for (auto y : {sampleHeading.getY() - 7, libraryHeading.getY() - 7})
        g.drawHorizontalLine(y, static_cast<float>(sidebar.getX() + 14), static_cast<float>(sidebar.getRight() - 14));
}

void Workspace::resized()
{
    auto root = getLocalBounds();
    auto header = root.removeFromTop(67).reduced(18, 18);
    header.removeFromLeft(112);
    placeRow(header, {{&open, 73}, {&record, 88}, {&monitor, 109}, {&audition, 76}, {&exportSource, 72}});
    device.setBounds(header.removeFromRight(112));
    header.removeFromRight(8);
    buffer.setBounds(header.removeFromRight(94));
    header.removeFromRight(8);
    deviceLabel.setBounds(header.withTrimmedLeft(454));

    auto status = root.removeFromBottom(28).reduced(17, 0);
    statusLabel.setBounds(status);
    root.reduce(17, 10);
    auto top = root.removeFromTop(34);
    guide.setBounds(top.removeFromRight(82));
    top.removeFromRight(7);
    axis.setBounds(top.removeFromRight(114));
    top.removeFromRight(7);
    const auto sourceWidth = std::max(155, top.getWidth() - 505);
    placeRow(top, {{&sourceLabel, sourceWidth}, {&live, 78}, {&regions, 116}, {&bands, 99}, {&draw, 93}, {&pointTool, 85}});
    root.removeFromTop(6);
    auto processingBar = root.removeFromTop(30);
    placeRow(processingBar, {{&effectsButton, 92}, {&presetButton, 84}, {&slotA, 34}, {&slotB, 34},
                            {&dryButton, 94}, {&pitchButton, 137}, {&zoomButton, 90}, {&loop, 73}});
    root.removeFromTop(9);

    sidebar = root.removeFromRight(298);
    root.removeFromRight(9);
    plots.setBounds(root);

    auto side = sidebar.reduced(13);
    eqHeading.setBounds(side.removeFromTop(29));
    side.removeFromTop(4);
    auto zoneRow = side.removeFromTop(29);
    allZones.setBounds(zoneRow.removeFromRight(83));
    zoneRow.removeFromRight(7);
    zoneList.setBounds(zoneRow);
    side.removeFromTop(5);
    gain.setBounds(side.removeFromTop(31));
    cut.setBounds(side.removeFromTop(26));
    placeRow(side.removeFromTop(29), {{&removeZone, 130}, {&clearCurve, 135}});
    side.removeFromTop(16);

    sampleHeading.setBounds(side.removeFromTop(26));
    placeRow(side.removeFromTop(26), {{&normalize, 130}, {&trim, 135}});
    placeRow(side.removeFromTop(25), {{&fade, 130}, {&snap, 135}});
    side.removeFromTop(5);
    create.setBounds(side.removeFromTop(31));
    side.removeFromTop(15);

    libraryHeading.setBounds(side.removeFromTop(27));
    auto exportRow = side.removeFromBottom(29);
    auto playRow = side.removeFromBottom(29);
    playRow.removeFromBottom(4);
    placeRow(playRow, {{&playSample, 126}, {&batchButton, 139}});
    bitDepth.setBounds(exportRow.removeFromLeft(112));
    exportRow.removeFromLeft(7);
    exportSample.setBounds(exportRow);
    side.removeFromBottom(6);
    library.setBounds(side);
}

bool Workspace::keyPressed(const juce::KeyPress& key)
{
    const auto modifiers = key.getModifiers();
    if (key == juce::KeyPress::F1Key) { openGuide(); return true; }
    const auto typed = shortcutKey(key.getTextCharacter());
    if (modifiers.isCommandDown())
    {
        const auto code = shortcutKey(static_cast<juce::juce_wchar>(key.getKeyCode()));
        if (typed == 'o' || code == 'o') { openFile(); return true; }
        if (typed == 'e' || code == 'e') { exportAudio(modifiers.isShiftDown()); return true; }
        return false;
    }

    if (key == juce::KeyPress::spaceKey) { previewSource(); return true; }
    if (key == juce::KeyPress::escapeKey)
    {
        replayAfterEdit = false;
        engine.stopPreview();
        plots.clearSelection();
        return true;
    }
    if (key == juce::KeyPress::deleteKey && selectedZones.any())
    {
        removeZone.onClick();
        return true;
    }
    switch (typed)
    {
        case 'm': toggleMonitor(); return true;
        case 'r': toggleRecord(); return true;
        case 's': createSample(); return true;
        case 'p': previewLibrary(); return true;
        case 'l': goLive(); return true;
        case 'd': openDeviceSettings(); return true;
        case '1': chooseTool(Plots::Tool::region); return true;
        case '2': chooseTool(Plots::Tool::band); return true;
        case '3': chooseTool(Plots::Tool::draw); return true;
        case '4': chooseTool(Plots::Tool::point); return true;
        case 'c': if (modifiers.isShiftDown()) { clearCurve.onClick(); return true; } break;
        default: break;
    }
    return false;
}

void Workspace::timerCallback()
{
    const auto rate = engine.sampleRate();
    const auto version = engine.deviceVersion();
    if (rate != currentRate || version != seenDeviceVersion)
    {
        currentRate = rate;
        seenDeviceVersion = version;
        processingDirty = true;
        updateBufferOptions();
    }
    if (auto* active = engine.devices().getCurrentAudioDevice();
        active != nullptr && pendingBuffer == 0 && active->getCurrentBufferSizeSamples() != buffer.getSelectedId())
        updateBufferOptions();
    if (processingDirty && engine.setProcessing(processing))
        processingDirty = false;

    if (pendingBuffer != 0 && engine.monitorIsQuiet() && !engine.isPlaying())
    {
        applyBuffer(std::exchange(pendingBuffer, 0));
        engine.setMonitoring(monitoring);
    }

    if (!source && !frozen)
        if (auto timeline = engine.liveTimeline(lastLiveFrame))
            plots.setTimeline(std::move(*timeline));
    if (replayAfterEdit && !engine.isPlaying() && !busy)
    {
        replayAfterEdit = false;
        previewSource();
    }
    if (viewDeadline != 0 && juce::Time::currentTimeMillis() >= viewDeadline && !busy)
        refreshTimeline();

    plots.setPlayhead(engine.isPlaying() && !libraryPreview
                      ? playStart + engine.previewProgress() * (playEnd - playStart) : -1.0);
    if (const auto completed = engine.takeRecordingMessage(); completed.isNotEmpty())
        report(completed);
    updateAudioStatus();
    updateControls();
}

void Workspace::updateAudioStatus()
{
    auto* active = engine.devices().getCurrentAudioDevice();
    if (active == nullptr || currentRate == 0)
    {
        deviceLabel.setText(ru("Аудиоустройство недоступно"), juce::dontSendNotification);
        return;
    }

    const auto incoming = active->getInputLatencyInSamples();
    const auto outgoing = active->getOutputLatencyInSamples();
    const auto bothKnown = engine.inputChannels() > 0 && incoming > 0 && outgoing > 0;
    const auto ms = 1000.0 * (incoming + outgoing) / currentRate;
    auto label = active->getTypeName() + "  /  " + juce::String(currentRate / 1000.0, currentRate % 1000 == 0 ? 0 : 1) + ru(" кГц");
    const auto periodsMs = 2000.0 * active->getCurrentBufferSizeSamples() / currentRate;
    label += bothKnown ? "  /  ~" + juce::String(ms, 1) + ru(" мс")
                       : ru("  /  2 пер. ") + juce::String(periodsMs, 1) + ru(" мс");
    if (const auto xruns = active->getXRunCount(); xruns >= 0)
        label += "  /  " + juce::String(xruns) + ru(" срывов");
    if (engine.droppedFrames() > 0)
        label += "  /  " + juce::String(engine.droppedFrames()) + ru(" потерь");
    deviceLabel.setText(label, juce::dontSendNotification);
}

void Workspace::updateControls()
{
    const auto recording = engine.isRecording();
    const auto playing = engine.isPlaying();
    const auto canMonitor = engine.inputChannels() > 0 && engine.outputChannels() > 0;
    if (canMonitor)
        monitor.setEnabled(true);
    monitor.setToggleState(monitoring && canMonitor, juce::dontSendNotification);
    monitor.setEnabled(canMonitor);
    record.setButtonText(recording ? ru("Стоп записи") : ru("Запись"));
    record.setColour(juce::TextButton::textColourOffId, recording ? red : ink);
    record.setEnabled(recording || engine.inputChannels() > 0);
    audition.setButtonText(playing && !libraryPreview ? ru("Стоп") : ru("Слушать"));
    playSample.setButtonText(playing && libraryPreview ? ru("Стоп семпла") : ru("Слушать семпл"));

    const auto material = source != nullptr || engine.inputChannels() > 0 || frozen;
    const auto hasSelection = library.getSelectedRow() >= 0;
    audition.setEnabled(playing || (!busy && material && engine.outputChannels() > 0));
    create.setEnabled(!busy && material);
    exportSource.setEnabled(!busy && material);
    playSample.setEnabled(playing || (!busy && hasSelection && engine.outputChannels() > 0));
    batchButton.setEnabled(!busy && hasSelection);
    pitchButton.setEnabled(!busy && material);
    zoomButton.setEnabled(material);
    exportSample.setEnabled(!busy && hasSelection);
    live.setEnabled(source != nullptr || frozen);
    open.setEnabled(!busy);
}

void Workspace::updateBufferOptions()
{
    buffer.clear(juce::dontSendNotification);
    if (auto* active = engine.devices().getCurrentAudioDevice())
    {
        auto sizes = active->getAvailableBufferSizes();
        const auto current = active->getCurrentBufferSizeSamples();
        if (current > 0)
            sizes.addIfNotAlreadyThere(current);
        sizes.sort();
        for (const auto size : sizes)
            if (size > 0)
                buffer.addItem(juce::String(size) + ru(" сэмпл."), size);
        buffer.setSelectedId(current, juce::dontSendNotification);
        buffer.setEnabled(sizes.size() > 1);
    }
    else
    {
        buffer.setEnabled(false);
    }
}

void Workspace::applyBuffer(int size)
{
    auto& devices = engine.devices();
    const auto original = devices.getAudioDeviceSetup();
    auto requested = original;
    requested.bufferSize = size;
    if (original.bufferSize != size)
    {
        const auto error = devices.setAudioDeviceSetup(requested, true);
        if (error.isNotEmpty())
        {
            const auto restore = devices.setAudioDeviceSetup(original, true);
            report(restore.isEmpty() ? error : error + "  /  " + restore);
        }
        else if (auto* active = devices.getCurrentAudioDevice())
        {
            const auto actual = active->getCurrentBufferSizeSamples();
            report(ru("Размер буфера  ") + juce::String(actual) + ru(" сэмпл."));
        }
    }
    processingDirty = !engine.setProcessing(processing);
    updateBufferOptions();
}

void Workspace::openDeviceSettings()
{
    if (auto* current = juce::DialogWindow::getCurrentlyModalComponent())
    {
        current->toFront(true);
        return;
    }
    if (!settingsWindow)
    {
        settingsWindow = std::make_unique<PanelWindow>(ru("Аудиоустройства"));
        settingsWindow->setLookAndFeel(&theme);
        settingsWindow->setContentOwned(new AudioSettingsPanel(engine), true);
    }
    settingsWindow->centreAroundComponent(this, settingsWindow->getWidth(), settingsWindow->getHeight());
    settingsWindow->setVisible(true);
    settingsWindow->enterModalState(true);
}

void Workspace::openGuide()
{
    if (juce::DialogWindow::getCurrentlyModalComponent() != nullptr)
        return;

    if (!guideWindow)
    {
        auto text = std::make_unique<juce::TextEditor>();
        text->setMultiLine(true, true);
        text->setReadOnly(true);
        text->setScrollbarsShown(true);
        text->setCaretVisible(false);
        text->setFont(font(15.0f));
        text->setColour(juce::TextEditor::backgroundColourId, plot);
        text->setColour(juce::TextEditor::textColourId, ink);
        text->setIndents(18, 16);
        text->setText(juce::String::fromUTF8(SoundManual::MANUAL_txt, SoundManual::MANUAL_txtSize), false);
        text->setCaretPosition(0);
        text->setSize(680, 555);

        guideWindow = std::make_unique<PanelWindow>(ru("Справка — Sound"));
        guideWindow->setLookAndFeel(&theme);
        guideWindow->setResizable(true, true);
        guideWindow->setResizeLimits(470, 340, 1400, 1100);
        guideWindow->setContentOwned(text.release(), true);
    }
    guideWindow->centreAroundComponent(this, guideWindow->getWidth(), guideWindow->getHeight());
    guideWindow->setVisible(true);
    guideWindow->enterModalState(true);
}

void Workspace::openEffects()
{
    if (!effectsWindow)
    {
        effectsWindow = std::make_unique<PanelWindow>(ru("Эффекты — Sound"));
        effectsWindow->setLookAndFeel(&theme);
        auto panel = std::make_unique<EffectsPanel>();
        panel->set(processing.effects);
        panel->onChange = [this](const Effects& value)
        {
            processing.effects = value;
            syncProcessing();
        };
        effectsWindow->setContentOwned(panel.release(), true);
        effectsWindow->centreAroundComponent(this, effectsWindow->getWidth(), effectsWindow->getHeight());
    }
    effectsWindow->setVisible(true);
    effectsWindow->toFront(true);
}

void Workspace::pointDialog(int index)
{
    if (index < 0 || index >= processing.eq.pointCount || juce::Component::getCurrentlyModalComponent())
        return;
    const auto point = processing.eq.points[index];
    pointEditor = std::make_unique<juce::AlertWindow>(ru("Точка эквалайзера"),
        ru("Укажи центральную частоту, усиление и добротность (Q)."), juce::MessageBoxIconType::NoIcon, this);
    pointEditor->setLookAndFeel(&theme);
    pointEditor->addTextEditor("hz", juce::String(point.hz, 1), ru("Частота, Гц"));
    pointEditor->addTextEditor("db", juce::String(point.gain, 1), ru("Усиление, дБ"));
    pointEditor->addTextEditor("q", juce::String(point.q, 2), ru("Добротность Q"));
    pointEditor->addButton(ru("Применить"), 1, juce::KeyPress(juce::KeyPress::returnKey));
    pointEditor->addButton(ru("Отмена"), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    pointEditor->enterModalState(true, juce::ModalCallbackFunction::create(
        [safe = juce::Component::SafePointer<Workspace>(this), index](int result)
    {
        if (safe == nullptr || result != 1 || index >= safe->processing.eq.pointCount)
            return;
        const auto readValue = [&safe](const char* key) -> std::optional<double>
        {
            const auto text = safe->pointEditor->getTextEditorContents(key).trim().replaceCharacter(',', '.');
            if (!text.containsAnyOf("0123456789") || !text.containsOnly("0123456789.-")
                || text.indexOfChar('.') != text.lastIndexOfChar('.') || text.lastIndexOfChar('-') > 0)
                return {};
            return text.getDoubleValue();
        };
        const auto hz = readValue("hz");
        const auto db = readValue("db");
        const auto q = readValue("q");
        if (!hz || !db || !q || *hz < 20.0 || *hz > 20000.0 || *db < -60.0 || *db > 12.0 || *q < 0.5 || *q > 40.0)
        {
            safe->report(ru("Диапазоны: 20–20 000 Гц, −60…+12 дБ, Q от 0,5 до 40"));
            return;
        }
        safe->processing.eq.points[index] = {*hz, static_cast<float>(*db), static_cast<float>(*q)};
        safe->syncProcessing();
    }));
}

void Workspace::switchSlot(int slot)
{
    if (slot == activeSlot) return;
    const auto bypass = processing.bypass;
    std::swap(processing, otherSlot);
    processing.bypass = bypass;
    selectedZones.reset();
    activeSlot = slot;
    slotA.setToggleState(slot == 0, juce::dontSendNotification);
    slotB.setToggleState(slot == 1, juce::dontSendNotification);
    if (effectsWindow)
        static_cast<EffectsPanel*>(effectsWindow->getContentComponent())->set(processing.effects);
    if (source && engine.isPlaying() && !libraryPreview)
    {
        replayAfterEdit = true;
        engine.stopPreview();
    }
    updateZone();
    syncProcessing();
}

void Workspace::presetMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, ru("Сохранить текущий пресет…"));
    menu.addItem(2, ru("Загрузить пресет…"));
    menu.addSeparator();
    menu.addItem(3, activeSlot == 0 ? ru("Копировать A в B") : ru("Копировать B в A"));
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetButton),
        [safe = juce::Component::SafePointer<Workspace>(this)](int id)
    {
        if (safe == nullptr || id == 0) return;
        const auto folder = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
        if (id == 1)
        {
            safe->chooseFile(true, ru("Сохранить пресет Sound"), folder.getChildFile("Sound.soundpreset"), "*.soundpreset",
                [safe, current = safe->processing](const juce::File& path)
                {
                    if (safe != nullptr)
                        safe->report(savePreset(current, path) ? ru("Пресет сохранён") : ru("Не удалось сохранить пресет"));
                }, "soundpreset");
        }
        if (id == 2)
        {
            safe->chooseFile(false, ru("Загрузить пресет Sound"), folder, "*.soundpreset",
                [safe](const juce::File& path)
                {
                    if (safe == nullptr) return;
                    if (auto preset = loadPreset(path))
                    {
                        preset->bypass = safe->processing.bypass;
                        safe->processing = *preset;
                        safe->selectedZones.reset();
                        if (safe->effectsWindow)
                            static_cast<EffectsPanel*>(safe->effectsWindow->getContentComponent())->set(preset->effects);
                        safe->updateZone();
                        safe->syncProcessing();
                        safe->report(ru("Пресет загружен: ") + path.getFileNameWithoutExtension());
                    }
                    else
                    {
                        safe->report(ru("Не удалось прочитать пресет Sound"));
                    }
                });
        }
        if (id == 3)
        {
            safe->otherSlot = safe->processing;
            safe->report(ru("Настройки скопированы в другой слот"));
        }
    });
}

void Workspace::pitchDialog()
{
    if (busy || juce::Component::getCurrentlyModalComponent() != nullptr || !freezeCapture())
        return;

    if (!pitchWindow)
    {
        pitchWindow = std::make_unique<PanelWindow>(ru("Тон и форманты"));
        pitchWindow->setLookAndFeel(&theme);
        auto panel = std::make_unique<PitchPanel>();
        panel->onApply = [this](float pitch, float formants)
        {
            pitchWindow->closeButtonPressed();
            if ((pitch == 0.0f && formants == 0.0f) || busy || !source) return;
            engine.stopPreview();
            replayAfterEdit = false;
            report(ru("Обработка тона и формант…"));
            runJob([this, clip = source, pitch, formants, settings = processing, request = ++sourceRequest, version = timelineVersion]() -> Task
            {
                auto shifted = transposeClip(*clip, pitch, formants);
                auto timeline = shifted ? buildTimeline(*shifted, settings) : Timeline{};
                return [this, shifted = std::move(shifted), timeline = std::move(timeline), request, version]() mutable
                {
                    if (request != sourceRequest) return;
                    if (version != timelineVersion) viewDeadline = juce::Time::currentTimeMillis();
                    ++timelineVersion;
                    if (!shifted)
                    {
                        report(ru("Не удалось изменить тон и форманты"));
                        return;
                    }
                    source = std::move(shifted);
                    frozen = true;
                    sourceLabel.setText(source->name + ru(" · тон"), juce::dontSendNotification);
                    plots.clearSelection();
                    plots.setWaveformSource(source);
                    plots.setTimeline(std::move(timeline));
                    report(ru("Тон и форманты изменены. Воспроизведите или экспортируйте результат."));
                };
            });
        };
        pitchWindow->setContentOwned(panel.release(), true);
    }
    pitchWindow->centreAroundComponent(this, pitchWindow->getWidth(), pitchWindow->getHeight());
    pitchWindow->setVisible(true);
    pitchWindow->enterModalState(true);
}

void Workspace::toggleMonitor()
{
    if (engine.inputChannels() == 0 || engine.outputChannels() == 0)
    {
        report(ru("Выберите вход и выход в настройках аудиоустройств."));
        return;
    }
    monitoring = !monitoring;
    if (pendingBuffer == 0)
        engine.setMonitoring(monitoring);
    report(monitoring ? ru("Мониторинг включён. Громкость настраивается в «Вход / выход».")
                      : ru("Мониторинг выключен."));
    updateControls();
}

void Workspace::toggleRecord()
{
    if (engine.isRecording())
    {
        engine.stopRecording();
        return;
    }
    if (engine.inputChannels() == 0)
        return;
    const auto filename = ru("Запись ") + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H%M%S") + ".wav";
    chooseFile(true, ru("Запись обработанного входа в WAV"),
               juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile(filename), "*.wav",
               [this](const juce::File& selected)
               {
                   if (engine.startRecording(selected, bitDepth.getSelectedId()))
                       report(ru("Запись обработанного входа в ") + selected.getFileName());
                   else
                       report(ru("Не удалось начать запись"));
               });
}

void Workspace::syncProcessing()
{
    plots.setProcessing(processing, selectedZones);
    processingDirty = true;
    if (source && !source->processed)
    {
        ++timelineVersion;
        viewDeadline = juce::Time::currentTimeMillis() + 220;
    }
}

void Workspace::updateZone()
{
    const auto& eq = processing.eq;
    const auto count = static_cast<int>(selectedZones.count());
    auto first = -1;
    auto allCut = count > 0;
    zoneList.clear(juce::dontSendNotification);
    for (int i = 0; i < eq.count; ++i)
    {
        zoneList.addItem(frequencyText(eq.zones[i].low) + ru(" – ") + frequencyText(eq.zones[i].high), i + 1);
        if (!selectedZones.test(i)) continue;
        if (first < 0) first = i;
        allCut = allCut && eq.zones[i].cut;
    }
    zoneList.setTextWhenNothingSelected(count > 1 ? ru("Выбрано: ") + juce::String(count) : ru("Выберите зону"));
    zoneList.setSelectedId(count == 1 ? first + 1 : 0, juce::dontSendNotification);
    gain.setEnabled(first >= 0 && !allCut);
    gain.setValue(first >= 0 ? eq.zones[first].gain : 0.0, juce::dontSendNotification);
    if (first >= 0) cut.setEnabled(true);
    cut.setToggleState(allCut, juce::dontSendNotification);
    cut.setEnabled(first >= 0);
    allZones.setEnabled(eq.count > 0);
    removeZone.setEnabled(first >= 0);
    removeZone.setButtonText(count > 1 ? ru("Удалить зоны") : ru("Удалить зону"));
    plots.setProcessing(processing, selectedZones);
}

void Workspace::chooseTool(Plots::Tool tool)
{
    regions.setToggleState(tool == Plots::Tool::region, juce::dontSendNotification);
    bands.setToggleState(tool == Plots::Tool::band, juce::dontSendNotification);
    draw.setToggleState(tool == Plots::Tool::draw, juce::dontSendNotification);
    pointTool.setToggleState(tool == Plots::Tool::point, juce::dontSendNotification);
    plots.setTool(tool);
}

void Workspace::refreshTimeline()
{
    viewDeadline = 0;
    if (!source || source->processed)
        return;
    runJob([this, clip = source, settings = processing, version = timelineVersion]() -> Task
    {
        auto timeline = buildTimeline(*clip, settings);
        return [this, version, timeline = std::move(timeline)]() mutable
        {
            if (version == timelineVersion)
                plots.setTimeline(std::move(timeline));
        };
    });
}

void Workspace::openFile()
{
    if (busy)
        return;
    chooseFile(false, ru("Открыть аудиофайл (моно или стерео)"), {}, "*.wav;*.aif;*.aiff;*.flac;*.ogg",
       [this](const juce::File& file)
       {
           engine.stopPreview();
           report(ru("Открывается ") + file.getFileName());
           runJob([this, file, settings = processing, request = ++sourceRequest, version = timelineVersion]() -> Task
           {
               auto clip = readClip(file);
               auto timeline = clip ? buildTimeline(*clip, settings) : Timeline{};
               return [this, clip = std::move(clip), timeline = std::move(timeline), request, version]() mutable
               {
                   if (request != sourceRequest)
                       return;
                   if (version != timelineVersion) viewDeadline = juce::Time::currentTimeMillis();
                   ++timelineVersion;
                   if (!clip)
                   {
                       report(ru("Не удалось открыть файл. Выберите WAV, AIFF, FLAC или Ogg Vorbis (моно или стерео)."));
                       return;
                   }
                   source = std::move(clip);
                   plots.setWaveformSource(source);
                   frozen = false;
                   sourceLabel.setText(source->name, juce::dontSendNotification);
                   plots.clearSelection();
                   plots.setTimeline(std::move(timeline));
                   report(ru("Файл загружен. Выделите участок, чтобы создать семпл."));
               };
           });
       });
}

void Workspace::goLive()
{
    ++timelineVersion;
    ++sourceRequest;
    ++previewRequest;
    engine.stopPreview();
    source.reset();
    replayAfterEdit = false;
    plots.setWaveformSource({});
    frozen = false;
    plots.clearSelection();
    sourceLabel.setText(ru("Живой вход"), juce::dontSendNotification);
    lastLiveFrame = -1;
    if (auto timeline = engine.liveTimeline(lastLiveFrame))
        plots.setTimeline(std::move(*timeline));
    report(ru("Живой вход. Всегда доступны последние 12 секунд."));
}

bool Workspace::freezeCapture()
{
    if (source)
        return true;
    auto capture = engine.freeze();
    if (!capture.clip)
    {
        report(ru("Ожидание сигнала на входе"));
        return false;
    }
    ++timelineVersion;
    source = std::move(capture.clip);
    plots.setWaveformSource(source);
    viewDeadline = juce::Time::currentTimeMillis() + 220;
    frozen = true;
    plots.setTimeline(std::move(capture.timeline));
    sourceLabel.setText(ru("Снимок входа"), juce::dontSendNotification);
    report(ru("Снимок входа. S / Ы создаёт семпл."));
    return true;
}

std::pair<int, int> Workspace::selectionFrames() const
{
    const auto [left, right] = plots.range();
    const auto frames = source->audio.getNumSamples();
    const auto first = static_cast<int>(std::floor(left * frames));
    const auto end = static_cast<int>(std::ceil(right * frames));
    return snap.getToggleState() ? snapSelection(*source, first, end) : std::pair{first, end};
}

void Workspace::createSample()
{
    if (busy || !freezeCapture())
        return;
    const auto [first, end] = selectionFrames();
    const SampleOptions options{trim.getToggleState(), normalize.getToggleState(), fade.getToggleState()};
    report(ru("Создание семпла"));
    runJob([this, clip = source, first, end, settings = processing, options, folder = libraryPath]() -> Task
    {
        auto result = makeSample(*clip, first, end, settings, options);
        const auto file = folder.getNonexistentChildFile(juce::File::createLegalFileName(clip->name) + ru(" — Семпл"), ".wav");
        const auto saved = result && folder.createDirectory().wasOk() && saveClip(*result, file, 32);
        return [this, hasResult = result != nullptr, file, saved]
        {
            if (saved)
            {
                refreshLibrary(file);
                report(ru("Добавлено в библиотеку  /  ") + file.getFileNameWithoutExtension());
            }
            else
                report(hasResult ? ru("Не удалось сохранить семпл") : ru("После обрезки тишины выделение пустое"));
        };
    });
}

void Workspace::previewSource()
{
    replayAfterEdit = false;
    if (engine.isPlaying())
    {
        engine.stopPreview();
        return;
    }
    if (busy || engine.outputChannels() == 0 || !freezeCapture())
        return;
    const auto [first, end] = selectionFrames();
    const auto frames = static_cast<double>(source->audio.getNumSamples());
    const auto left = first / frames;
    const auto right = end / frames;
    runJob([this, clip = source, first, end, left, right, settings = processing,
            rate = engine.sampleRate(), request = ++previewRequest]() -> Task
    {
        const auto region = makeSample(*clip, first, end, settings, {});
        auto rendered = region ? preparePreview(*region, rate) : nullptr;
        return [this, rendered = std::shared_ptr<Clip>(std::move(rendered)), request, left, right]() mutable
        {
            if (request != previewRequest)
                return;
            libraryPreview = false;
            playStart = left;
            playEnd = right;
            if (!rendered || !engine.play(std::make_unique<Clip>(std::move(*rendered))))
                report(ru("Не удалось прослушать выделение. Проверьте устройство вывода."));
        };
    });
}

void Workspace::previewLibrary()
{
    if (engine.isPlaying())
    {
        engine.stopPreview();
        return;
    }
    const auto row = library.getSelectedRow();
    if (busy || engine.outputChannels() == 0 || row < 0 || row >= libraryFiles.size())
        return;
    runJob([this, file = libraryFiles[row], rate = engine.sampleRate(), request = ++previewRequest]() -> Task
    {
        const auto clip = readClip(file);
        auto rendered = clip ? preparePreview(*clip, rate) : nullptr;
        return [this, rendered = std::shared_ptr<Clip>(std::move(rendered)), request]() mutable
        {
            if (request != previewRequest)
                return;
            libraryPreview = true;
            if (!rendered || !engine.play(std::make_unique<Clip>(std::move(*rendered))))
                report(ru("Не удалось прослушать семпл. Проверьте устройство вывода."));
        };
    });
}

void Workspace::exportAudio(bool fromLibrary)
{
    if (busy)
        return;
    juce::File file;
    if (fromLibrary)
    {
        const auto row = library.getSelectedRow();
        if (row < 0 || row >= libraryFiles.size())
            return;
        file = libraryFiles[row];
    }
    else if (!freezeCapture())
    {
        return;
    }

    const auto stem = fromLibrary ? file.getFileNameWithoutExtension() : source->name + ru(" — Обработка");
    auto folder = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
    if (!folder.isDirectory())
        folder = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    const auto [first, end] = fromLibrary ? std::pair{0, 0} : selectionFrames();
    chooseFile(true, ru("Экспорт WAV"), folder.getChildFile(juce::File::createLegalFileName(stem) + ".wav"), "*.wav",
       [this, file, clip = fromLibrary ? ClipPtr{} : source, first, end, settings = processing](const juce::File& target)
       {
           report(ru("Экспорт в ") + target.getFileName());
           runJob([this, file, clip, target, first, end, settings, bits = bitDepth.getSelectedId()]() -> Task
           {
               auto result = clip ? makeSample(*clip, first, end, settings, {}) : readClip(file);
               const auto ok = result && saveClip(*result, target, bits);
               return [this, ok, target]
               {
                   report(ok ? ru("Экспортировано  ") + target.getFileName() : ru("Не удалось экспортировать WAV"));
               };
           });
       });
}

void Workspace::exportBatch()
{
    if (busy) return;

    juce::Array<juce::File> selected;
    for (int i = 0; i < library.getNumSelectedRows(); ++i)
    {
        const auto row = library.getSelectedRow(i);
        if (row >= 0 && row < libraryFiles.size()) selected.add(libraryFiles[row]);
    }
    if (selected.isEmpty()) return;
    chooseFile(false, ru("Папка пакетного экспорта"),
               juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*",
               [this, selected](const juce::File& folder)
    {
        runJob([this, selected, folder, bits = bitDepth.getSelectedId()]() -> Task
        {
            int saved = 0;
            for (const auto& file : selected)
            {
                const auto clip = readClip(file);
                const auto out = folder.getNonexistentChildFile(file.getFileNameWithoutExtension(), ".wav");
                if (clip && saveClip(*clip, out, bits)) ++saved;
            }
            return [this, saved, total = selected.size()]
            {
                report(ru("Экспортировано семплов: ") + juce::String(saved) + " / " + juce::String(total));
            };
        });
    }, {}, true);
}

void Workspace::chooseFile(bool save, juce::String title, juce::File start, juce::String wildcard,
                           FileAction action, juce::String extension, bool directory)
{
    if (chooser != nullptr)
        return;
    chooser = std::make_unique<juce::FileChooser>(title, start, wildcard, false, false, this);
    const auto mode = (directory ? juce::FileBrowserComponent::canSelectDirectories : juce::FileBrowserComponent::canSelectFiles)
                   | (save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                           : juce::FileBrowserComponent::openMode);
    juce::Component::SafePointer<Workspace> safe(this);
    chooser->launchAsync(mode, [safe, action = std::move(action), save, extension](const juce::FileChooser& picker)
    {
        const auto result = picker.getResult();
        juce::MessageManager::callAsync([safe, result, action, save, extension]
        {
            if (safe == nullptr)
                return;
            safe->chooser.reset();
            if (result != juce::File{})
            {
                const auto target = save ? result.withFileExtension(extension) : result;
                if (save && target != result && target.exists())
                {
                    safe->report(ru("Файл уже существует. Выберите его явно, чтобы заменить."));
                    return;
                }
                action(target);
            }
        });
    });
}

void Workspace::runJob(Job job)
{
    busy = true;
    updateControls();
    juce::Component::SafePointer<Workspace> safe(this);
    jobs.addJob(std::function<void()>([safe, job = std::move(job)]
    {
        Task complete;
        try
        {
            complete = job();
        }
        catch (const std::exception&)
        {
            complete = [safe] { if (safe != nullptr) safe->report(ru("Не удалось обработать аудио")); };
        }
        juce::MessageManager::callAsync([safe, complete = std::move(complete)]
        {
            if (safe != nullptr)
            {
                safe->busy = false;
                if (complete) complete();
                safe->updateControls();
            }
        });
    }));
}

void Workspace::refreshLibrary(const juce::File& select)
{
    libraryFiles = libraryPath.findChildFiles(juce::File::findFiles, false, "*.wav");
    libraryFiles.sort();
    library.updateContent();
    const auto index = libraryFiles.indexOf(select);
    if (index >= 0)
        library.selectRow(index);
    updateControls();
}

void Workspace::report(juce::String next)
{
    statusLabel.setText(next, juce::dontSendNotification);
}

int Workspace::getNumRows() { return libraryFiles.size(); }

void Workspace::paintListBoxItem(int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (row < 0 || row >= libraryFiles.size())
        return;
    if (selected)
    {
        g.setColour(mint.withAlpha(0.13f));
        g.fillAll();
    }
    g.setColour(selected ? mint : ink);
    g.setFont(font(13.0f));
    g.drawFittedText(libraryFiles[row].getFileNameWithoutExtension(), 10, 0, width - 18, height,
                     juce::Justification::centredLeft, 1);
}

void Workspace::listBoxItemDoubleClicked(int row, const juce::MouseEvent&)
{
    library.selectRow(row);
    previewLibrary();
}

void Workspace::selectedRowsChanged(int) { updateControls(); }
}
