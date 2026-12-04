#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "AudioEngine.h"
#include "Russian.h"
#include <functional>

namespace sound
{
class Plots final : public juce::Component
{
public:
    enum class Tool { region, band, draw };

    void setTimeline(Timeline);
    void setEq(const Eq&, int selected);
    void setTool(Tool mode);
    void setLogarithmic(bool useLog);
    void clearSelection();
    void setPlayhead(double unit);
    std::pair<double, double> range() const;

    std::function<bool()> beginRegion;
    std::function<void(double, double)> addZone;
    std::function<void(int, int, float)> drawCurve;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    enum class Gesture { none, time, horizontalBand, verticalBand, curve };

    void updateImage();
    double frequency(double unit) const;
    float position(double hz) const;
    double unitX(juce::Point<float>, juce::Rectangle<int>) const;
    double unitY(juce::Point<float>) const;
    void updateGesture(juce::Point<float>);
    void paintFrequencyGrid(juce::Graphics&) const;
    void paintSelections(juce::Graphics&) const;

    Timeline timeline;
    Eq eq;
    FilterDesign design;
    int selectedZone{-1}, previousPoint{-1};
    float previousGain{};
    Tool tool{Tool::region};
    Gesture gesture{Gesture::none};
    bool logarithmic{true};
    double timeStart{}, timeEnd{}, bandStart{}, bandEnd{}, playhead{-1};
    juce::Rectangle<int> spectrumPanel, spectrogramPanel, wavePanel;
    juce::Rectangle<int> spectrumArea, spectrogramArea, waveArea;
    juce::Image spectrogramImage;
};

class Workspace final : public juce::Component, private juce::Timer, private juce::ListBoxModel
{
public:
    Workspace();
    ~Workspace() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    using Task = std::function<void()>;
    using Job = std::function<Task()>;
    using FileAction = std::function<void(const juce::File&)>;

    void initialiseAudio(bool permitted);
    void configureWidgets();
    void timerCallback() override;
    void updateAudioStatus();
    void updateControls();
    void updateBufferOptions();
    void openDeviceSettings();
    void openGuide();
    void applyBuffer(int size);
    void toggleMonitor();
    void toggleRecord();
    void syncEq();
    void updateZone();
    void chooseTool(Plots::Tool);
    void refreshTimeline();
    void openFile();
    void goLive();
    bool freezeCapture();
    void createSample();
    void previewSource();
    void previewLibrary();
    void exportAudio(bool fromLibrary);
    void chooseFile(bool save, juce::String title, juce::File start, juce::String wildcard, FileAction);
    void runJob(Job);
    void refreshLibrary(const juce::File& select = {});
    void report(juce::String message);

    int getNumRows() override;
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override;
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override;
    void selectedRowsChanged(int) override;

    juce::LookAndFeel_V4 theme;
    AudioEngine engine;
    Plots plots;
    Eq eq;
    int activeZone{-1}, currentRate{}, pendingBuffer{};
    unsigned seenDeviceVersion{};
    bool monitoring{}, frozen{}, busy{}, eqDirty{true}, libraryPreview{};
    double playStart{}, playEnd{1.0};
    unsigned previewRequest{};
    juce::int64 viewDeadline{};
    std::int64_t lastLiveFrame{-1};
    unsigned timelineVersion{};
    juce::Rectangle<int> sidebar;
    ClipPtr source;
    juce::ThreadPool jobs{1};
    juce::File libraryPath;
    juce::Array<juce::File> libraryFiles;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::DialogWindow> settingsWindow, guideWindow;
    juce::TooltipWindow tooltips{this, 600};

    juce::TextButton live{ru("К входу")}, open{ru("Открыть")}, device{ru("Вход / выход")}, guide{ru("Справка")};
    juce::TextButton monitor{ru("Слышать себя")}, record{ru("Запись")}, audition{ru("Слушать")}, exportSource{ru("Экспорт")};
    juce::TextButton regions{ru("Выбор времени")}, bands{ru("Зона частот")}, draw{ru("Кривая ЭК")};
    juce::TextButton removeZone{ru("Удалить зону")}, clearCurve{ru("Сброс кривой")}, create{ru("Создать семпл")};
    juce::TextButton playSample{ru("Слушать семпл")}, exportSample{ru("Экспорт WAV")};
    juce::ToggleButton cut{ru("Вырезать полосу")}, normalize{ru("Нормализация")}, trim{ru("Убрать тишину")}, fade{ru("Фейды 5 мс")};
    juce::ComboBox buffer, axis, zoneList, bitDepth;
    juce::Slider gain;
    juce::Label sourceLabel, deviceLabel, statusLabel, eqHeading, sampleHeading, libraryHeading;
    juce::ListBox library;
};
}
