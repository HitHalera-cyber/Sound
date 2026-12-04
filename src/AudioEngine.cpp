#include "AudioEngine.h"
#include "Russian.h"
#include <chrono>

namespace sound
{
AudioEngine::AudioEngine() : worker([this] { run(); }) {}

AudioEngine::~AudioEngine()
{
    deviceManager.removeAudioCallback(this);
    deviceManager.closeAudioDevice();
    workerShouldStop.store(true);
    worker.join();
}

juce::String AudioEngine::open(bool inputPermitted, const juce::XmlElement* savedSetup)
{
    if (opened)
        return {};
    opened = true;
    const auto error = deviceManager.initialise(inputPermitted ? channelCount : 0, channelCount,
                                                inputPermitted ? savedSetup : nullptr, true);
    deviceManager.addAudioCallback(this);
    return error;
}

void AudioEngine::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    runningRate = static_cast<int>(std::lround(device->getCurrentSampleRate()));
    rate.store(runningRate);
    inputs.store(device->getActiveInputChannels().countNumberOfSetBits());
    outputs.store(device->getActiveOutputChannels().countNumberOfSetBits());
    monitorGain = 0.0f;
    previewGain = 0.0f;
    previewFrame = 0;
    preview.store(nullptr);
    activeBank = 0;
    transition = 0;
    warmFrames = std::max(1, runningRate / 200);
    fadeFrames = std::max(1, runningRate / 80);
    for (auto& bank : banks) bank.reset();
    currentDesign = {};
    effects.prepare(runningRate);
    version.fetch_add(1);
}

void AudioEngine::audioDeviceStopped()
{
    preview.store(nullptr);
    rate.store(0);
    inputs.store(0);
    outputs.store(0);
    quiet.store(true);
}

bool AudioEngine::setProcessing(const Processing& processing)
{
    const auto currentRate = sampleRate();
    if (currentRate > 0)
    {
        const auto design = processing.design(currentRate);
        return commands.write(1, [&](EqCommand& command, auto) { command = {design, processing.effects, processing.bypass, currentRate}; }) == 1;
    }
    return false;
}

bool AudioEngine::play(std::unique_ptr<Clip> clip)
{
    if (!clip || clip->rate != sampleRate() || outputChannels() == 0 || isPlaying())
        return false;
    progress.store(0);
    previewStop.store(false);
    previewOwner = std::move(clip);
    preview.store(previewOwner.get(), std::memory_order_release);
    return true;
}

void AudioEngine::audioDeviceIOCallbackWithContext(const float* const* in, int inCount,
                                                   float* const* out, int outCount, int size,
                                                   const juce::AudioIODeviceCallbackContext&)
{
    juce::ScopedNoDenormals noDenormals;
    if (transition == 0)
    {
        EqCommand newest;
        commands.read(16, [&](const EqCommand& command, auto)
        {
            if (command.rate == runningRate)
                newest = command;
        });
        if (newest.rate != 0)
        {
            effects.set(newest.effects, newest.bypass);
            if (newest.design != currentDesign)
            {
                currentDesign = newest.design;
                banks[1 - activeBank].reset(currentDesign);
                transition = warmFrames + fadeFrames;
            }
        }
    }

    auto* take = preview.load(std::memory_order_acquire);
    const auto audition = take != nullptr && take->rate == runningRate;
    const auto takeLength = audition ? take->audio.getNumSamples() : 0;
    const auto stop = previewStop.load(std::memory_order_relaxed);
    const auto loop = previewLoop.load(std::memory_order_relaxed) && !stop;
    const auto target = monitoring.load(std::memory_order_relaxed)
        ? monitorLevel.load(std::memory_order_relaxed) : 0.0f;
    const auto step = 1.0f / static_cast<float>(warmFrames);
    const auto* inLeft = inCount > 0 ? in[0] : nullptr;
    const auto* inRight = inCount > 1 ? in[1] : inLeft;

    for (int offset = 0; offset < size; offset += static_cast<int>(block.size()))
    {
        const auto frames = std::min(size - offset, static_cast<int>(block.size()));
        for (int frame = 0; frame < frames; ++frame)
        {
            const auto i = offset + frame;
            const auto left = inLeft != nullptr ? inLeft[i] : 0.0f;
            const auto right = inRight != nullptr ? inRight[i] : 0.0f;
            auto l = banks[activeBank].process(0, left);
            auto r = banks[activeBank].process(1, right);

            if (transition != 0)
            {
                const auto nextL = banks[1 - activeBank].process(0, left);
                const auto nextR = banks[1 - activeBank].process(1, right);
                const auto mix = std::max(0.0f, 1.0f - static_cast<float>(transition) / static_cast<float>(fadeFrames));
                l += mix * (nextL - l);
                r += mix * (nextR - r);
                if (--transition == 0)
                    activeBank = 1 - activeBank;
            }

            effects.process(left, right, l, r);
            block[static_cast<std::size_t>(frame)] = {frameIndex + frame, l, r, left, right, runningRate};
            monitorGain += std::clamp(target - monitorGain, -step, step);
            l *= monitorGain;
            r *= monitorGain;

            if (audition && previewFrame < takeLength)
            {
                const auto ramp = loop ? std::max(1, std::min(takeLength / 4, runningRate / 400)) : warmFrames;
                const auto edge = std::min(previewFrame, takeLength - 1 - previewFrame);
                const auto envelope = stop ? 0.0f : std::min(1.0f, static_cast<float>(edge) / ramp);
                previewGain += std::clamp(envelope - previewGain, -step, step);
                l += take->audio.getSample(0, previewFrame) * previewGain;
                r += take->audio.getSample(take->audio.getNumChannels() - 1, previewFrame) * previewGain;
                ++previewFrame;
                if (loop && previewFrame == takeLength)
                    previewFrame = 0;
            }

            for (int channel = 0; channel < outCount; ++channel)
                if (out[channel] != nullptr)
                    out[channel][i] = std::clamp(channel == 0 ? l : (channel == 1 ? r : 0.0f), -1.0f, 1.0f);
        }

        if (inLeft != nullptr)
        {
            const auto written = captured.write(static_cast<unsigned>(frames), [&](Frame& slot, auto i) { slot = block[i]; });
            if (written != static_cast<unsigned>(frames))
                dropped.fetch_add(static_cast<unsigned>(frames) - written, std::memory_order_relaxed);
            frameIndex += frames;
            published.store(frameIndex, std::memory_order_release);
        }
    }

    quiet.store(monitorGain == 0.0f, std::memory_order_release);
    if (take != nullptr)
    {
        progress.store(audition ? static_cast<int>(1000.0 * previewFrame / takeLength) : 0, std::memory_order_relaxed);
        if (!audition || previewFrame == takeLength || (stop && previewGain == 0.0f))
        {
            previewFrame = 0;
            previewGain = 0.0f;
            preview.store(nullptr, std::memory_order_release);
        }
    }
}

void AudioEngine::run()
{
    while (!workerShouldStop.load())
    {
        std::uint32_t count{};
        {
            const std::lock_guard lock(captureMutex);
            count = captured.read(2048, [this](const Frame& frame, auto) { consume(frame); });
            if (recording.writer)
                recordFrames.store(recording.frames, std::memory_order_relaxed);
            if (recording.writer && recording.end >= 0
                && (expected >= recording.end || (count == 0 && inputChannels() == 0)))
                finishRecording(true);
        }
        if (count == 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(6));
    }

    const std::lock_guard lock(captureMutex);
    while (captured.read(2048, [this](const Frame& frame, auto) { consume(frame); }) != 0) {}
    if (recording.writer)
        finishRecording(true);
}

void AudioEngine::resetHistory(int newRate, std::int64_t index)
{
    historyRate = newRate;
    hop = std::max(1, static_cast<int>(std::lround(columnSeconds * newRate)));
    history.resize(static_cast<std::size_t>((historyColumns + 2) * hop));
    columnHead = columnCount = hopOffset = 0;
    historyEnd = index;
    currentColumn = {};
    spectrum.reset();
    microphoneSpectrum.reset();
    microphoneColumn = {};
}

void AudioEngine::consume(const Frame& frame)
{
    if (recording.writer && frame.index >= recording.first && frame.rate != recording.rate)
        finishRecording(true, ru(" / частота дискретизации изменилась"));

    if (recording.writer && !recording.paused && frame.index > expected && expected >= recording.first)
        recording.gap = true;
    if (frame.rate != historyRate || frame.index != expected)
        resetHistory(frame.rate, frame.index);
    expected = frame.index + 1;

    history[static_cast<std::size_t>(frame.index % static_cast<std::int64_t>(history.size()))] = frame;
    currentColumn.low = std::min({currentColumn.low, frame.left, frame.right});
    currentColumn.high = std::max({currentColumn.high, frame.left, frame.right});
    spectrum.push(frame.left, frame.right);
    microphoneSpectrum.push(frame.rawLeft, frame.rawRight);
    if (++hopOffset == hop)
    {
        spectrum.render(currentColumn, historyRate);
        microphoneSpectrum.render(microphoneColumn, historyRate);
        columns[static_cast<std::size_t>(columnHead)] = currentColumn;
        columnHead = (columnHead + 1) % historyColumns;
        columnCount = std::min(columnCount + 1, historyColumns);
        hopOffset = 0;
        historyEnd = expected;
        currentColumn = {};
    }

    while (recording.writer && !recording.pauseChanges.empty() && frame.index >= recording.pauseChanges.front().first)
    {
        recording.paused = recording.pauseChanges.front().second;
        recording.pauseChanges.pop_front();
    }
    if (recording.writer && !recording.paused && frame.index >= recording.first
        && (recording.end < 0 || frame.index < recording.end))
    {
        recordBlock.setSample(0, recordUsed, frame.left);
        recordBlock.setSample(1, recordUsed++, frame.right);
        ++recording.frames;
        if (recordUsed == recordBlock.getNumSamples())
            flushRecording(recordUsed);
    }
}

Timeline AudioEngine::makeTimeline() const
{
    Timeline view;
    view.live = true;
    view.rate = historyRate > 0 ? historyRate : std::max(48000, sampleRate());
    view.seconds = columnCount * hop / view.rate;
    view.columns.reserve(static_cast<std::size_t>(columnCount));
    for (int i = 0; i < columnCount; ++i)
        view.columns.push_back(columns[static_cast<std::size_t>((historyColumns + columnHead - columnCount + i) % historyColumns)]);
    return view;
}

std::optional<Timeline> AudioEngine::liveTimeline(std::int64_t& lastFrame)
{
    const std::unique_lock lock(captureMutex, std::try_to_lock);
    if (!lock.owns_lock() || lastFrame == historyEnd)
        return std::nullopt;

    lastFrame = historyEnd;
    return makeTimeline();
}

std::optional<AudioEngine::InputView> AudioEngine::inputSpectrum(std::int64_t& lastFrame)
{
    const std::unique_lock lock(captureMutex, std::try_to_lock);
    if (!lock.owns_lock() || lastFrame == historyEnd || historyRate <= 0)
        return std::nullopt;

    lastFrame = historyEnd;
    return InputView{microphoneColumn.spectrum, historyRate};
}

CaptureView AudioEngine::freeze()
{
    const std::lock_guard lock(captureMutex);
    CaptureView result{makeTimeline(), {}};
    result.timeline.live = false;
    const auto length = columnCount * hop;
    if (length > 0)
    {
        auto clip = std::make_shared<Clip>();
        clip->rate = result.timeline.rate;
        clip->name = ru("Снимок входа");
        clip->processed = false;
        clip->audio.setSize(channelCount, length);
        const auto start = historyEnd - length;
        auto* left = clip->audio.getWritePointer(0);
        auto* right = clip->audio.getWritePointer(1);
        for (int frame = 0; frame < length; ++frame)
        {
            const auto& item = history[static_cast<std::size_t>((start + frame) % static_cast<std::int64_t>(history.size()))];
            left[frame] = item.rawLeft;
            right[frame] = item.rawRight;
        }
        result.clip = std::move(clip);
    }
    return result;
}

bool AudioEngine::startRecording(const juce::File& destination, int bits)
{
    const auto currentRate = sampleRate();
    if (currentRate <= 0 || inputChannels() == 0)
        return false;
    auto file = std::make_unique<juce::TemporaryFile>(destination);
    auto writer = wavWriter(file->getFile(), currentRate, channelCount, bits);
    if (!writer)
        return false;

    const std::lock_guard lock(captureMutex);
    if (recording.writer)
        return false;
    recording.file = std::move(file);
    recording.writer = std::move(writer);
    recording.first = std::max(expected, published.load());
    recording.rate = currentRate;
    recordingResult.reset();
    recordFrames.store(0, std::memory_order_relaxed);
    recordRate.store(currentRate, std::memory_order_relaxed);
    recordState.store(RecordState::capturing);
    recordUsed = 0;
    return true;
}

void AudioEngine::stopRecording()
{
    const std::lock_guard lock(captureMutex);
    if (recording.writer && recording.end < 0)
    {
        recording.end = std::max(expected, published.load());
        recordState.store(RecordState::finalising);
    }
}

void AudioEngine::toggleRecordingPause()
{
    const std::lock_guard lock(captureMutex);
    if (!recording.writer || recording.end >= 0)
        return;
    const auto paused = recordState.load() == RecordState::capturing;
    const auto boundary = std::max(expected, published.load());
    if (!recording.pauseChanges.empty() && recording.pauseChanges.back().first == boundary)
        recording.pauseChanges.back().second = paused;
    else
        recording.pauseChanges.emplace_back(boundary, paused);
    recordState.store(paused ? RecordState::paused : RecordState::capturing);
}

void AudioEngine::flushRecording(int frames)
{
    if (frames > 0 && !recording.writer->writeFromAudioSampleBuffer(recordBlock, 0, frames))
        finishRecording(false);
    recordUsed = 0;
}

void AudioEngine::finishRecording(bool success, juce::String suffix)
{
    if (success && recordUsed > 0)
        success = recording.writer->writeFromAudioSampleBuffer(recordBlock, 0, recordUsed);
    if (success)
        success = recording.writer->flush();
    recordUsed = 0;
    recording.writer.reset();
    if (success)
        success = recording.file->overwriteTargetFileWithTemporary();
    auto message = success ? ru("Сохранено  ") + recording.file->getTargetFile().getFileName() + suffix
                               : ru("Не удалось сохранить запись");
    if (success && recording.gap)
        message += ru(" / часть кадров потеряна при записи");
    recordFrames.store(recording.frames, std::memory_order_relaxed);
    recordingResult = RecordResult{std::move(message), success};
    recording = {};
    recordState.store(RecordState::idle);
}

int AudioEngine::recordingSeconds() const
{
    const auto frames = recordFrames.load(std::memory_order_relaxed);
    return static_cast<int>(frames / std::max(1, recordRate.load(std::memory_order_relaxed)));
}

std::optional<AudioEngine::RecordResult> AudioEngine::takeRecordingResult()
{
    const std::unique_lock lock(captureMutex, std::try_to_lock);
    return lock.owns_lock() ? std::exchange(recordingResult, {}) : std::nullopt;
}
}
