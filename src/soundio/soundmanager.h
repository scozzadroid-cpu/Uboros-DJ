#pragma once

#include <chrono>
#include <memory>

#include <QHash>
#include <QList>
#include <QObject>
#include <QSharedPointer>
#include <QString>

#include "audio/types.h"
#include "control/pollingcontrolproxy.h"
#include "engine/sidechain/enginenetworkstream.h"
#include "soundio/audiocallbackstats.h"
#include "preferences/usersettings.h"
#include "soundio/sounddevice.h"
#include "soundio/soundmanagerconfig.h"
#include "util/cmdlineargs.h"
#include "util/types.h"

class EngineMixer;
class ControlObject;
class ControlPushButton;

#define MIXXX_PORTAUDIO_JACK_STRING "JACK Audio Connection Kit"
#define MIXXX_PORTAUDIO_ALSA_STRING "ALSA"
#define MIXXX_PORTAUDIO_OSS_STRING "OSS"
#define MIXXX_PORTAUDIO_ASIO_STRING "ASIO"
#define MIXXX_PORTAUDIO_DIRECTSOUND_STRING "Windows DirectSound"
// NOTE: This is what our patched version of PortAudio uses for the Core Audio
// backend on iOS. If/when upstream supports iOS officially
// (https://github.com/PortAudio/portaudio/pull/881), we may have to update this
#define MIXXX_PORTAUDIO_IOSAUDIO_STRING "iOS Audio"
#define MIXXX_PORTAUDIO_COREAUDIO_STRING "Core Audio"

#define SOUNDMANAGER_DISCONNECTED 0
#define SOUNDMANAGER_CONNECTING 1
#define SOUNDMANAGER_CONNECTED 2


class SoundManager : public QObject {
    Q_OBJECT
  public:
    SoundManager(UserSettingsPointer pConfig, EngineMixer* pEngineMixer);
    ~SoundManager() override;

    // Returns a list of all devices we've enumerated that match the provided
    // filterApi, and have at least one output or input channel if the
    // bOutputDevices or bInputDevices are set, respectively.
    QList<SoundDevicePointer> getDeviceList(
            const QString& filterAPI, bool bOutputDevices, bool bInputDevices) const;

    // Creates a list of sound devices
    void clearAndQueryDevices();
    void queryDevices();
    void queryDevicesPortaudio();
    void queryDevicesMixxx();

    // Opens all the devices chosen by the user in the preferences dialog, and
    // establishes the proper connections between them and the mixing engine.
    SoundDeviceStatus setupDevices();

    // Playermanager will notify us when the number of decks changes.
    void setConfiguredDeckCount(int count);
    int getConfiguredDeckCount() const;

    SoundDevicePointer getErrorDevice() const;
    QString getErrorDeviceName() const;
    QString getLastErrorMessage(SoundDeviceStatus status) const;

    // Returns a list of samplerates we will attempt to support for a given API.
    QList<mixxx::audio::SampleRate> getSampleRates(const QString& api) const;

    // Convenience overload for SoundManager::getSampleRates(QString)
    QList<mixxx::audio::SampleRate> getSampleRates() const;

    // Get a list of host APIs supported by PortAudio.
    QList<QString> getHostAPIList() const;
    SoundManagerConfig getConfig() const;
    /// How many times a configuration was chosen and saved (not the fallbacks)
    int userConfigSaves() const {
        return m_userConfigSaves;
    }
    // persist = false applies the config without writing it to disk, e.g.
    // for a temporary fallback while the configured device is missing.
    SoundDeviceStatus setConfig(const SoundManagerConfig& config, bool persist = true);
    // Due to a bug in in PulseAudio, we must give at least 5 seconds of cool
    // down before performing further audio related operation. This sleep
    // happens during the function call by default (synchronous blocking), but
    // the caller may decide to use the async version, and must not performs any
    // audio operation till it received the `devicesClosed` signal
    void closeActiveConfig(bool async = false);
    void checkConfig();

    void onDeviceOutputCallback(const SINT iFramesPerBuffer);

    // Used by SoundDevices to "push" any audio from their inputs that they have
    // into the mixing engine.
    void pushInputBuffers(const QList<AudioInputBuffer>& inputs,
                          const SINT iFramesPerBuffer);

    void writeProcess(SINT framesPerBuffer) const;
    void readProcess(SINT framesPerBuffer) const;

    void registerOutput(const AudioOutput& output, AudioSource* src);
    void registerInput(const AudioInput& input, AudioDestination* dest);
    QList<AudioOutput> registeredOutputs() const;
    QList<AudioInput> registeredInputs() const;

    QSharedPointer<EngineNetworkStream> getNetworkStream() const {
        return m_pNetworkStream;
    }

    void underflowHappened(int code) {
        m_underflowHappened = 1;
        mixxx::AudioCallbackStats::recordUnderflow(code);
        // Disable the engine warnings by default, because printing a warning is a
        // locking function that will make the problem worse
        if (CmdlineArgs::Instance().getDeveloper()) {
            qWarning() << "underflowHappened code:" << code;
        }
    }

    void processUnderflowHappened(SINT framesPerBuffer);

    UserSettingsPointer userSettings() const {
        return m_pConfig;
    }

    // Android Bluetooth output (A2DP, LE audio) by name, as registered by the
    // last device scan (always false elsewhere). Qt thread only.
    static bool isBluetoothOutput(const QString& name);
    // The Bluetooth output that "main on the Bluetooth speaker" would use now,
    // or empty when there is none
    QString bluetoothOutputName() const;

  signals:
    void devicesUpdated(); // emitted when pointers to SoundDevices go stale
    void devicesSetup(); // emitted when the sound devices have been set up
    void devicesClosed(); // emitted when the sound devices have been closed and resources freed
    void outputRegistered(const AudioOutput& output, AudioSource* src);
    void inputRegistered(const AudioInput& input, AudioDestination* dest);

  private slots:
    void completeDevicesClosing();
    // Android: reopens the audio output when it has been lost (USB
    // controller unplugged), on the built-in output meanwhile
    void checkAudioHealth();

  private:
    // Closes all the devices and empties the list of devices we have.
    void clearDeviceList(bool sleepAfterClosing);

    // Closes all the open sound devices. Because multiple soundcards might be
    // open, this method simply runs through the list of all known soundcards
    // (from PortAudio) and attempts to close them all. Closing a soundcard that
    // isn't open is safe.
    void closeDevices(bool sleepAfterClosing, bool async = false);

    // Android: rescans the devices and reopens the configured ones, or the
    // default output while they are missing
    void reopenDevices();
    // Android: reopens the devices once the audio device list has settled
    // after a configured device was unplugged, replugged or re-enumerated
    void checkAudioDeviceChanges();

    // "Main on the Bluetooth speaker" ([SoundManager],bluetooth_main): the
    // configuration to open, with the main output moved to the Bluetooth
    // output while there is one (the saved configuration is not changed: the
    // main goes back when the speaker disconnects)
    // *pBluetooth: whether the main was moved
    SoundManagerConfig effectiveConfig(const SoundManagerConfig& config, bool* pBluetooth) const;
    // Opens this configuration (setupDevices() opens the effective one)
    SoundDeviceStatus setupDevicesWith(const SoundManagerConfig& config);
    SoundDevicePointer bluetoothOutputDevice(const QString& api) const;
    // Headphones delayed like the speaker while the main is on Bluetooth (so
    // the cue stays in time with what the speaker plays), back to their own
    // delay otherwise
    void updateBluetoothDelay(bool active);
    void measureBluetoothLatency();
    // Persistent controls reach the settings file only when the app closes
    // cleanly, and Android often kills it (swiped away, update): write the
    // Bluetooth ones (and the headphone delay) at once
    void saveBluetoothSettings();
    void slotBluetoothMainChanged(double value);

    void setJACKName() const;
    bool jackApiUsed() const {
        return m_config.getAPI() == MIXXX_PORTAUDIO_JACK_STRING;
    }

    EngineMixer* m_pEngineMixer;
    UserSettingsPointer m_pConfig;
    bool m_paInitialized;
    mixxx::audio::SampleRate m_jackSampleRate;
    QList<SoundDevicePointer> m_devices;
    QList<mixxx::audio::SampleRate> m_samplerates;
    QList<CSAMPLE*> m_inputBuffers;

    SoundManagerConfig m_config;
    // The configuration chosen by the user; m_config differs from it while a
    // fallback output is used
    SoundManagerConfig m_userConfig;
    std::chrono::steady_clock::time_point m_lastCbCheck;
    quint32 m_lastCbTotal = 0;
    int m_stalledChecks = 0;
    bool m_inFallback = false;
    int m_userConfigSaves = 0;
    bool m_wasOutputOpen = false;
    std::chrono::steady_clock::time_point m_lastRecovery;
    int m_reopenRetries = 0;
    // reopenDevices() runs nested event loops (the interface closes and reopens
    // the devices): the audio watchdog must not start a second pass inside it
    bool m_reopening = false;
    int m_audioDeviceGeneration = -1;
    bool m_audioDeviceChangePending = false;
    std::chrono::steady_clock::time_point m_audioDeviceChangedAt;
    QString m_audioDeviceList;
    SoundDevicePointer m_pErrorDevice;
    QHash<AudioOutput, AudioSource*> m_registeredSources;
    QMultiHash<AudioInput, AudioDestination*> m_registeredDestinations;
    ControlObject* m_pControlObjectSoundStatusCO;
    ControlObject* m_pControlObjectVinylControlGainCO;

    QSharedPointer<EngineNetworkStream> m_pNetworkStream;

    // "Main on the Bluetooth speaker", see effectiveConfig()
    std::unique_ptr<ControlPushButton> m_pBluetoothMain;
    // 1 while a Bluetooth output is available / the main plays on it
    std::unique_ptr<ControlObject> m_pBluetoothAvailable;
    std::unique_ptr<ControlObject> m_pBluetoothActive;
    void setBluetoothActive(bool active);
    double m_bluetoothMainGain = 1.0;
    // Measured delay of the speaker compared to the headphones (ms, -1 = not
    // known), whether the headphone delay follows it, and the headphone delay
    // used on Bluetooth (ms)
    std::unique_ptr<ControlObject> m_pBluetoothLatency;
    std::unique_ptr<ControlPushButton> m_pBluetoothDelayAuto;
    std::unique_ptr<ControlObject> m_pBluetoothDelay;
    // The headphone delay of the user, put back when the main leaves the
    // Bluetooth speaker (persistent: the app may close while on Bluetooth)
    std::unique_ptr<ControlObject> m_pHeadDelayNormal;
    std::unique_ptr<ControlObject> m_pBluetoothDelayApplied;
    std::unique_ptr<PollingControlProxy> m_pHeadDelay;
    // The Bluetooth output the main is open on, and the device of the
    // headphones (clock reference)
    SoundDevicePointer m_pBluetoothMainDevice;
    SoundDevicePointer m_pBluetoothClockDevice;
    // Opening the main on Bluetooth failed: open the saved configuration until
    // the Bluetooth devices or the switch change
    bool m_bluetoothFailed = false;
    // Attempts since the speaker opened, and the delays measured (the
    // timestamps jitter by tens of ms: the median of a few is used)
    int m_bluetoothMeasureCount = 0;
    QList<double> m_bluetoothDelays;

    QAtomicInt m_underflowHappened;
    int m_underflowUpdateCount;
    PollingControlProxy m_audioLatencyOverloadCount;
    PollingControlProxy m_audioLatencyOverload;
};
