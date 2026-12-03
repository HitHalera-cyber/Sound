#include "Workspace.h"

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
    return hz < 1000.0 ? juce::String(juce::roundToInt(hz)) + " Hz"
                        : juce::String(hz / 1000.0, std::fmod(hz, 1000.0) < 0.1 ? 0 : 1) + " kHz";
}

juce::File dataDirectory()
{
    const auto overridePath = juce::SystemStats::getEnvironmentVariable("SOUND_DATA_DIR", {});
    return (juce::File::isAbsolutePath(overridePath) ? juce::File(overridePath)
        : juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)).getChildFile("Sound");
}

class SettingsWindow final : public juce::DialogWindow
{
public:
    SettingsWindow() : DialogWindow("Audio settings", background, true, true) {}

    void closeButtonPressed() override
    {
        exitModalState(0);
        setVisible(false);
    }
};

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
        report(error + "  /  Open Audio settings to choose a device");
    else if (!permitted)
        report("Microphone access is disabled in system settings");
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
        &live, &open, &device, &monitor, &record, &audition, &exportSource,
        &regions, &bands, &draw, &removeZone, &clearCurve, &create, &playSample, &exportSample,
        &cut, &normalize, &trim, &fade, &buffer, &axis, &zoneList, &bitDepth, &gain,
        &sourceLabel, &deviceLabel, &statusLabel, &eqHeading, &sampleHeading, &libraryHeading, &library, &plots})
        addAndMakeVisible(component);

    deviceLabel.setFont(font(11.0f));
    deviceLabel.setColour(juce::Label::textColourId, ink);
    deviceLabel.setJustificationType(juce::Justification::centredRight);
    deviceLabel.setTooltip("~ms: total input and output latency reported by the driver. "
                           "2 periods: buffer duration only, when driver latency is unavailable.");
    statusLabel.setFont(font(11.5f));
    statusLabel.setColour(juce::Label::textColourId, muted);
    sourceLabel.setFont(font(13.0f, true));
    sourceLabel.setText("Live input", juce::dontSendNotification);
    eqHeading.setText("Frequency editing", juce::dontSendNotification);
    sampleHeading.setText("Sample capture", juce::dontSendNotification);
    libraryHeading.setText("Sample library", juce::dontSendNotification);
    for (auto* label : {&eqHeading, &sampleHeading, &libraryHeading})
        label->setFont(font(14.5f, true));

    gain.setSliderStyle(juce::Slider::LinearHorizontal);
    gain.setTextBoxStyle(juce::Slider::TextBoxRight, false, 66, 24);
    gain.setRange(-60, 12, 0.1);
    gain.setTextValueSuffix(" dB");
    gain.setDoubleClickReturnValue(true, 0.0);
    zoneList.setTextWhenNothingSelected("Select a zone");
    zoneList.onChange = [this] { activeZone = zoneList.getSelectedId() - 1; updateZone(); };

    axis.addItem("Log scale", 1);
    axis.addItem("Linear scale", 2);
    axis.setSelectedId(1, juce::dontSendNotification);
    axis.onChange = [this] { plots.setLogarithmic(axis.getSelectedId() == 1); };
    buffer.setTextWhenNothingSelected("Buffer");
    buffer.onChange = [this]
    {
        pendingBuffer = buffer.getSelectedId();
        if (pendingBuffer != 0)
        {
            engine.setMonitoring(false);
            engine.stopPreview();
        }
    };
    bitDepth.addItem("16-bit PCM", 16);
    bitDepth.addItem("24-bit PCM", 24);
    bitDepth.addItem("32-bit float", 32);
    bitDepth.setSelectedId(24, juce::dontSendNotification);
    fade.setToggleState(true, juce::dontSendNotification);
    library.setModel(this);
    library.setRowHeight(29);
    library.setOutlineThickness(1);

    live.onClick = [this] { goLive(); };
    open.onClick = [this] { openFile(); };
    device.onClick = [this] { openDeviceSettings(); };
    monitor.onClick = [this] { toggleMonitor(); };
    record.onClick = [this] { toggleRecord(); };
    exportSource.onClick = [this] { exportAudio(false); };
    audition.onClick = [this] { previewSource(); };

    regions.onClick = [this] { chooseTool(Plots::Tool::region); };
    bands.onClick = [this] { chooseTool(Plots::Tool::band); };
    draw.onClick = [this] { chooseTool(Plots::Tool::draw); };
    gain.onValueChange = [this]
    {
        if (activeZone >= 0)
        {
            eq.zones[activeZone].gain = static_cast<float>(gain.getValue());
            syncEq();
        }
    };
    cut.onClick = [this]
    {
        if (activeZone >= 0)
        {
            eq.zones[activeZone].cut = cut.getToggleState();
            updateZone();
            syncEq();
        }
    };
    removeZone.onClick = [this]
    {
        if (activeZone < 0)
            return;
        for (auto i = activeZone; i + 1 < eq.count; ++i)
            eq.zones[i] = eq.zones[i + 1];
        --eq.count;
        activeZone = std::min(activeZone, eq.count - 1);
        updateZone();
        syncEq();
    };
    clearCurve.onClick = [this] { eq.curve.fill(0.0f); syncEq(); };

    create.onClick = [this] { createSample(); };
    playSample.onClick = [this] { previewLibrary(); };
    exportSample.onClick = [this] { exportAudio(true); };

    plots.beginRegion = [this] { return freezeCapture(); };
    plots.addZone = [this](double low, double high)
    {
        if (high - low < 1.0)
            return;
        if (eq.count >= maxZones)
        {
            report("All eight frequency zones are in use");
            return;
        }
        activeZone = eq.count++;
        eq.zones[activeZone] = {low, high, -6.0f, false};
        updateZone();
        syncEq();
    };
    plots.drawCurve = [this](int point, int previous, float db)
    {
        if (previous >= 0 && point != previous)
        {
            const auto priorGain = eq.curve[previous];
            for (auto i = std::min(point, previous); i <= std::max(point, previous); ++i)
                eq.curve[i] = priorGain + (db - priorGain) * (i - previous) / (point - previous);
        }
        eq.curve[point] = db;
        syncEq();
    };

    const auto tooltipKeys = std::initializer_list<std::pair<juce::TextButton*, const char*>>{
        {&monitor, "M"}, {&record, "R"}, {&audition, "Space"}, {&open, "Ctrl/Cmd+O"},
        {&exportSource, "Ctrl/Cmd+E"}, {&live, "L"}, {&device, "D"}, {&create, "S"},
        {&regions, "1"}, {&bands, "2"}, {&draw, "3"}, {&removeZone, "Delete"},
        {&playSample, "P"}, {&exportSample, "Ctrl/Cmd+Shift+E"}, {&clearCurve, "Shift+C"}};
    for (const auto& [button, key] : tooltipKeys)
        button->setTooltip(key);

    chooseTool(Plots::Tool::region);
    updateZone();
    updateAudioStatus();
    report("Select time by dragging across the waveform or spectrogram");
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
    header.removeFromLeft(135);
    placeRow(header, {{&open, 65}, {&record, 82}, {&monitor, 83}, {&audition, 70}, {&exportSource, 68}});
    device.setBounds(header.removeFromRight(112));
    header.removeFromRight(8);
    buffer.setBounds(header.removeFromRight(94));
    header.removeFromRight(8);
    deviceLabel.setBounds(header.withTrimmedLeft(402));

    auto status = root.removeFromBottom(28).reduced(17, 0);
    statusLabel.setBounds(status);
    root.reduce(17, 10);
    auto top = root.removeFromTop(34);
    placeRow(top, {{&sourceLabel, std::max(155, top.getWidth() - 610)}});
    placeRow(top.withTrimmedLeft(std::max(155, top.getWidth() - 610)),
             {{&live, 74}, {&regions, 95}, {&bands, 113}, {&draw, 79}});
    axis.setBounds(top.removeFromRight(109));
    root.removeFromTop(9);

    sidebar = root.removeFromRight(267);
    root.removeFromRight(9);
    plots.setBounds(root);

    auto side = sidebar.reduced(13);
    eqHeading.setBounds(side.removeFromTop(29));
    side.removeFromTop(4);
    zoneList.setBounds(side.removeFromTop(29));
    side.removeFromTop(5);
    gain.setBounds(side.removeFromTop(31));
    cut.setBounds(side.removeFromTop(26));
    placeRow(side.removeFromTop(29), {{&removeZone, 113}, {&clearCurve, 121}});
    side.removeFromTop(16);

    sampleHeading.setBounds(side.removeFromTop(26));
    placeRow(side.removeFromTop(26), {{&normalize, 112}, {&trim, 120}});
    fade.setBounds(side.removeFromTop(25));
    side.removeFromTop(5);
    create.setBounds(side.removeFromTop(31));
    side.removeFromTop(15);

    libraryHeading.setBounds(side.removeFromTop(27));
    auto exportRow = side.removeFromBottom(29);
    auto playRow = side.removeFromBottom(29);
    playRow.removeFromBottom(4);
    playSample.setBounds(playRow);
    bitDepth.setBounds(exportRow.removeFromLeft(112));
    exportRow.removeFromLeft(7);
    exportSample.setBounds(exportRow);
    side.removeFromBottom(6);
    library.setBounds(side);
}

bool Workspace::keyPressed(const juce::KeyPress& key)
{
    const auto modifiers = key.getModifiers();
    const auto typed = juce::CharacterFunctions::toLowerCase(key.getTextCharacter());
    if (modifiers.isCommandDown())
    {
        const auto code = juce::CharacterFunctions::toLowerCase(static_cast<juce::juce_wchar>(key.getKeyCode()));
        if (typed == 'o' || code == 'o') { openFile(); return true; }
        if (typed == 'e' || code == 'e') { exportAudio(modifiers.isShiftDown()); return true; }
        return false;
    }

    if (key == juce::KeyPress::spaceKey) { previewSource(); return true; }
    if (key == juce::KeyPress::escapeKey)
    {
        engine.stopPreview();
        plots.clearSelection();
        return true;
    }
    if (key == juce::KeyPress::deleteKey && activeZone >= 0)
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
        eqDirty = true;
        updateBufferOptions();
    }
    if (auto* active = engine.devices().getCurrentAudioDevice();
        active != nullptr && pendingBuffer == 0 && active->getCurrentBufferSizeSamples() != buffer.getSelectedId())
        updateBufferOptions();
    if (eqDirty && engine.setEq(eq))
        eqDirty = false;

    if (pendingBuffer != 0 && engine.monitorIsQuiet() && !engine.isPlaying())
    {
        applyBuffer(std::exchange(pendingBuffer, 0));
        engine.setMonitoring(monitoring);
    }

    if (!source && !frozen)
        if (auto timeline = engine.liveTimeline(lastLiveFrame))
            plots.setTimeline(std::move(*timeline));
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
        deviceLabel.setText("No audio device", juce::dontSendNotification);
        return;
    }

    const auto incoming = active->getInputLatencyInSamples();
    const auto outgoing = active->getOutputLatencyInSamples();
    const auto bothKnown = engine.inputChannels() > 0 && incoming > 0 && outgoing > 0;
    const auto ms = 1000.0 * (incoming + outgoing) / currentRate;
    auto label = active->getTypeName() + "  /  " + juce::String(currentRate / 1000.0, currentRate % 1000 == 0 ? 0 : 1) + " kHz";
    const auto periodsMs = 2000.0 * active->getCurrentBufferSizeSamples() / currentRate;
    label += bothKnown ? "  /  ~" + juce::String(ms, 1) + " ms"
                       : "  /  2 periods " + juce::String(periodsMs, 1) + " ms";
    if (const auto xruns = active->getXRunCount(); xruns >= 0)
        label += "  /  " + juce::String(xruns) + " xruns";
    if (engine.droppedFrames() > 0)
        label += "  /  " + juce::String(engine.droppedFrames()) + " lost";
    deviceLabel.setText(label, juce::dontSendNotification);
}

void Workspace::updateControls()
{
    const auto recording = engine.isRecording();
    const auto playing = engine.isPlaying();
    monitor.setToggleState(monitoring, juce::dontSendNotification);
    monitor.setEnabled(engine.inputChannels() > 0 && engine.outputChannels() > 0);
    record.setButtonText(recording ? "Stop rec" : "Record");
    record.setColour(juce::TextButton::textColourOffId, recording ? red : ink);
    record.setEnabled(recording || engine.inputChannels() > 0);
    audition.setButtonText(playing && !libraryPreview ? "Stop" : "Play");
    playSample.setButtonText(playing && libraryPreview ? "Stop sample" : "Play sample");

    const auto material = source != nullptr || engine.inputChannels() > 0 || frozen;
    const auto hasSelection = library.getSelectedRow() >= 0;
    audition.setEnabled(playing || (!busy && material && engine.outputChannels() > 0));
    create.setEnabled(!busy && material);
    exportSource.setEnabled(!busy && material);
    playSample.setEnabled(playing || (!busy && hasSelection && engine.outputChannels() > 0));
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
                buffer.addItem(juce::String(size) + " smp", size);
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
            report("Audio buffer  " + juce::String(actual) + " samples");
        }
    }
    eqDirty = !engine.setEq(eq);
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
        auto settings = std::make_unique<juce::AudioDeviceSelectorComponent>(
            engine.devices(), 0, channelCount, 0, channelCount, true, true, true, false);
        settings->setSize(495, 415);
        settingsWindow = std::make_unique<SettingsWindow>();
        settingsWindow->setLookAndFeel(&theme);
        settingsWindow->setUsingNativeTitleBar(true);
        settingsWindow->setResizable(true, true);
        settingsWindow->setContentOwned(settings.release(), true);
    }
    settingsWindow->centreAroundComponent(this, settingsWindow->getWidth(), settingsWindow->getHeight());
    settingsWindow->setVisible(true);
    settingsWindow->enterModalState(true);
}

void Workspace::toggleMonitor()
{
    if (engine.inputChannels() == 0 || engine.outputChannels() == 0)
        return;
    monitoring = !monitoring;
    if (pendingBuffer == 0)
        engine.setMonitoring(monitoring);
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
    const auto filename = "Recording " + juce::Time::getCurrentTime().formatted("%Y-%m-%d %H%M%S") + ".wav";
    chooseFile(true, "Record processed input to WAV",
               juce::File::getSpecialLocation(juce::File::userMusicDirectory).getChildFile(filename), "*.wav",
               [this](const juce::File& selected)
               {
                   if (engine.startRecording(selected, bitDepth.getSelectedId()))
                       report("Recording processed input to " + selected.getFileName());
                   else
                       report("Could not start recording");
               });
}

void Workspace::syncEq()
{
    plots.setEq(eq, activeZone);
    eqDirty = true;
    if (source && !source->processed)
    {
        ++timelineVersion;
        viewDeadline = juce::Time::currentTimeMillis() + 220;
    }
}

void Workspace::updateZone()
{
    zoneList.clear(juce::dontSendNotification);
    for (int i = 0; i < eq.count; ++i)
        zoneList.addItem(frequencyText(eq.zones[i].low) + "  -  " + frequencyText(eq.zones[i].high), i + 1);
    zoneList.setSelectedId(activeZone + 1, juce::dontSendNotification);
    const auto selected = activeZone >= 0;
    const auto isCut = selected && eq.zones[activeZone].cut;
    gain.setEnabled(selected && !isCut);
    gain.setValue(selected ? eq.zones[activeZone].gain : 0.0, juce::dontSendNotification);
    if (selected) cut.setEnabled(true);
    cut.setToggleState(isCut, juce::dontSendNotification);
    cut.setEnabled(selected);
    removeZone.setEnabled(selected);
    plots.setEq(eq, activeZone);
}

void Workspace::chooseTool(Plots::Tool tool)
{
    regions.setToggleState(tool == Plots::Tool::region, juce::dontSendNotification);
    bands.setToggleState(tool == Plots::Tool::band, juce::dontSendNotification);
    draw.setToggleState(tool == Plots::Tool::draw, juce::dontSendNotification);
    plots.setTool(tool);
}

void Workspace::refreshTimeline()
{
    viewDeadline = 0;
    if (!source || source->processed)
        return;
    runJob([this, clip = source, settings = eq, version = timelineVersion]() -> Task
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
    chooseFile(false, "Open mono or stereo audio", {}, "*.wav;*.aif;*.aiff;*.flac;*.ogg",
       [this](const juce::File& file)
       {
           engine.stopPreview();
           report("Opening " + file.getFileName());
           runJob([this, file, settings = eq, version = ++timelineVersion]() -> Task
           {
               auto clip = readClip(file);
               auto timeline = clip ? buildTimeline(*clip, settings) : Timeline{};
               return [this, clip = std::move(clip), timeline = std::move(timeline), version]() mutable
               {
                   if (version != timelineVersion)
                       return;
                   if (!clip)
                   {
                       report("Could not open file  /  Use a supported mono or stereo format");
                       return;
                   }
                   source = std::move(clip);
                   frozen = false;
                   sourceLabel.setText(source->name, juce::dontSendNotification);
                   plots.clearSelection();
                   plots.setTimeline(std::move(timeline));
                   report("File ready  /  Drag a time range to make a sample");
               };
           });
       });
}

void Workspace::goLive()
{
    ++timelineVersion;
    ++previewRequest;
    engine.stopPreview();
    source.reset();
    frozen = false;
    plots.clearSelection();
    sourceLabel.setText("Live input", juce::dontSendNotification);
    lastLiveFrame = -1;
    if (auto timeline = engine.liveTimeline(lastLiveFrame))
        plots.setTimeline(std::move(*timeline));
    report("Live input  /  Rolling 12-second capture");
}

bool Workspace::freezeCapture()
{
    if (source)
        return true;
    auto capture = engine.freeze();
    if (!capture.clip)
    {
        report("Waiting for audio input");
        return false;
    }
    ++timelineVersion;
    source = std::move(capture.clip);
    frozen = true;
    plots.setTimeline(std::move(capture.timeline));
    sourceLabel.setText("Capture snapshot", juce::dontSendNotification);
    report("Capture snapshot  /  S creates a sample");
    return true;
}

void Workspace::createSample()
{
    if (busy || !freezeCapture())
        return;
    const auto [left, right] = plots.range();
    const auto frames = source->audio.getNumSamples();
    const auto first = static_cast<int>(std::floor(left * frames));
    const auto end = static_cast<int>(std::ceil(right * frames));
    const SampleOptions options{trim.getToggleState(), normalize.getToggleState(), fade.getToggleState()};
    report("Creating sample");
    runJob([this, clip = source, first, end, settings = eq, options, folder = libraryPath]() -> Task
    {
        auto result = makeSample(*clip, first, end, settings, options);
        const auto file = folder.getNonexistentChildFile(juce::File::createLegalFileName(clip->name) + " - Sample", ".wav");
        const auto saved = result && folder.createDirectory().wasOk() && saveClip(*result, file, 32);
        return [this, hasResult = result != nullptr, file, saved]
        {
            if (saved)
            {
                refreshLibrary(file);
                report("Added to library  /  " + file.getFileNameWithoutExtension());
            }
            else
                report(hasResult ? "Could not save sample" : "The selected region is empty after trimming");
        };
    });
}

void Workspace::previewSource()
{
    if (engine.isPlaying())
    {
        engine.stopPreview();
        return;
    }
    if (busy || engine.outputChannels() == 0 || !freezeCapture())
        return;
    const auto [left, right] = plots.range();
    const auto frames = source->audio.getNumSamples();
    const auto first = static_cast<int>(std::floor(left * frames));
    const auto end = static_cast<int>(std::ceil(right * frames));
    runJob([this, clip = source, first, end, left, right, settings = eq,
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
                report("Could not play region  /  Check the output device");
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
                report("Could not play sample  /  Check the output device");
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

    const auto stem = fromLibrary ? file.getFileNameWithoutExtension() : source->name + " - Processed";
    auto folder = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
    if (!folder.isDirectory())
        folder = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory);
    const auto [left, right] = plots.range();
    chooseFile(true, "Export WAV", folder.getChildFile(juce::File::createLegalFileName(stem) + ".wav"), "*.wav",
       [this, file, clip = fromLibrary ? ClipPtr{} : source, left, right, settings = eq](const juce::File& target)
       {
           report("Exporting " + target.getFileName());
           runJob([this, file, clip, target, left, right, settings, bits = bitDepth.getSelectedId()]() -> Task
           {
               auto result = clip ? makeSample(*clip,
                      static_cast<int>(std::floor(left * clip->audio.getNumSamples())),
                      static_cast<int>(std::ceil(right * clip->audio.getNumSamples())), settings, {}) : readClip(file);
               const auto ok = result && saveClip(*result, target, bits);
               return [this, ok, target]
               {
                   report(ok ? "Exported  " + target.getFileName() : "Could not export WAV");
               };
           });
       });
}

void Workspace::chooseFile(bool save, juce::String title, juce::File start, juce::String wildcard, FileAction action)
{
    if (chooser != nullptr)
        return;
    chooser = std::make_unique<juce::FileChooser>(title, start, wildcard, true, false, this);
    const auto mode = juce::FileBrowserComponent::canSelectFiles
                   | (save ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                           : juce::FileBrowserComponent::openMode);
    juce::Component::SafePointer<Workspace> safe(this);
    chooser->launchAsync(mode, [safe, action = std::move(action), save](const juce::FileChooser& picker)
    {
        const auto result = picker.getResult();
        juce::MessageManager::callAsync([safe, result, action, save]
        {
            if (safe == nullptr)
                return;
            safe->chooser.reset();
            if (result != juce::File{})
            {
                const auto target = save ? result.withFileExtension("wav") : result;
                if (save && target != result && target.exists())
                {
                    safe->report("That WAV already exists  /  Select it explicitly to overwrite");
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
            complete = [safe] { if (safe != nullptr) safe->report("Audio operation failed"); };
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
