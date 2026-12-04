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

class NoisePanel final : public juce::Component
{
public:
    NoisePanel()
    {
        for (auto* component : std::initializer_list<juce::Component*>{&hint, &modeLabel, &amountLabel, &mode, &amount, &restore, &apply})
            addAndMakeVisible(component);
        modeLabel.setText(ru("Профиль"), juce::dontSendNotification);
        amountLabel.setText(ru("Сила"), juce::dontSendNotification);
        mode.addItem(ru("Определить автоматически"), 1);
        mode.addItem(ru("Выделенный участок чистого фона"), 2);
        mode.setSelectedId(1, juce::dontSendNotification);
        amount.setSliderStyle(juce::Slider::LinearHorizontal);
        amount.setTextBoxStyle(juce::Slider::TextBoxRight, false, 70, 24);
        amount.setRange(10.0, 100.0, 1.0);
        amount.setTextValueSuffix(" %");
        amount.setValue(65.0);
        amount.setDoubleClickReturnValue(true, 65.0);
        apply.onClick = [this]
        {
            if (onApply) onApply(static_cast<float>(amount.getValue()) / 100.0f, mode.getSelectedId() == 2);
        };
        restore.onClick = [this] { if (onRestore) onRestore(); };
        setSize(535, 200);
    }

    void configure(bool hasProfile, bool canRestore)
    {
        mode.setItemEnabled(2, hasProfile);
        mode.setSelectedId(1, juce::dontSendNotification);
        restore.setVisible(canRestore);
        hint.setText(hasProfile
            ? ru("Фоновая обработка всей записи. Выбирай профиль по выделению, только если в нём слышен один шум.")
            : ru("Убирает постоянный фон из записи. Для точного профиля сначала выдели хотя бы 0,2 с чистого шума."),
            juce::dontSendNotification);
    }

    void resized() override
    {
        auto body = getLocalBounds().reduced(14);
        hint.setBounds(body.removeFromTop(52));
        auto row = body.removeFromTop(34);
        modeLabel.setBounds(row.removeFromLeft(100));
        mode.setBounds(row.reduced(0, 2));
        row = body.removeFromTop(37);
        amountLabel.setBounds(row.removeFromLeft(100));
        amount.setBounds(row);
        row = body.removeFromBottom(31);
        apply.setBounds(row.removeFromRight(138));
        restore.setBounds(row.removeFromLeft(168));
    }

    std::function<void(float, bool)> onApply;
    std::function<void()> onRestore;

private:
    juce::Label hint, modeLabel, amountLabel;
    juce::ComboBox mode;
    juce::Slider amount;
    juce::TextButton restore{ru("Вернуть до обработки")}, apply{ru("Убрать шум")};
};

juce::String displayTime(int seconds)
{
    const auto minutes = seconds / 60;
    const auto rest = seconds % 60;
    return juce::String(minutes).paddedLeft('0', 2) + ":" + juce::String(rest).paddedLeft('0', 2);
}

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
    automationWindow.reset();
    textureWindow.reset();
    parallelWindow.reset();
    dynamicsWindow.reset();
    noiseWindow.reset();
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
        &zoomButton, &batchButton, &loop, &snap, &liveSpectrum, &noiseButton, &recordPause, &workStatus, &recordStatus, &advanced})
        addAndMakeVisible(component);

    for (auto* label : {&workStatus, &recordStatus})
    {
        label->setFont(font(12.5f, true));
        label->setMinimumHorizontalScale(1.0f);
    }
    showWork(Notice::idle, ru("Живой вход · выбери файл или запиши звук"));
    setNotice(recordStatus, recordTone, Notice::idle, ru("Запись выключена"));
    liveSpectrum.onToggle = [this]
    {
        if (liveSpectrum.isExpanded()) lastInputFrame = -1;
        resized();
        repaint();
    };
    advanced.onClick = [this] { advancedMenu(); };
    advanced.setTooltip(ru("Кисть, динамический ЭК, автоматизация, гранулы и параллельный микс"));
    plots.setWantsKeyboardFocus(true);
    noiseButton.onClick = [this] { noiseDialog(); };
    noiseButton.setTooltip(ru("Спектральное шумоподавление для файла или снимка. Живой вход продолжает работать."));
    recordPause.setVisible(false);
    recordPause.onClick = [this]
    {
        engine.toggleRecordingPause();
        updateRecordingStatus();
    };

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

    plots.beginRegion = [this] { return (!plots.brushing() || !busy) && freezeCapture(); };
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
        {&regions, "1"}, {&bands, "Ctrl/Shift + щелчок или перетаскивание"}, {&draw, "3 · рисуй общую окраску: выше 0 дБ усиливает, ниже приглушает"}, {&pointTool, "4: колесо меняет ширину, двойной щелчок удаляет"}, {&removeZone, "Delete"},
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
    for (const auto& [badge, state] : {std::pair{workBadge, workTone}, std::pair{recordBadge, recordTone}})
    {
        g.setColour(panel);
        g.fillRoundedRectangle(badge.toFloat(), 6.0f);
        const auto colour = state == Notice::recording || state == Notice::error ? red
            : (state == Notice::working ? lavender : (state == Notice::ready ? mint : muted));
        g.setColour(colour);
        g.fillEllipse(badge.getX() + 10.0f, badge.getCentreY() - 3.5f, 7.0f, 7.0f);
    }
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
                            {&dryButton, 94}, {&noiseButton, 112}, {&pitchButton, 137}, {&zoomButton, 79}, {&loop, 67}, {&advanced, 151}});
    root.removeFromTop(6);

    auto badges = root.removeFromTop(31);
    recordBadge = badges.removeFromRight(std::max(340, badges.getWidth() * 4 / 10));
    badges.removeFromRight(8);
    workBadge = badges;
    workStatus.setBounds(workBadge.withTrimmedLeft(21).withTrimmedRight(8));
    auto recordText = recordBadge.withTrimmedLeft(21).withTrimmedRight(5);
    recordPause.setBounds(recordText.removeFromRight(96).reduced(0, 3));
    recordStatus.setBounds(recordText.withTrimmedRight(4));
    root.removeFromTop(8);

    sidebar = root.removeFromRight(298);
    root.removeFromRight(9);
    liveSpectrum.setBounds(root.removeFromTop(liveSpectrum.preferredHeight()));
    root.removeFromTop(8);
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

    if (key == juce::KeyPress::returnKey && plots.brushing() && !plots.brushMarks().empty())
    {
        applyBrush();
        return true;
    }
    if (key == juce::KeyPress::spaceKey) { previewSource(); return true; }
    if (key == juce::KeyPress::escapeKey)
    {
        replayAfterEdit = false;
        engine.stopPreview();
        if (plots.brushing()) plots.clearBrush();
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
        case '5': chooseTool(Plots::Tool::brush); return true;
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
    liveSpectrum.setInputAvailable(engine.inputChannels() > 0);
    if (liveSpectrum.isExpanded())
        if (auto latest = engine.inputSpectrum(lastInputFrame))
            liveSpectrum.update(*latest);

    const auto canWork = !busy && chooser == nullptr && juce::Component::getCurrentlyModalComponent() == nullptr;
    if (replayAfterEdit && !engine.isPlaying() && canWork)
    {
        replayAfterEdit = false;
        previewSource();
    }
    if (viewDeadline != 0 && juce::Time::currentTimeMillis() >= viewDeadline && canWork && !busy)
        refreshTimeline();

    plots.setPlayhead(engine.isPlaying() && !libraryPreview
                      ? playStart + engine.previewProgress() * (playEnd - playStart) : -1.0);
    updateRecordingStatus();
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

void Workspace::setNotice(juce::Label& label, Notice& state, Notice next, const juce::String& text)
{
    if (state != next)
    {
        state = next;
        label.setColour(juce::Label::textColourId, next == Notice::error || next == Notice::recording ? red
            : (next == Notice::ready ? mint : (next == Notice::working ? lavender : muted)));
        repaint(&label == &workStatus ? workBadge : recordBadge);
    }
    if (label.getText() != text)
    {
        label.setText(text, juce::dontSendNotification);
        label.setTooltip(text);
    }
}

void Workspace::showWork(Notice state, const juce::String& text)
{
    setNotice(workStatus, workTone, state, text);
}

void Workspace::updateRecordingStatus()
{
    using State = AudioEngine::RecordState;
    if (auto result = engine.takeRecordingResult())
    {
        recordingNotice = result->message;
        lastRecordTone = result->success ? Notice::ready : Notice::error;
        report(result->message);
    }

    const auto state = engine.recordingState();
    recordPause.setVisible(state == State::capturing || state == State::paused);
    recordPause.setButtonText(state == State::paused ? ru("Продолжить") : ru("Пауза"));
    recordStatus.setBounds(recordBadge.withTrimmedLeft(21).withTrimmedRight(recordPause.isVisible() ? 105 : 8));
    if (state == State::finalising)
        setNotice(recordStatus, recordTone, Notice::working, ru("Сохранение WAV…"));
    else if (state == State::capturing || state == State::paused)
    {
        const auto heading = state == State::paused ? ru("Пауза")
            : (engine.inputChannels() > 0 ? ru("Идёт запись") : ru("Нет входа"));
        setNotice(recordStatus, recordTone, state == State::paused ? Notice::working : Notice::recording,
                  heading + " " + displayTime(engine.recordingSeconds()) + ru(" · ") + recordingName);
    }
    else
        setNotice(recordStatus, recordTone, lastRecordTone,
                  recordingNotice.isEmpty() ? ru("Запись выключена") : recordingNotice);
}

void Workspace::updateControls()
{
    using State = AudioEngine::RecordState;
    const auto recording = engine.recordingState();
    const auto activeRecording = recording == State::capturing || recording == State::paused;
    const auto playing = engine.isPlaying();
    const auto canMonitor = engine.inputChannels() > 0 && engine.outputChannels() > 0;
    if (canMonitor)
        monitor.setEnabled(true);
    monitor.setToggleState(monitoring && canMonitor, juce::dontSendNotification);
    monitor.setEnabled(canMonitor);
    record.setButtonText(activeRecording ? ru("Стоп записи") : (recording == State::finalising ? ru("Сохранение…") : ru("Запись")));
    record.setColour(juce::TextButton::textColourOffId, activeRecording ? red : ink);
    record.setColour(juce::TextButton::buttonColourId, activeRecording ? red.withAlpha(0.13f).overlaidWith(panel.withAlpha(0.65f)) : panel);
    record.setEnabled(activeRecording || (recording == State::idle && engine.inputChannels() > 0));
    audition.setButtonText(playing && !libraryPreview ? ru("Стоп") : ru("Слушать"));
    playSample.setButtonText(playing && libraryPreview ? ru("Стоп семпла") : ru("Слушать семпл"));

    const auto material = source != nullptr || engine.inputChannels() > 0 || frozen;
    const auto hasSelection = library.getSelectedRow() >= 0;
    audition.setEnabled(playing || (!busy && material && engine.outputChannels() > 0));
    create.setEnabled(!busy && material);
    create.setButtonText(jobKind == JobKind::sample ? ru("Создаётся семпл…") : ru("Создать семпл"));
    noiseButton.setEnabled(!busy && material);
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

void Workspace::advancedMenu()
{
    juce::PopupMenu menu;
    menu.addItem(1, ru("Спектральная кисть (5)"), !busy);
    menu.addItem(2, ru("Применить кисть (Enter)"), !busy && !plots.brushMarks().empty());
    menu.addItem(3, ru("Очистить мазки"), !plots.brushMarks().empty());
    menu.addSeparator();
    menu.addItem(4, ru("Динамический ЭК и параллельный микс"));
    menu.addItem(5, ru("Автоматизация по времени"), !busy);
    menu.addItem(6, ru("Гранулы и спектральная заморозка"), !busy);
    menu.addItem(7, ru("Отменить последнее редактирование"), !busy && beforeAdvanced != nullptr);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&advanced),
        [safe = juce::Component::SafePointer<Workspace>(this)](int id)
    {
        if (safe == nullptr) return;
        switch (id)
        {
            case 1: safe->chooseTool(Plots::Tool::brush); break;
            case 2: safe->applyBrush(); break;
            case 3: safe->plots.clearBrush(); break;
            case 4: safe->openDynamics(); break;
            case 5: safe->openAutomation(); break;
            case 6: safe->openTexture(); break;
            case 7:
                safe->renderEdit(SourceEdit::undo, ru("Восстановление…"), ru("Отменено последнее редактирование"),
                    [original = safe->beforeAdvanced](const Clip&) { return original; });
                break;
            default: break;
        }
    });
}

void Workspace::openDynamics()
{
    if (!dynamicsWindow)
    {
        dynamicsWindow = std::make_unique<PanelWindow>(ru("Динамический ЭК и микс"));
        dynamicsWindow->setLookAndFeel(&theme);
        auto panel = std::make_unique<DynamicsPanel>();
        panel->onChange = [this](DynamicBand band, MixLevels mix)
        {
            processing.dynamic = band;
            processing.mix = mix;
            syncProcessing();
        };
        panel->onParallel = [this] { openParallelEffects(); };
        dynamicsWindow->setContentOwned(panel.release(), true);
        dynamicsWindow->centreAroundComponent(this, dynamicsWindow->getWidth(), dynamicsWindow->getHeight());
    }
    static_cast<DynamicsPanel*>(dynamicsWindow->getContentComponent())->set(processing.dynamic, processing.mix);
    dynamicsWindow->setVisible(true);
    dynamicsWindow->toFront(true);
}

void Workspace::openParallelEffects()
{
    if (!parallelWindow)
    {
        parallelWindow = std::make_unique<PanelWindow>(ru("Эффекты второй цепочки"));
        parallelWindow->setLookAndFeel(&theme);
        auto panel = std::make_unique<EffectsPanel>(false);
        panel->onChange = [this](const Effects& value)
        {
            processing.parallelEffects = value;
            syncProcessing();
        };
        parallelWindow->setContentOwned(panel.release(), true);
        parallelWindow->centreAroundComponent(this, parallelWindow->getWidth(), parallelWindow->getHeight());
    }
    static_cast<EffectsPanel*>(parallelWindow->getContentComponent())->set(processing.parallelEffects);
    parallelWindow->setVisible(true);
    parallelWindow->toFront(true);
}

void Workspace::openAutomation()
{
    if (busy || !freezeCapture()) return;
    if (!automationWindow)
    {
        automationWindow = std::make_unique<PanelWindow>(ru("Автоматизация"));
        automationWindow->setLookAndFeel(&theme);
        auto panel = std::make_unique<AutomationPanel>();
        panel->onChange = [this](const Automation& automation)
        {
            processing.automation = automation;
            syncProcessing();
        };
        automationWindow->setContentOwned(panel.release(), true);
        automationWindow->centreAroundComponent(this, automationWindow->getWidth(), automationWindow->getHeight());
    }
    static_cast<AutomationPanel*>(automationWindow->getContentComponent())
        ->set(processing.automation, source->audio.getNumSamples() / source->rate);
    automationWindow->setVisible(true);
    automationWindow->toFront(true);
    report(ru("Автоматизация работает в прослушивании файла и при экспорте."));
}

void Workspace::updateAdvancedPanels()
{
    if (dynamicsWindow)
        static_cast<DynamicsPanel*>(dynamicsWindow->getContentComponent())->set(processing.dynamic, processing.mix);
    if (parallelWindow)
        static_cast<EffectsPanel*>(parallelWindow->getContentComponent())->set(processing.parallelEffects);
    if (automationWindow)
        static_cast<AutomationPanel*>(automationWindow->getContentComponent())->set(processing.automation,
            source ? source->audio.getNumSamples() / source->rate : 0.0);
}

void Workspace::openTexture()
{
    if (busy || juce::Component::getCurrentlyModalComponent() != nullptr || !freezeCapture()) return;
    if (!textureWindow)
    {
        textureWindow = std::make_unique<PanelWindow>(ru("Гранулы и спектральная заморозка"));
        textureWindow->setLookAndFeel(&theme);
        auto panel = std::make_unique<TexturePanel>();
        panel->onApply = [this](bool freeze, GrainOptions options, float seconds)
        {
            textureWindow->closeButtonPressed();
            if (busy || !source) return;
            const auto [first, end] = selectionFrames();
            renderEdit(SourceEdit::texture, ru("Создание звука…"), freeze ? ru("Заморозка готова") : ru("Гранулярная обработка готова"),
                [freeze, options, seconds, first, end](const Clip& clip)
                {
                    return freeze ? renderSpectralFreeze(clip, first + (end - first) / 2, seconds)
                                  : renderGrains(clip, first, end, options);
                });
        };
        textureWindow->setContentOwned(panel.release(), true);
    }
    static_cast<TexturePanel*>(textureWindow->getContentComponent())->setSelection(plots.hasSelection());
    textureWindow->centreAroundComponent(this, textureWindow->getWidth(), textureWindow->getHeight());
    textureWindow->setVisible(true);
    textureWindow->enterModalState(true);
}

void Workspace::applyBrush()
{
    if (busy || !source || plots.brushMarks().empty()) return;
    renderEdit(SourceEdit::brush, ru("Спектральная кисть…"), ru("Кисть применена"),
        [marks = plots.brushMarks()](const Clip& clip) { return applySpectralBrush(clip, marks); });
}

void Workspace::renderEdit(SourceEdit edit, juce::String activity, juce::String ready, std::function<ClipPtr(const Clip&)> modify)
{
    if (busy || !source) return;
    engine.stopPreview();
    replayAfterEdit = false;
    ++previewRequest;
    runJob([this, original = source, modify = std::move(modify), edit, ready, settings = processing,
            request = ++sourceRequest, version = timelineVersion]() -> Task
    {
        auto updated = modify(*original);
        auto timeline = updated ? buildTimeline(*updated, settings) : Timeline{};
        return [this, original, updated = std::move(updated), timeline = std::move(timeline), edit, ready, request, version]() mutable
        {
            if (request != sourceRequest) return;
            if (!updated)
            {
                showWork(Notice::error, ru("Не удалось обработать участок. Проверь длину выделения."));
                return;
            }
            beforeAdvanced = edit == SourceEdit::undo ? ClipPtr{} : original;
            beforeNoise.reset();
            const auto fixedLength = updated->audio.getNumSamples() == original->audio.getNumSamples() && edit != SourceEdit::texture;
            source = std::move(updated);
            sourceLabel.setText(source->name, juce::dontSendNotification);
            plots.setWaveformSource(source, fixedLength);
            if (!fixedLength) plots.clearSelection();
            plots.clearBrush();
            plots.setTimeline(std::move(timeline));
            viewDeadline = version != timelineVersion ? juce::Time::currentTimeMillis() : 0;
            ++timelineVersion;
            updateAdvancedPanels();
            showWork(Notice::ready, ready);
        };
    }, JobKind::edit, activity);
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
    updateAdvancedPanels();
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
                        safe->updateAdvancedPanels();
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
                    beforeNoise.reset();
                    beforeAdvanced.reset();
                    updateAdvancedPanels();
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

void Workspace::noiseDialog()
{
    if (busy || juce::Component::getCurrentlyModalComponent() != nullptr || !freezeCapture())
        return;

    if (!noiseWindow)
    {
        noiseWindow = std::make_unique<PanelWindow>(ru("Убрать шум — Sound"));
        noiseWindow->setLookAndFeel(&theme);
        auto panel = std::make_unique<NoisePanel>();
        panel->onApply = [this](float strength, bool useProfile)
        {
            noiseWindow->closeButtonPressed();
            NoiseReduction options{strength, {}};
            if (useProfile && source)
            {
                const auto [low, high] = plots.range();
                const auto frames = source->audio.getNumSamples();
                options.noiseFrames = {static_cast<int>(low * frames), static_cast<int>(std::ceil(high * frames))};
            }
            cleanSource(options);
        };
        panel->onRestore = [this]
        {
            noiseWindow->closeButtonPressed();
            restoreNoiseOriginal();
        };
        noiseWindow->setContentOwned(panel.release(), true);
    }
    const auto [first, end] = plots.range();
    const auto profileSeconds = (end - first) * source->audio.getNumSamples() / source->rate;
    static_cast<NoisePanel*>(noiseWindow->getContentComponent())->configure(plots.hasSelection() && profileSeconds >= 0.2,
                                                                            beforeNoise != nullptr);
    noiseWindow->centreAroundComponent(this, noiseWindow->getWidth(), noiseWindow->getHeight());
    noiseWindow->setVisible(true);
    noiseWindow->enterModalState(true);
}

void Workspace::cleanSource(NoiseReduction options)
{
    if (busy || !source) return;
    engine.stopPreview();
    replayAfterEdit = false;
    ++previewRequest;
    runJob([this, original = source, options, settings = processing, request = ++sourceRequest, version = timelineVersion]() -> Task
    {
        auto reduced = reduceNoise(*original, options);
        auto timeline = reduced ? buildTimeline(*reduced, settings) : Timeline{};
        return [this, original, reduced = std::move(reduced), timeline = std::move(timeline), request, version]() mutable
        {
            if (request != sourceRequest) return;
            if (!reduced)
            {
                showWork(Notice::error, ru("Не удалось убрать шум"));
                return;
            }
            if (!beforeNoise) beforeNoise = original;
            beforeAdvanced.reset();
            source = std::move(reduced);
            const auto title = source->name + ru(" · шум подавлен");
            sourceLabel.setText(title, juce::dontSendNotification);
            plots.setWaveformSource(source, true);
            plots.setTimeline(std::move(timeline));
            viewDeadline = version != timelineVersion ? juce::Time::currentTimeMillis() : 0;
            ++timelineVersion;
            showWork(Notice::ready, ru("Шумоподавление готово · ") + source->name);
            report(ru("Пробел — прослушать. «Убрать шум» → «Вернуть до обработки» — отмена."));
        };
    }, JobKind::noise, ru("Шумоподавление…"));
}

void Workspace::restoreNoiseOriginal()
{
    if (busy || !beforeNoise) return;
    engine.stopPreview();
    replayAfterEdit = false;
    ++previewRequest;
    runJob([this, original = beforeNoise, settings = processing, request = ++sourceRequest, version = timelineVersion]() -> Task
    {
        auto timeline = buildTimeline(*original, settings);
        return [this, original, timeline = std::move(timeline), request, version]() mutable
        {
            if (request != sourceRequest) return;
            source = original;
            beforeNoise.reset();
            sourceLabel.setText(source->name, juce::dontSendNotification);
            plots.setWaveformSource(source, true);
            plots.setTimeline(std::move(timeline));
            viewDeadline = version != timelineVersion ? juce::Time::currentTimeMillis() : 0;
            ++timelineVersion;
            showWork(Notice::ready, ru("Исходник восстановлен · ") + source->name);
        };
    }, JobKind::noise, ru("Восстановление исходника…"));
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
    if (engine.recordingState() != AudioEngine::RecordState::idle)
    {
        engine.stopRecording();
        updateRecordingStatus();
        updateControls();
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
                   {
                       recordingName = selected.getFileName();
                       report(ru("Запись обработанного входа в ") + recordingName);
                   }
                   else
                   {
                       recordingNotice = ru("Не удалось начать запись");
                       lastRecordTone = Notice::error;
                       report(recordingNotice);
                   }
                   updateRecordingStatus();
                   updateControls();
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
    advanced.setButtonText(tool == Plots::Tool::brush ? ru("Кисть · действия") : ru("Глубокая обработка"));
    if (tool == Plots::Tool::brush)
        report(ru("Рисуй по спектрограмме. Enter — применить, правый щелчок — убрать мазок, колесо — размер."));
    if (tool == Plots::Tool::draw)
        report(ru("Кривая ЭК рисует широкую окраску звука. Выше 0 дБ — усиление, ниже — приглушение."));
    if (tool == Plots::Tool::point)
        report(ru("Точки ЭК меняют отдельные частоты. Правый щелчок — точные параметры."));
    if (tool == Plots::Tool::band)
        report(ru("Зоны ЭК обрабатывают целые диапазоны. Удерживай Ctrl или Shift для нескольких зон."));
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
                       showWork(Notice::error, ru("Файл не загружен"));
                       report(ru("Не удалось открыть файл. Выберите WAV, AIFF, FLAC или Ogg Vorbis (моно или стерео)."));
                       return;
                   }
                   source = std::move(clip);
                   beforeNoise.reset();
                   beforeAdvanced.reset();
                   updateAdvancedPanels();
                   plots.setWaveformSource(source);
                   frozen = false;
                   sourceLabel.setText(source->name, juce::dontSendNotification);
                   plots.clearSelection();
                   plots.setTimeline(std::move(timeline));
                   showWork(Notice::ready, ru("Загружен · ") + source->name + ru(" · ")
                            + juce::String(source->audio.getNumSamples() / source->rate, 1) + ru(" с"));
                   report(ru("Файл загружен. Выделите участок, чтобы создать семпл."));
               };
           }, JobKind::importing, ru("Загрузка файла… · ") + file.getFileName());
       });
}

void Workspace::goLive()
{
    ++timelineVersion;
    ++sourceRequest;
    ++previewRequest;
    engine.stopPreview();
    source.reset();
    beforeNoise.reset();
    beforeAdvanced.reset();
    updateAdvancedPanels();
    showWork(Notice::idle, ru("Живой вход · выбери файл или запиши звук"));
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
    updateAdvancedPanels();
    viewDeadline = juce::Time::currentTimeMillis() + 220;
    frozen = true;
    plots.setTimeline(std::move(capture.timeline));
    sourceLabel.setText(ru("Снимок входа"), juce::dontSendNotification);
    showWork(Notice::ready, ru("Снимок готов · редактирование"));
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
                showWork(Notice::ready, ru("Семпл готов · ") + file.getFileNameWithoutExtension());
                report(ru("Добавлено в библиотеку  /  ") + file.getFileNameWithoutExtension());
            }
            else
            {
                const auto message = hasResult ? ru("Не удалось сохранить семпл") : ru("После обрезки тишины выделение пустое");
                showWork(Notice::error, message);
                report(message);
            }
        };
    }, JobKind::sample, ru("Создаётся семпл…"));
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

void Workspace::runJob(Job job, JobKind kind, juce::String activity)
{
    busy = true;
    jobKind = kind;
    if (kind != JobKind::background)
        showWork(Notice::working, activity);
    updateControls();
    juce::Component::SafePointer<Workspace> safe(this);
    jobs.addJob(std::function<void()>([safe, job = std::move(job), kind]
    {
        Task complete;
        try
        {
            complete = job();
        }
        catch (const std::exception&)
        {
            complete = [safe, kind]
            {
                if (safe == nullptr) return;
                const auto message = ru("Не удалось обработать аудио");
                if (kind != JobKind::background) safe->showWork(Notice::error, message);
                safe->report(message);
            };
        }
        juce::MessageManager::callAsync([safe, complete = std::move(complete)]
        {
            if (safe != nullptr)
            {
                safe->busy = false;
                safe->jobKind = JobKind::background;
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
