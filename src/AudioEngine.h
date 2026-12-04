#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include "Timeline.h"
#include "Ring.h"
#include <deque>
#include <mutex>
#include <optional>
#include <thread>

namespace sound
{
struct CaptureView
{
    Timeline timeline;
    ClipPtr clip;
};

class AudioEngine final : private juce::AudioIODeviceCallback
{
public:
    AudioEngine();
    ~AudioEngine() override;

    juce::String open(bool inputPermitted, const juce::XmlElement* savedSetup);
    juce::AudioDeviceManager& devices() { return deviceManager; }
    int sampleRate() const { return rate.load(); }
    int inputChannels() const { return inputs.load(); }
    int outputChannels() const { return outputs.load(); }
    void setMonitoring(bool enabled) { monitoring.store(enabled); }
    static constexpr float defaultMonitoringDb = -12.0f;
    void setMonitoringLevel(float decibels)
    {
        monitorLevel.store(juce::Decibels::decibelsToGain(decibels, -61.0f), std::memory_order_relaxed);
    }
    bool monitorIsQuiet() const { return quiet.load(); }
    bool setProcessing(const Processing& processing);
    void setLoop(bool enabled) { previewLoop.store(enabled); }
    unsigned deviceVersion() const { return version.load(); }
    bool play(std::unique_ptr<Clip> clip);
    void stopPreview() { previewStop.store(true); }
    bool isPlaying() const { return preview.load() != nullptr; }
    double previewProgress() const { return progress.load() * 0.001; }

    CaptureView freeze();
    std::optional<Timeline> liveTimeline(std::int64_t& lastFrame);
    struct InputView
    {
        std::array<std::uint8_t, frequencyBands> spectrum{};
        int rate{};
    };
    std::optional<InputView> inputSpectrum(std::int64_t& lastFrame);
    bool startRecording(const juce::File& destination, int bits);
    void stopRecording();
    void toggleRecordingPause();
    enum class RecordState { idle, capturing, paused, finalising };
    struct RecordResult { juce::String message; bool success{}; };
    RecordState recordingState() const { return recordState.load(); }
    int recordingSeconds() const;
    std::optional<RecordResult> takeRecordingResult();
    unsigned droppedFrames() const { return dropped.load(std::memory_order_relaxed); }

private:
    struct EqCommand { FilterDesign design; Effects effects; bool bypass{}; int rate{}; };
    struct Recording
    {
        std::unique_ptr<juce::TemporaryFile> file;
        std::unique_ptr<juce::AudioFormatWriter> writer;
        std::int64_t first{}, end{-1};
        int rate{};
        bool gap{};
        std::int64_t frames{};
        std::deque<std::pair<std::int64_t, bool>> pauseChanges;
        bool paused{};
    };

    void audioDeviceAboutToStart(juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext(const float* const*, int, float* const*, int, int,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void run();
    void consume(const Frame&);
    Timeline makeTimeline() const;
    void resetHistory(int newRate, std::int64_t index);
    void flushRecording(int frames);
    void finishRecording(bool success, juce::String suffix = {});

    juce::AudioDeviceManager deviceManager;

    Ring<Frame, 65536> captured;
    Ring<EqCommand, 16> commands;
    std::atomic<int> rate{}, inputs{}, outputs{}, progress{};
    std::atomic<bool> monitoring{}, quiet{true}, previewStop{}, previewLoop{};
    std::atomic<RecordState> recordState{RecordState::idle};
    std::atomic<int> recordRate{};
    std::atomic<std::int64_t> recordFrames{};
    std::atomic<unsigned> dropped{}, version{};
    std::atomic<float> monitorLevel{juce::Decibels::decibelsToGain(defaultMonitoringDb)};
    static_assert(std::atomic<float>::is_always_lock_free);
    std::atomic<std::int64_t> published{};
    std::atomic<Clip*> preview{};
    static_assert(std::atomic<Clip*>::is_always_lock_free && std::atomic<std::int64_t>::is_always_lock_free);

    // Owned by the GUI until the callback has released the preview pointer.
    std::unique_ptr<Clip> previewOwner;
    bool opened{};

    // Audio callback state
    std::int64_t frameIndex{};
    int runningRate{}, activeBank{}, transition{}, warmFrames{}, fadeFrames{}, previewFrame{};
    float monitorGain{}, previewGain{};
    std::array<FilterBank, 2> banks;
    FilterDesign currentDesign;
    EffectsProcessor effects;
    std::array<Frame, 256> block{};

    // Capture worker state, also read under captureMutex by the GUI.
    std::mutex captureMutex;
    std::vector<Frame> history;
    std::array<Column, historyColumns> columns{};
    int historyRate{}, columnHead{}, columnCount{}, hop{}, hopOffset{};
    std::int64_t expected{}, historyEnd{};
    Column currentColumn;
    Spectrum spectrum, microphoneSpectrum;
    Column microphoneColumn;
    Recording recording;
    juce::AudioBuffer<float> recordBlock{channelCount, 2048};
    int recordUsed{};
    std::optional<RecordResult> recordingResult;
    std::atomic<bool> workerShouldStop{};
    std::thread worker;
};
}
