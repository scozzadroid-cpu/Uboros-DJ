#pragma once

#include <portaudio.h>

#include <QString>
#include <condition_variable>
#include <memory>

#include "control/pollingcontrolproxy.h"
#include "soundio/sounddevice.h"
#include "soundio/soundmanagerconfig.h"
#include "util/duration.h"
#include "util/fifo.h"
#include "util/performancetimer.h"

class SoundManager;

class SoundDevicePortAudio : public SoundDevice {
  public:
    SoundDevicePortAudio(UserSettingsPointer config,
            SoundManager* sm,
            const PaDeviceInfo* deviceInfo,
            PaHostApiTypeId deviceTypeId,
            unsigned int devIndex);
    ~SoundDevicePortAudio() override;

    SoundDeviceStatus open(bool isClkRefDevice, int syncBuffers) override;
    bool isOpen() const override;
    bool isStreamAlive() const override;
    SoundDeviceStatus close() override;
    void readProcess(SINT framesPerBuffer) override;
    void writeProcess(SINT framesPerBuffer) override;
    QString getError() const override;

    // This callback function gets called every time the sound device runs out of
    // samples (ie. when it needs more sound to play)
    int callbackProcess(const SINT framesPerBuffer,
                        CSAMPLE *output, const CSAMPLE* in,
                        const PaStreamCallbackTimeInfo *timeInfo,
                        PaStreamCallbackFlags statusFlags);
    // Same as above but with drift correction
    int callbackProcessDrift(const SINT framesPerBuffer,
                        CSAMPLE *output, const CSAMPLE* in,
                        const PaStreamCallbackTimeInfo *timeInfo,
                        PaStreamCallbackFlags statusFlags);
    // The same as above but drives the MixxEngine
    int callbackProcessClkRef(const SINT framesPerBuffer,
                        CSAMPLE *output, const CSAMPLE* in,
                        const PaStreamCallbackTimeInfo *timeInfo,
                        PaStreamCallbackFlags statusFlags);
    // Output only device that is not the clock reference and is called in
    // bursts (Bluetooth): see open()
    int callbackProcessBurst(const SINT framesPerBuffer,
            CSAMPLE* output,
            PaStreamCallbackFlags statusFlags);

    double measuredOutputLatencyMs() const override;
    double fifoLatencyMs() const override;

    // Callback called once the process callback returns paAbort.
    void finishedCallback();

    mixxx::audio::SampleRate getDefaultSampleRate() const override {
        return m_deviceInfo ? mixxx::audio::SampleRate::fromDouble(
                                      m_deviceInfo->defaultSampleRate)
                            : SoundManagerConfig::kMixxxDefaultSampleRate;
    }

  private:
    void updateCallbackEntryToDacTime(
            SINT framesPerBuffer, const PaStreamCallbackTimeInfo* timeInfo);
    void updateAudioLatencyUsage(const SINT framesPerBuffer);

    void makeStreamInactiveAndWait();

    // PortAudio stream for this device.
    std::atomic<PaStream*> m_pStream;
    // Struct containing information about this device. Don't free() it, it
    // belongs to PortAudio.
    const PaDeviceInfo* m_deviceInfo;
    const PaHostApiTypeId m_deviceTypeId;
    // Description of the output stream going to the soundcard.
    PaStreamParameters m_outputParams;
    // Description of the input stream coming from the soundcard.
    PaStreamParameters m_inputParams;
    std::unique_ptr<FIFO<CSAMPLE>> m_outputFifo;
    std::unique_ptr<FIFO<CSAMPLE>> m_inputFifo;
    bool m_outputDrift;
    bool m_inputDrift;
    // Burst mode (callbackProcessBurst): fill of the output FIFO to keep, in
    // samples (0 = not in burst mode), its running average and the callbacks
    // to wait before the next correction
    int m_burstTargetFill = 0;
    double m_burstAverageFill = 0;
    int m_burstCooldown = 0;

    // Name of the device for the traces of the audio callback. Made once: every
    // call of debugName() allocates memory.
    QString m_deviceDebugName;
    // A string describing the last PortAudio error to occur.
    QString m_lastError;
    // Whether we have set the thread priority to realtime or not.
    bool m_bSetThreadPriority;
    PollingControlProxy m_audioLatencyUsage;
    mixxx::Duration m_timeInAudioCallback;
    int m_framesSinceAudioLatencyUsageUpdate;
    int m_syncBuffers;
    int m_invalidTimeInfoCount;
    PerformanceTimer m_clkRefTimer;
    PaTime m_lastCallbackEntrytoDacSecs;
    // Time between the starts of the last two clock reference callbacks
    qint64 m_callbackGapNs;
    std::atomic<int> m_callbackResult;
    std::mutex m_finishedMutex;
    std::condition_variable m_finishedCV;
    bool m_bFinished;
};
