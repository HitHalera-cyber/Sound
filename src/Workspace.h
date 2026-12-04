#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "AudioEngine.h"
#include "Russian.h"
#include "EffectsPanel.h"
#include "AdvancedPanels.h"
#include "LiveSpectrum.h"
#include "NoiseReduction.h"
#include <bitset>
#include <functional>

namespace sound
{
class Plots final : public juce::Component, public juce::SettableTooltipClient
{
public:
    enum class Tool { region, band, draw, point, brush };

    void setTimeline(Timeline);
    void setProcessing(const Processing&, std::bitset<maxZones> selected);
    void setWaveformSource(ClipPtr clip, bool preserveZoom = false);
    void toggleZoom();
    void setTool(Tool mode);
    void setLogarithmic(bool useLog);
    void clearSelection();
    void setPlayhead(double unit);
    std::pair<double, double> range() const;
    bool hasSelection() const;
    bool brushing() const { return tool == Tool::brush; }
    const std::vector<BrushStamp>& brushMarks() const { return stamps; }
    void clearBrush();

    std::function<bool()> beginRegion;
    std::function<void(double, double, bool)> addZone;
    std::function<void(int, bool)> selectZone;
    std::function<int(int, EqPoint)> editPoint;
    std::function<void(int)> removePoint, editPointDetails;
    std::function<void(int, int, float)> drawCurve;

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;

private:
    enum class Gesture { none, time, horizontalBand, verticalBand, curve, point, brush };

    void updateImage();
    void updateResponse();
    double frequency(double unit) const;
    float position(double hz) const;
    double unitX(juce::Point<float>, juce::Rectangle<int>) const;
    double unitY(juce::Point<float>) const;
    double viewUnit(double time) const;
    int pointAt(juce::Point<float>) const;
    juce::Point<float> pointPosition(EqPoint) const;
    float gainAt(juce::Point<float>) const;
    void updateGesture(juce::Point<float>);
    void paintBrush(juce::Graphics&) const;
    void stampBrush(juce::Point<float>);
    void paintFrequencyGrid(juce::Graphics&) const;
    void paintSelections(juce::Graphics&) const;

    Timeline timeline;
    Processing processing;
    FilterDesign design;
    ClipPtr waveformSource;
    std::bitset<maxZones> selectedZones;
    int previousPoint{-1}, draggedPoint{-1};
    float previousGain{};
    float brushSize{19.0f};
    juce::Point<float> lastStamp;
    std::optional<juce::Point<float>> brushCursor;
    std::vector<BrushStamp> stamps;
    std::vector<std::size_t> strokes;
    Tool tool{Tool::region};
    Gesture gesture{Gesture::none};
    bool logarithmic{true};
    double timeStart{}, timeEnd{}, viewStart{}, viewEnd{1.0}, bandStart{}, bandEnd{}, playhead{-1};
    juce::Rectangle<int> spectrumPanel, spectrogramPanel, wavePanel;
    juce::Rectangle<int> spectrumArea, spectrogramArea, waveArea;
    juce::Image spectrogramImage;
    juce::Path response;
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
    enum class Notice { idle, working, ready, error, recording };
    enum class JobKind { background, importing, sample, noise, edit };
    enum class SourceEdit { brush, texture, undo };

    void initialiseAudio(bool permitted);
    void configureWidgets();
    void timerCallback() override;
    void updateAudioStatus();
    void updateRecordingStatus();
    void setNotice(juce::Label&, Notice& state, Notice next, const juce::String& text);
    void showWork(Notice, const juce::String&);
    void updateControls();
    void updateBufferOptions();
    void openDeviceSettings();
    void openGuide();
    void openEffects();
    void advancedMenu();
    void openDynamics();
    void openParallelEffects();
    void openAutomation();
    void openTexture();
    void applyBrush();
    void updateAdvancedPanels();
    void renderEdit(SourceEdit, juce::String activity, juce::String ready, std::function<ClipPtr(const Clip&)>);
    void pointDialog(int index);
    void pitchDialog();
    void noiseDialog();
    void cleanSource(NoiseReduction options);
    void restoreNoiseOriginal();
    void presetMenu();
    void switchSlot(int slot);
    void exportBatch();
    std::pair<int, int> selectionFrames() const;
    void applyBuffer(int size);
    void toggleMonitor();
    void toggleRecord();
    void syncProcessing();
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
    void chooseFile(bool save, juce::String title, juce::File start, juce::String wildcard,
                    FileAction, juce::String extension = "wav", bool directory = false);
    void runJob(Job, JobKind = JobKind::background, juce::String activity = {});
    void refreshLibrary(const juce::File& select = {});
    void report(juce::String message);

    int getNumRows() override;
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override;
    void listBoxItemDoubleClicked(int, const juce::MouseEvent&) override;
    void selectedRowsChanged(int) override;

    juce::LookAndFeel_V4 theme;
    AudioEngine engine;
    Plots plots;
    LiveSpectrum liveSpectrum;
    Processing processing, otherSlot;
    std::bitset<maxZones> selectedZones;
    int activeSlot{}, currentRate{}, pendingBuffer{};
    unsigned seenDeviceVersion{};
    bool monitoring{}, frozen{}, busy{}, replayAfterEdit{}, processingDirty{true}, libraryPreview{};
    double playStart{}, playEnd{1.0};
    unsigned previewRequest{};
    juce::int64 viewDeadline{};
    std::int64_t lastLiveFrame{-1}, lastInputFrame{-1};
    unsigned timelineVersion{}, sourceRequest{};
    juce::Rectangle<int> sidebar, workBadge, recordBadge;
    ClipPtr source, beforeNoise, beforeAdvanced;
    JobKind jobKind{JobKind::background};
    Notice workTone{Notice::idle}, recordTone{Notice::idle};
    juce::String recordingName, recordingNotice;
    Notice lastRecordTone{Notice::idle};
    juce::ThreadPool jobs{1};
    juce::File libraryPath;
    juce::Array<juce::File> libraryFiles;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::DialogWindow> settingsWindow, guideWindow, effectsWindow, pitchWindow, noiseWindow;
    std::unique_ptr<juce::DialogWindow> dynamicsWindow, parallelWindow, automationWindow, textureWindow;
    std::unique_ptr<juce::AlertWindow> pointEditor;
    juce::TooltipWindow tooltips{this, 600};

    juce::TextButton live{ru("К входу")}, open{ru("Открыть")}, device{ru("Вход / выход")}, guide{ru("Справка")};
    juce::TextButton monitor{ru("Слышать себя")}, record{ru("Запись")}, audition{ru("Слушать")}, exportSource{ru("Экспорт")};
    juce::TextButton regions{ru("Выбор времени")}, bands{ru("Зона частот")}, draw{ru("Кривая ЭК")};
    juce::TextButton removeZone{ru("Удалить зону")}, clearCurve{ru("Сброс кривой")}, create{ru("Создать семпл")};
    juce::TextButton playSample{ru("Слушать семпл")}, exportSample{ru("Экспорт WAV")};
    juce::ToggleButton cut{ru("Вырезать полосу")}, normalize{ru("Нормализация")}, trim{ru("Убрать тишину")}, fade{ru("Фейды 5 мс")};
    juce::TextButton pointTool{ru("Точки ЭК")}, allZones{ru("Все зоны")};
    juce::TextButton effectsButton{ru("Эффекты")}, presetButton{ru("Пресеты")}, dryButton{ru("Исходный")};
    juce::TextButton slotA{"A"}, slotB{"B"}, pitchButton{ru("Тон и форманты")};
    juce::TextButton advanced{ru("Глубокая обработка")};
    juce::TextButton noiseButton{ru("Убрать шум")}, recordPause{ru("Пауза")};
    juce::TextButton zoomButton{ru("Масштаб")}, batchButton{ru("Пакетный экспорт")};
    juce::ToggleButton loop{ru("Цикл")}, snap{ru("По нулю")};
    juce::ComboBox buffer, axis, zoneList, bitDepth;
    juce::Slider gain;
    juce::Label workStatus, recordStatus;
    juce::Label sourceLabel, deviceLabel, statusLabel, eqHeading, sampleHeading, libraryHeading;
    juce::ListBox library;
};
}
