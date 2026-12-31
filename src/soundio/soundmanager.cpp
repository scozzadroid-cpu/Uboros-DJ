#include "soundio/soundmanager.h"
#include "soundio/audiocallbackstats.h"

#include <QTimer>

#include <portaudio.h>

#include <QLibrary>
#include <QSet>
#include <QThread>
#include <QtGlobal>
#include <algorithm>
#include <cstring> // for memcpy and strcmp

#include "control/controlobject.h"
#include "control/controlpushbutton.h"
#include "engine/enginemixer.h"
#include "engine/sidechain/enginenetworkstream.h"
#include "moc_soundmanager.cpp"
#include "soundio/sounddevice.h"
#include "soundio/sounddevicenetwork.h"
#include "soundio/sounddevicenotfound.h"
#include "soundio/sounddeviceportaudio.h"
#include "soundio/soundmanagerutil.h"
#include "util/cmdlineargs.h"
#include "util/compatibility/qatomic.h"
#include "util/defs.h"
#include "util/sample.h"
#include "util/versionstore.h"
#include "vinylcontrol/defs_vinylcontrol.h"
#include "waveform/visualplayposition.h"

#ifdef Q_OS_IOS
#include "soundio/soundmanagerios.h"
#elif defined(Q_OS_ANDROID)
#include <QtCore/private/qandroidextras_p.h>
#include <jni.h>
#include <pa_oboe.h>

#include <sys/system_properties.h>

#include <QJniEnvironment>
#include <QJniObject>

// Defined by pa_oboe, which has no API to unregister devices: registered
// devices are appended to this list and kept across Pa_Terminate(), so it is
// reset before registering the current devices again. The names are leaked
// on purpose, as stale PaDeviceInfos may still point to them.
extern size_t paOboe_registeredDeviceCount;
#endif

typedef PaError (*SetJackClientName)(const char *name);

namespace {

const QString kAppGroup = QStringLiteral("[App]");
const QString kSoundManagerGroup = QStringLiteral("[SoundManager]");
const ConfigKey kMainGainKey(QStringLiteral("[Master]"), QStringLiteral("gain"));
#ifdef __ANDROID__
const ConfigKey kBluetoothMainGainKey(kSoundManagerGroup, QStringLiteral("bluetooth_main_gain"));
#endif

#ifdef __ANDROID__
// Names of the Bluetooth outputs registered by the last device scan
QSet<QString>& bluetoothOutputNames() {
    static QSet<QString> names;
    return names;
}

// Test without a Bluetooth speaker: `adb shell setprop debug.uboros.fakebt 1`
// (then restart the app) makes the built-in speaker count as a Bluetooth
// output, opened on its own id (the earpiece is mono: no main on it)
bool fakeBluetoothSpeaker() {
    char value[PROP_VALUE_MAX] = {};
    return __system_property_get("debug.uboros.fakebt", value) > 0 && value[0] == '1';
}

bool recordingAllowed() {
    return QtAndroidPrivate::checkPermission(
                   QStringLiteral("android.permission.RECORD_AUDIO"))
                   .result() == QtAndroidPrivate::Authorized;
}

// AudioDeviceInfo.TYPE_BLUETOOTH_A2DP, TYPE_BLE_HEADSET, TYPE_BLE_SPEAKER
// (TYPE_BUILTIN_SPEAKER while testing, see fakeBluetoothSpeaker())
bool isBluetoothOutputType(int type) {
    return type == 8 || type == 26 || type == 27 || (type == 2 && fakeBluetoothSpeaker());
}
#endif

#define CPU_OVERLOAD_DURATION 500 // in ms

struct DeviceMode {
    SoundDevicePointer pDevice;
    bool isInput;
    bool isOutput;
};

#ifdef __LINUX__
constexpr unsigned int kSleepSecondsAfterClosingDevice = 5;
#endif

#ifdef __ANDROID__
const char* const kAudioDeviceHelperClass = "org/mixxx/AudioDeviceHelper";

// Wait for the audio device list to be stable this long before reopening:
// a USB hub that drops can add and remove its devices several times
constexpr auto kAudioDeviceSettleTime = std::chrono::milliseconds(600);

int audioDeviceGeneration() {
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    const jint generation = QJniObject::callStaticMethod<jint>(kAudioDeviceHelperClass,
            "getDeviceGeneration",
            "(Landroid/content/Context;)I",
            context.object<jobject>());
    QJniEnvironment env;
    if (env.checkAndClearExceptions()) {
        return -1;
    }
    return generation;
}

// One "id|in|name|type" or "id|out|name|type" line per Android audio device
QString audioDeviceList() {
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    const QString list = QJniObject::callStaticObjectMethod(kAudioDeviceHelperClass,
            "getDeviceList",
            "(Landroid/content/Context;)Ljava/lang/String;",
            context.object<jobject>())
                                 .toString();
    QJniEnvironment env;
    env.checkAndClearExceptions();
    return list;
}

// The lines of the devices with one of these names: they change when such a
// device is unplugged, plugged or re-enumerated (new id)
QStringList filterAudioDeviceList(const QString& list, const QSet<QString>& names) {
    QStringList lines;
    for (const QString& line : list.split(QChar('\n'), Qt::SkipEmptyParts)) {
        if (names.contains(line.section(QChar('|'), 2, 2))) {
            lines.append(line);
        }
    }
    return lines;
}

// The lines of the Bluetooth outputs (speakers, headphones)
QStringList bluetoothOutputLines(const QString& list) {
    QStringList lines;
    for (const QString& line : list.split(QChar('\n'), Qt::SkipEmptyParts)) {
        if (line.section(QChar('|'), 1, 1) == QLatin1String("out") &&
                isBluetoothOutputType(line.section(QChar('|'), 3, 3).toInt())) {
            lines.append(line);
        }
    }
    return lines;
}

// pa_oboe numbers the devices in registration order, so the index of a
// device changes with the device list: match the configured devices by name
// again, like SoundManagerConfig::readFromDisk() does
SoundDeviceId findDeviceByName(const SoundDeviceId& id,
        bool output,
        const QList<SoundDevicePointer>& devices) {
    SoundDeviceId found = id;
    for (const auto& pDevice : devices) {
        const SoundDeviceId& candidate = pDevice->getDeviceId();
        const bool hasChannels = output
                ? pDevice->getNumOutputChannels().isValid()
                : pDevice->getNumInputChannels().isValid();
        if (candidate.name != id.name || !hasChannels) {
            continue;
        }
        if (candidate == id) {
            return candidate;
        }
        if (found == id) {
            found = candidate;
        }
    }
    return found;
}

void remapDevicesByName(SoundManagerConfig* pConfig,
        const QList<SoundDevicePointer>& devices) {
    const auto outputs = pConfig->getOutputs();
    const auto inputs = pConfig->getInputs();
    pConfig->clearOutputs();
    pConfig->clearInputs();
    for (auto it = outputs.constBegin(); it != outputs.constEnd(); ++it) {
        pConfig->addOutput(findDeviceByName(it.key(), true, devices), it.value());
    }
    for (auto it = inputs.constBegin(); it != inputs.constEnd(); ++it) {
        pConfig->addInput(findDeviceByName(it.key(), false, devices), it.value());
    }
}
#endif
} // anonymous namespace

SoundManager::SoundManager(UserSettingsPointer pConfig,
        EngineMixer* pEngineMixer)
        : m_pEngineMixer(pEngineMixer),
          m_pConfig(pConfig),
          m_paInitialized(false),
          m_config(this),
          m_userConfig(this),
          m_pErrorDevice(nullptr),
          m_underflowHappened(0),
          m_underflowUpdateCount(0),
          m_audioLatencyOverloadCount(kAppGroup, QStringLiteral("audio_latency_overload_count")),
          m_audioLatencyOverload(kAppGroup, QStringLiteral("audio_latency_overload")) {
    // TODO(xxx) some of these ControlObject are not needed by soundmanager, or are unused here.
    // It is possible to take them out?
    m_pControlObjectSoundStatusCO = new ControlObject(
            ConfigKey("[SoundManager]", "status"));
    m_pControlObjectSoundStatusCO->set(SOUNDMANAGER_DISCONNECTED);

    m_pControlObjectVinylControlGainCO = new ControlObject(
            ConfigKey(VINYL_PREF_KEY, "gain"));

    //Hack because PortAudio samplerate enumeration is slow as hell on Linux (ALSA dmix sucks, so we can't blame PortAudio)
    m_samplerates.push_back(mixxx::audio::SampleRate(44100));
    m_samplerates.push_back(mixxx::audio::SampleRate(48000));
    m_samplerates.push_back(mixxx::audio::SampleRate(96000));

    m_pNetworkStream = QSharedPointer<EngineNetworkStream>(
            new EngineNetworkStream(2, 0));

#ifdef __ANDROID__
    // "Main on the Bluetooth speaker" (Dashboard > Audio), see effectiveConfig()
    m_pBluetoothMain = std::make_unique<ControlPushButton>(
            ConfigKey(kSoundManagerGroup, QStringLiteral("bluetooth_main")), true);
    m_pBluetoothMain->setButtonMode(mixxx::control::ButtonMode::Toggle);
    m_pBluetoothAvailable = std::make_unique<ControlObject>(
            ConfigKey(kSoundManagerGroup, QStringLiteral("bluetooth_available")));
    m_pBluetoothActive = std::make_unique<ControlObject>(
            ConfigKey(kSoundManagerGroup, QStringLiteral("bluetooth_active")));
    m_pBluetoothLatency = std::make_unique<ControlObject>(
            ConfigKey(kSoundManagerGroup, QStringLiteral("bluetooth_latency_ms")),
            true,
            false,
            false,
            -1.0);
    m_pBluetoothDelayAuto = std::make_unique<ControlPushButton>(
            ConfigKey(kSoundManagerGroup, QStringLiteral("bluetooth_delay_auto")), true, 1.0);
    m_pBluetoothDelayAuto->setButtonMode(mixxx::control::ButtonMode::Toggle);
    // Typical A2DP delay until the first measurement
    m_pBluetoothDelay = std::make_unique<ControlObject>(
            ConfigKey(kSoundManagerGroup, QStringLiteral("bluetooth_delay_ms")),
            true,
            false,
            true,
            200.0);
    m_pHeadDelayNormal = std::make_unique<ControlObject>(
            ConfigKey(kSoundManagerGroup, QStringLiteral("head_delay_normal")),
            true,
            false,
            true,
            0.0);
    m_pBluetoothDelayApplied = std::make_unique<ControlObject>(
            ConfigKey(kSoundManagerGroup, QStringLiteral("bluetooth_delay_applied")),
            true,
            false,
            true,
            0.0);
    m_bluetoothMainGain = m_pConfig->getValue(kBluetoothMainGainKey, 1.0);
    m_pHeadDelay = std::make_unique<PollingControlProxy>(
            ConfigKey(QStringLiteral("[Master]"), QStringLiteral("headDelay")));
    connect(m_pBluetoothMain.get(),
            &ControlObject::valueChanged,
            this,
            &SoundManager::slotBluetoothMainChanged);
    // The user fine tunes the delay (+/- in the Dashboard): applied at once
    connect(m_pBluetoothDelay.get(), &ControlObject::valueChanged, this, [this](double delay) {
        if (m_pBluetoothActive->toBool()) {
            m_pHeadDelay->set(delay);
            VisualPlayPosition::setOutputDelaySecs(delay / 1000);
        }
        saveBluetoothSettings();
    });
    // "Measure again": the next measurement sets the delay
    connect(m_pBluetoothDelayAuto.get(),
            &ControlObject::valueChanged,
            this,
            [this](double automatic) {
                if (automatic > 0 && m_pBluetoothActive->toBool()) {
                    m_bluetoothMeasureCount = 0;
                    m_bluetoothDelays.clear();
                    measureBluetoothLatency();
                }
                saveBluetoothSettings();
            });
#endif

    queryDevices();

    if (!m_config.readFromDisk()) {
        m_config.loadDefaults(this, SoundManagerConfig::ALL);
    }
    checkConfig();
    m_userConfig = m_config;
#ifdef __ANDROID__
    {
        auto* pHealthTimer = new QTimer(this);
        pHealthTimer->setInterval(2000);
        connect(pHealthTimer, &QTimer::timeout, this, &SoundManager::checkAudioHealth);
        pHealthTimer->start();

        // Registers the Java device callback; the list is the reference
        // for the next changes
        m_audioDeviceGeneration = audioDeviceGeneration();
        m_audioDeviceList = audioDeviceList();
        auto* pDeviceTimer = new QTimer(this);
        pDeviceTimer->setInterval(250);
        connect(pDeviceTimer, &QTimer::timeout, this, &SoundManager::checkAudioDeviceChanges);
        pDeviceTimer->start();
    }
#endif
    // Logs aggregated callback timing every 5 s, only when audio dropped out
    mixxx::AudioCallbackStats::startReporting(this);
    // Don't write config to disk, yet -- it may be reset to defaults in case
    // previously configured devices were not found.
    // Write new config after MixxxMainWindow::noOutputDlg where the user has
    // a chance to keep the previous sound config (exit).
}

SoundManager::~SoundManager() {
    // Clean up devices.
    const bool sleepAfterClosing = false;
    clearDeviceList(sleepAfterClosing);

    if (m_paInitialized) {
        Pa_Terminate();
        m_paInitialized = false;
    }
    // vinyl control proxies and input buffers are freed in closeDevices, called
    // by clearDeviceList -- bkgood

    delete m_pControlObjectSoundStatusCO;
    delete m_pControlObjectVinylControlGainCO;
}

QList<SoundDevicePointer> SoundManager::getDeviceList(
        const QString& filterAPI, bool bOutputDevices, bool bInputDevices) const {
    //qDebug() << "SoundManager::getDeviceList";

    if (filterAPI == SoundManagerConfig::kDefaultAPI) {
        return QList<SoundDevicePointer>();
    }

    // Create a list of sound devices filtered to match given API and
    // input/output.
    QList<SoundDevicePointer> filteredDeviceList;

    for (const auto& pDevice: m_devices) {
        // Skip devices that don't match the API, don't have input channels when
        // we want input devices, or don't have output channels when we want
        // output devices. If searching for both input and output devices,
        // make sure to include any devices that have >0 channels.
        const bool hasOutputs = pDevice->getNumOutputChannels().isValid();
        const bool hasInputs = pDevice->getNumInputChannels().isValid();
        qDebug() << "SoundManager::getDeviceList" << pDevice->getHostAPI()
                 << filterAPI << pDevice->getNumOutputChannels()
                 << pDevice->getNumInputChannels();
        if (pDevice->getHostAPI() != filterAPI ||
                (bOutputDevices && !bInputDevices && !hasOutputs) ||
                (bInputDevices && !bOutputDevices && !hasInputs) ||
                (!hasInputs && !hasOutputs)) {
            continue;
        }
        filteredDeviceList.push_back(pDevice);
    }
    return filteredDeviceList;
}

QList<QString> SoundManager::getHostAPIList() const {
    QList<QString> apiList;

    for (PaHostApiIndex i = 0; i < Pa_GetHostApiCount(); i++) {
        const PaHostApiInfo* api = Pa_GetHostApiInfo(i);
        if (api && QString(api->name) != "skeleton implementation") {
            apiList.push_back(api->name);
        }
    }

    return apiList;
}

void SoundManager::closeDevices(
        [[maybe_unused]] bool sleepAfterClosing, [[maybe_unused]] bool async) {
    // sleepAfterClosing and async maybe unused depending on platform support
    // qDebug() << "SoundManager::closeDevices()";

#ifdef __LINUX__
    bool closed = false;
#endif
    for (const auto& pDevice : std::as_const(m_devices)) {
        if (pDevice->isOpen()) {
            // NOTE(rryan): As of 2009 (?) it has been safe to close() a SoundDevice
            // while callbacks are active.
            pDevice->close();
#ifdef __LINUX__
            closed = true;
#endif
        }
    }

#ifdef __LINUX__
    if (closed && sleepAfterClosing) {
        // Sleep for 5 sec to allow asynchronously sound APIs like "pulse" to free
        // its resources as well
        if (async) {
            // Async mode - the caller will wait for `devicesClosed` before
            // trying to reconfigure or reopen audio devices
            QTimer::singleShot(
                    std::chrono::seconds(kSleepSecondsAfterClosingDevice),
                    this,
                    &SoundManager::completeDevicesClosing);
            return;
        }
        // Sync mode, legacy - we sleep the current thread for 5 seconds
        QThread::sleep(kSleepSecondsAfterClosingDevice);
    } else if (!closed)
#endif
    {
        completeDevicesClosing();
    }
}

void SoundManager::completeDevicesClosing() {
    // TODO(rryan): Should we do this before SoundDevice::close()? No! Because
    // then the callback may be running when we call
    // onInputDisconnected/onOutputDisconnected.
    for (const auto& pDevice : std::as_const(m_devices)) {
        for (const auto& in: pDevice->inputs()) {
            // Need to tell all registered AudioDestinations for this AudioInput
            // that the input was disconnected.
            for (auto it = m_registeredDestinations.constFind(in);
                 it != m_registeredDestinations.constEnd() && it.key() == in; ++it) {
                it.value()->onInputUnconfigured(in);
                m_pEngineMixer->onInputDisconnected(in);
            }
        }
        for (const auto& out: pDevice->outputs()) {
            // Need to tell all registered AudioSources for this AudioOutput
            // that the output was disconnected.
            for (auto it = m_registeredSources.constFind(out);
                 it != m_registeredSources.constEnd() && it.key() == out; ++it) {
                it.value()->onOutputDisconnected(out);
            }
        }
    }

    while (!m_inputBuffers.isEmpty()) {
        CSAMPLE* pBuffer = m_inputBuffers.takeLast();
        if (pBuffer != nullptr) {
            SampleUtil::free(pBuffer);
        }
    }
    m_inputBuffers.clear();

    // Indicate to the rest of Mixxx that sound is disconnected.
    m_pControlObjectSoundStatusCO->set(SOUNDMANAGER_DISCONNECTED);
    emit devicesClosed();
}

void SoundManager::clearDeviceList(bool sleepAfterClosing) {
    //qDebug() << "SoundManager::clearDeviceList()";

    // Close the devices first.
    closeDevices(sleepAfterClosing);

    // Empty out the list of devices we currently have.
    m_devices.clear();
    m_pErrorDevice.clear();
    m_pBluetoothMainDevice.clear();
    m_pBluetoothClockDevice.clear();

    if (m_paInitialized) {
        Pa_Terminate();
        m_paInitialized = false;
    }
}

QList<mixxx::audio::SampleRate> SoundManager::getSampleRates(const QString& api) const {
    if (api == MIXXX_PORTAUDIO_JACK_STRING) {
        // queryDevices must have been called for this to work, but the
        // ctor calls it -bkgood
        QList<mixxx::audio::SampleRate> samplerates;
        if (m_jackSampleRate.isValid()) {
            samplerates.append(m_jackSampleRate);
        }
        return samplerates;
    }
    return m_samplerates;
}

QList<mixxx::audio::SampleRate> SoundManager::getSampleRates() const {
    return getSampleRates("");
}

void SoundManager::queryDevices() {
    qDebug() << "SoundManager::queryDevices()";
    queryDevicesPortaudio();
    queryDevicesMixxx();
#ifdef __ANDROID__
    m_pBluetoothAvailable->set(bluetoothOutputDevice(QString()) ? 1 : 0);
#endif

    // now tell the prefs that we updated the device list -- bkgood
    emit devicesUpdated();
}

void SoundManager::clearAndQueryDevices() {
    const bool sleepAfterClosing = true;
    clearDeviceList(sleepAfterClosing);
    queryDevices();
}

void SoundManager::queryDevicesPortaudio() {
    PaError err = paNoError;
    if (!m_paInitialized) {
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
        setJACKName();
#endif
#ifdef Q_OS_IOS
        mixxx::initializeAVAudioSession();
#elif defined(Q_OS_ANDROID)
        paOboe_registeredDeviceCount = 0;
        bluetoothOutputNames().clear();
        // Runs on the calling (Qt) thread: AudioManager can be asked from any
        // thread. It used to be posted to the Android UI thread and waited for
        // without a limit: while the UI thread waited for the Qt thread (the
        // accessibility bridge calls into it synchronously) the two froze each
        // other, with a black screen and an ANR (22/11/2026 12:02).
        const auto queryAudioManager = []() {
            QJniObject context = QNativeInterface::QAndroidApplication::context();
            QJniObject AUDIO_SERVICE =
                    QJniObject::getStaticObjectField(
                            "android/content/Context",
                            "AUDIO_SERVICE",
                            "Ljava/lang/String;");
            auto audioManager = context.callObjectMethod("getSystemService",
                    "(Ljava/lang/String;)Ljava/lang/Object;",
                    AUDIO_SERVICE.object());
            if (!audioManager.isValid()) {
                qDebug() << "audioManager invalid";
                return;
            }
            qDebug() << "audioManager valid:" << audioManager.toString();

            jint GET_DEVICES_INPUTS =
                    QJniObject::getStaticField<jint>(
                            "android/media/AudioManager",
                            "GET_DEVICES_INPUTS");
            jint GET_DEVICES_OUTPUTS =
                    QJniObject::getStaticField<jint>(
                            "android/media/AudioManager",
                            "GET_DEVICES_OUTPUTS");

            auto const isSupported = [](int type) {
                switch (type) {
                case 1:  // AudioDeviceInfo.TYPE_BUILTIN_EARPIECE
                case 2:  // AudioDeviceInfo.TYPE_BUILTIN_SPEAKER
                case 3:  // AudioDeviceInfo.TYPE_WIRED_HEADSET
                case 8:  // AudioDeviceInfo.TYPE_BLUETOOTH_A2DP
                case 11: // AudioDeviceInfo.TYPE_USB_DEVICE
                case 22: // AudioDeviceInfo.TYPE_USB_HEADSET
                case 9:  // AudioDeviceInfo.TYPE_HDMI
                case 10: // AudioDeviceInfo.TYPE_HDMI_ARC
                case 13: // AudioDeviceInfo.TYPE_DOCK
                case 15: // AudioDeviceInfo.TYPE_BUILTIN_MIC
                case 12: // AudioDeviceInfo.TYPE_USB_ACCESSORY
                case 26: // AudioDeviceInfo.TYPE_BLE_HEADSET
                case 27: // AudioDeviceInfo.TYPE_BLE_SPEAKER
                case 23: // AudioDeviceInfo.TYPE_HEARING_AID
                case 25: // AudioDeviceInfo.TYPE_REMOTE_SUBMIX:
                    // supported
                    return true;
                default:
                    // unsupported
                    break;
                }
                return false;
            };

            // Native output sample rate: used for devices that accept any
            // rate (empty list) to keep AAudio's low latency path (no
            // resampling).
            QJniObject PROPERTY_OUTPUT_SAMPLE_RATE =
                    QJniObject::getStaticField<jstring>(
                            "android/media/AudioManager",
                            "PROPERTY_OUTPUT_SAMPLE_RATE");
            int nativeSampleRate =
                    audioManager
                            .callMethod<jstring>("getProperty",
                                    "(Ljava/lang/String;)Ljava/lang/String;",
                                    PROPERTY_OUTPUT_SAMPLE_RATE)
                            .toString()
                            .toInt();
            if (nativeSampleRate <= 0) {
                nativeSampleRate = 48000;
            }

            auto const parse = [isSupported, nativeSampleRate](PaOboe_Direction direction,
                                       QJniArray<QJniObject>& devices) {
                for (const auto& device : devices) {
                    jint type = device->callMethod<jint>("getType");
                    if (!isSupported(type)) {
                        continue;
                    }
                    QString name = device->callObjectMethod("getProductName",
                                                 "()Ljava/lang/CharSequence;")
                                           .toString();
                    if (type == 2 && fakeBluetoothSpeaker()) {
                        // The speaker has the name of the phone, like the earpiece
                        name += QStringLiteral(" speaker");
                    }
                    auto channelCounts = device->callMethod<QJniArray<jint>>("getChannelCounts");
                    // An empty list means "any channel count" (no
                    // max_element on an empty range: undefined behavior)
                    int channelCount = channelCounts.isEmpty()
                            ? 2
                            : *std::max_element(channelCounts.begin(), channelCounts.end());
                    auto sampleRates = device->callMethod<QJniArray<jint>>("getSampleRates");
                    // An empty list means "any rate": use the native one.
                    // Otherwise prefer 48 kHz, then 44.1 kHz, as the first
                    // entry of the list may be any rate (e.g. 8 kHz).
                    int sampleRate = nativeSampleRate;
                    if (!sampleRates.isEmpty()) {
                        sampleRate = *sampleRates.cbegin();
                        for (const int preferred : {nativeSampleRate, 48000, 44100}) {
                            if (std::find(sampleRates.begin(), sampleRates.end(), preferred) !=
                                    sampleRates.end()) {
                                sampleRate = preferred;
                                break;
                            }
                        }
                    }
                    // The Android id: the stream of this device is opened on
                    // it (without it Android chose the output by itself). The
                    // built-in speaker keeps Android's choice (0): "the phone
                    // output" follows wired or Bluetooth headphones when they
                    // connect, as before.
                    const jint id = type == 2 && !fakeBluetoothSpeaker() // TYPE_BUILTIN_SPEAKER
                            ? 0
                            : device->callMethod<jint>("getId");
                    qDebug() << "audioManager - Type:" << type
                             << "- Id:" << id
                             << "- Name:" << name
                             << "- ChannelCount:" << channelCount
                             << "- SampleRate:" << sampleRate;
                    if (direction == PaOboe_Direction::Output && isBluetoothOutputType(type)) {
                        bluetoothOutputNames().insert(name);
                    }
                    PaOboe_RegisterDeviceWithId(name.toStdString().c_str(),
                            id,
                            direction,
                            channelCount,
                            sampleRate);
                }
            };

            auto inputDevices =
                    audioManager.callMethod<QJniArray<QJniObject>>("getDevices",
                            "(I)[Landroid/media/AudioDeviceInfo;",
                            GET_DEVICES_INPUTS);
            qDebug() << "audioManager inputDevices:" << inputDevices.size();
            parse(PaOboe_Direction::Input, inputDevices);

            auto outputDevices =
                    audioManager.callMethod<QJniArray<QJniObject>>("getDevices",
                            "(I)[Landroid/media/AudioDeviceInfo;",
                            GET_DEVICES_OUTPUTS);
            qDebug() << "audioManager outputDevices:" << outputDevices.size();
            parse(PaOboe_Direction::Output, outputDevices);

            QJniObject PROPERTY_OUTPUT_FRAMES_PER_BUFFER =
                    QJniObject::getStaticField<jstring>(
                            "android/media/AudioManager",
                            "PROPERTY_OUTPUT_FRAMES_PER_BUFFER");
            auto outputFramePerBuffer =
                    audioManager
                            .callMethod<jstring>("getProperty",
                                    "(Ljava/lang/String;)Ljava/lang/String;",
                                    PROPERTY_OUTPUT_FRAMES_PER_BUFFER)
                            .toString()
                            .toUInt();
            qDebug() << "audioManager outputFramePerBuffer:" << outputFramePerBuffer;
            PaOboe_SetNativeBufferSize(outputFramePerBuffer);
        };
        queryAudioManager();
        QJniEnvironment().checkAndClearExceptions();
        PaOboe_SetNumberOfBuffers(2);

#endif
        err = Pa_Initialize();
        m_paInitialized = true;
    }
    if (err != paNoError) {
        qDebug() << "Error:" << Pa_GetErrorText(err);
        m_paInitialized = false;
        return;
    }

    int iNumDevices = Pa_GetDeviceCount();
    if (iNumDevices < 0) {
        qDebug() << "ERROR: Pa_CountDevices returned" << Pa_GetErrorText(iNumDevices);
        return;
    } else if (iNumDevices == 0) {
        qWarning() << "Pa_CountDevices returned no devices!";
    } else {
        qDebug() << "Pa_CountDevices found" << iNumDevices << "devices";
    }
    qDebug() << "Pa_GetHostApiCount returns" << Pa_GetHostApiCount();

    // PaDeviceInfo structs have a PaHostApiIndex member, but PortAudio
    // unfortunately provides no good way to associate this with a persistent,
    // unique identifier for the API. So, build a QHash to do that and pass
    // it to the SoundDevicePortAudio constructor.
    QHash<PaHostApiIndex, PaHostApiTypeId> paApiIndexToTypeId;
    for (PaHostApiIndex i = 0; i < Pa_GetHostApiCount(); i++) {
        const PaHostApiInfo* api = Pa_GetHostApiInfo(i);
        if (api && QString(api->name) != "skeleton implementation") {
            paApiIndexToTypeId.insert(i, api->type);
        }
    }

    const PaDeviceInfo* deviceInfo;
    for (int i = 0; i < iNumDevices; i++) {
        deviceInfo = Pa_GetDeviceInfo(i);
        qDebug() << "Pa_GetDeviceInfo on" << i << deviceInfo;
        if (!deviceInfo) {
            continue;
        }
        /* deviceInfo fields for quick reference:
            int     structVersion
            const char *    name
            PaHostApiIndex  hostApi
            int     maxInputChannels
            int     maxOutputChannels
            PaTime  defaultLowInputLatency
            PaTime  defaultLowOutputLatency
            PaTime  defaultHighInputLatency
            PaTime  defaultHighOutputLatency
            double  defaultSampleRate
         */
        const auto deviceTypeId = paApiIndexToTypeId.value(deviceInfo->hostApi);
        auto currentDevice = SoundDevicePointer(new SoundDevicePortAudio(
                m_pConfig, this, deviceInfo, deviceTypeId, i));
        m_devices.push_back(currentDevice);
        if (!strcmp(Pa_GetHostApiInfo(deviceInfo->hostApi)->name,
                    MIXXX_PORTAUDIO_JACK_STRING)) {
            m_jackSampleRate = static_cast<mixxx::audio::SampleRate::value_t>(
                    deviceInfo->defaultSampleRate);
        }
    }
}

void SoundManager::queryDevicesMixxx() {
    auto currentDevice = SoundDevicePointer(new SoundDeviceNetwork(
            m_pConfig, this, m_pNetworkStream));
    m_devices.append(currentDevice);
}

SoundDeviceStatus SoundManager::setupDevices() {
#ifdef __ANDROID__
    bool bluetooth = false;
    const SoundManagerConfig config = effectiveConfig(m_config, &bluetooth);
    SoundDeviceStatus status = setupDevicesWith(config);
    if (status != SoundDeviceStatus::Ok && bluetooth) {
        // Never leave the DJ without sound because of the speaker: back to the
        // configured outputs until the Bluetooth devices or the switch change
        qWarning() << "Audio: the main output could not be opened on the Bluetooth"
                   << "speaker - using the configured outputs";
        m_bluetoothFailed = true;
        status = setupDevicesWith(m_config);
    }
    if (!m_pBluetoothActive->toBool()) {
        updateBluetoothDelay(false);
    }
    return status;
#else
    return setupDevicesWith(m_config);
#endif
}

SoundDeviceStatus SoundManager::setupDevicesWith(const SoundManagerConfig& config) {
    // NOTE(rryan): Big warning: This function is concurrent with calls to
    // pushBuffer and onDeviceOutputCallback until closeDevices() below.

    qDebug() << "SoundManager::setupDevices()";
    m_pControlObjectSoundStatusCO->set(SOUNDMANAGER_CONNECTING);
    SoundDeviceStatus status = SoundDeviceStatus::Ok;
    // NOTE(rryan): Do not clear m_pClkRefDevice here. If we didn't touch the
    // SoundDevice that is the clock reference, then it is safe to leave it as
    // it was. Clearing it causes the engine to stop being processed which
    // results in a stuttering noise (sometimes a loud buzz noise at low
    // latencies) when changing devices.
    //m_pClkRefDevice = NULL;
    m_pErrorDevice.clear();
    int outputDevicesOpened = 0;
    int inputDevicesOpened = 0;

    // NOTE(rryan): Documenting for future people touching this class. If you
    // would like to remove the fact that we close all the devices first and
    // then re-open them, I'm with you! The problem is that SoundDevicePortAudio
    // and SoundManager are not thread safe and the way that mutual exclusion
    // between the Qt main thread and the PortAudio callback thread is achieved
    // is that we shut off the PortAudio callbacks for all devices by closing
    // every device first. We then update all the SoundDevice settings
    // (configured AudioInputs/AudioOutputs) and then we re-open them.
    //
    // If you want to solve this issue, you should start by separating the PA
    // callback from the logic in SoundDevicePortAudio. They should communicate
    // via message passing over a request/response FIFO.

    // Instead of clearing m_pClkRefDevice and then assigning it directly,
    // compute the new one then atomically hand off below.
    SoundDevicePointer pNewMainClockRef;

    m_audioLatencyOverloadCount.set(0);

    // load with all configured devices.
    // all found devices are removed below
    QSet<SoundDeviceId> devicesNotFound = config.getDevices();

    // pair is isInput, isOutput
    QVector<DeviceMode> toOpen;
    bool haveOutput = false;
    // loop over all available devices
    for (const auto& pDevice : std::as_const(m_devices)) {
        DeviceMode mode = {pDevice, false, false};
        pDevice->clearInputs();
        pDevice->clearOutputs();
        m_pErrorDevice = pDevice;
        auto inputs = config.getInputs().values(pDevice->getDeviceId());
#ifdef __ANDROID__
        if (!inputs.isEmpty() && !recordingAllowed()) {
            // Without the permission the stream of the input cannot be opened,
            // and the output would fail with it: play without the input
            qWarning() << "RECORD_AUDIO not granted: the inputs of"
                       << pDevice->getDisplayName() << "stay closed";
            inputs.clear();
            devicesNotFound.remove(pDevice->getDeviceId());
        }
#endif
        for (const auto& in : std::as_const(inputs)) {
            mode.isInput = true;
            // TODO(bkgood) look into allocating this with the frames per
            // buffer value from SMConfig
            AudioInputBuffer aib(in, SampleUtil::alloc(kMaxEngineSamples));
            status = pDevice->addInput(aib);
            if (status != SoundDeviceStatus::Ok) {
                SampleUtil::free(aib.getBuffer());
                goto closeAndError;
            }

            m_inputBuffers.append(aib.getBuffer());

            // Check if any AudioDestination is registered for this AudioInput
            // and call the onInputConnected method.
            for (auto it = m_registeredDestinations.find(in);
                    it != m_registeredDestinations.end() && it.key() == in;
                    ++it) {
                it.value()->onInputConfigured(in);
                m_pEngineMixer->onInputConnected(in);
            }
        }
        QList<AudioOutput> outputs =
                config.getOutputs().values(pDevice->getDeviceId());

        // Statically connect the Network Device to the Sidechain
        if (pDevice->getDeviceId().name == kNetworkDeviceInternalName) {
            AudioOutput out(AudioPathType::RecordBroadcast,
                    0,
                    mixxx::audio::ChannelCount::stereo(),
                    0);
            outputs.append(out);
            if (config.getForceNetworkClock() && !jackApiUsed()) {
                pNewMainClockRef = pDevice;
            }
        }

        for (const auto& out : std::as_const(outputs)) {
            mode.isOutput = true;
            if (pDevice->getDeviceId().name != kNetworkDeviceInternalName) {
                haveOutput = true;
            }
            // following keeps us from asking for a channel buffer EngineMixer
            // doesn't have -- bkgood
            const CSAMPLE* pBuffer = m_registeredSources.value(out)->buffer(out).data();
            if (pBuffer == nullptr) {
                qDebug() << "AudioSource returned null for" << out.getString();
                continue;
            }

            AudioOutputBuffer aob(out, pBuffer);
            status = pDevice->addOutput(aob);
            if (status != SoundDeviceStatus::Ok) {
                goto closeAndError;
            }

            if (!config.getForceNetworkClock() || jackApiUsed()) {
                if (out.getType() == AudioPathType::Main) {
                    pNewMainClockRef = pDevice;
                } else if ((out.getType() == AudioPathType::Deck ||
                                   out.getType() == AudioPathType::Bus) &&
                        !pNewMainClockRef) {
                    pNewMainClockRef = pDevice;
                }
            }

            // Check if any AudioSource is registered for this AudioOutput and
            // call the onOutputConnected method.
            for (auto it = m_registeredSources.find(out);
                    it != m_registeredSources.end() && it.key() == out;
                    ++it) {
                it.value()->onOutputConnected(out);
            }
        }

        if (mode.isInput || mode.isOutput) {
            pDevice->setSampleRate(config.getSampleRate());
            pDevice->setConfigFramesPerBuffer(config.getFramesPerBuffer());
            toOpen.append(mode);
        }
    }

#ifdef __ANDROID__
    // Main on a Bluetooth speaker: the engine follows the clock of the other
    // output (the DJ controller with the headphones), not the bursts of the
    // Bluetooth stream, which follows with its own FIFO (burst mode)
    if (pNewMainClockRef && isBluetoothOutput(pNewMainClockRef->getDeviceId().name)) {
        for (const auto& mode : std::as_const(toOpen)) {
            const QString& name = mode.pDevice->getDeviceId().name;
            if (mode.isOutput && mode.pDevice != pNewMainClockRef &&
                    name != kNetworkDeviceInternalName && !isBluetoothOutput(name)) {
                pNewMainClockRef = mode.pDevice;
                break;
            }
        }
    }
#endif

    for (const auto& mode: toOpen) {
        SoundDevicePointer pDevice = mode.pDevice;
        m_pErrorDevice = pDevice;

        // If we have not yet set a clock source then we use the first
        // output pDevice
        if (pNewMainClockRef.isNull() &&
                (!haveOutput || mode.isOutput)) {
            pNewMainClockRef = pDevice;
            qWarning() << "Output sound device clock reference not set! Using"
                       << pDevice->getDisplayName();
        }

        int syncBuffers = config.getSyncBuffers();
        // If we are in safe mode and using experimental polling support, use
        // the default of 2 sync buffers instead.
        if (CmdlineArgs::Instance().getSafeMode() && syncBuffers == 0) {
            syncBuffers = 2;
        }
        status = pDevice->open(pNewMainClockRef == pDevice, syncBuffers);
        if (status != SoundDeviceStatus::Ok) {
            goto closeAndError;
        }
        devicesNotFound.remove(pDevice->getDeviceId());
        if (mode.isOutput) {
            ++outputDevicesOpened;
        }
        if (mode.isInput) {
            ++inputDevicesOpened;
        }
    }

#ifdef __ANDROID__
    {
        // Is the main playing on a Bluetooth output?
        SoundDevicePointer pBluetoothMain;
        for (const auto& mode : std::as_const(toOpen)) {
            if (!mode.isOutput || !isBluetoothOutput(mode.pDevice->getDeviceId().name)) {
                continue;
            }
            const auto outputs = config.getOutputs().values(mode.pDevice->getDeviceId());
            for (const auto& out : outputs) {
                if (out.getType() == AudioPathType::Main) {
                    pBluetoothMain = mode.pDevice;
                }
            }
        }
        m_pBluetoothMainDevice = pBluetoothMain;
        m_pBluetoothClockDevice = pBluetoothMain && pNewMainClockRef != pBluetoothMain
                ? pNewMainClockRef
                : SoundDevicePointer();
        setBluetoothActive(!pBluetoothMain.isNull());
        updateBluetoothDelay(!pBluetoothMain.isNull());
        if (pBluetoothMain) {
            qInfo() << "Main output on the Bluetooth speaker"
                    << pBluetoothMain->getDisplayName() << "- headphones delayed by"
                    << m_pBluetoothDelay->get() << "ms";
            // The timestamps of a stream are valid once it has played a while
            m_bluetoothMeasureCount = 0;
            m_bluetoothDelays.clear();
            QTimer::singleShot(std::chrono::seconds(3), this, [this]() {
                measureBluetoothLatency();
            });
        }
    }
#endif

    if (pNewMainClockRef) {
        qDebug() << "Using" << pNewMainClockRef->getDisplayName()
                 << "as output sound device clock reference";
    } else {
        qWarning() << "No output devices opened, no clock reference device set";
    }

    qDebug() << outputDevicesOpened << "output sound devices opened";
    qDebug() << inputDevicesOpened << "input sound devices opened";
    for (const auto& device : std::as_const(devicesNotFound)) {
        qWarning() << device << "not found";
    }

    m_pControlObjectSoundStatusCO->set(
            outputDevicesOpened > 0 ?
                    SOUNDMANAGER_CONNECTED : SOUNDMANAGER_DISCONNECTED);

    // returns OK if we were able to open all the devices the user wanted
    if (devicesNotFound.isEmpty()) {
        emit devicesSetup();
        return SoundDeviceStatus::Ok;
    }
    m_pErrorDevice = SoundDevicePointer(
            new SoundDeviceNotFound(devicesNotFound.constBegin()->name));
    return SoundDeviceStatus::ErrorDeviceCount;

closeAndError:
    const bool sleepAfterClosing = false;
    closeDevices(sleepAfterClosing);
#ifdef __ANDROID__
    m_pBluetoothMainDevice.clear();
    m_pBluetoothClockDevice.clear();
    setBluetoothActive(false);
#endif
    return status;
}

SoundDevicePointer SoundManager::getErrorDevice() const {
    return m_pErrorDevice;
}

QString SoundManager::getErrorDeviceName() const {
    SoundDevicePointer pDevice = getErrorDevice();
    if (pDevice) {
        return pDevice->getDisplayName();
    }
    return tr("a device");
}

QString SoundManager::getLastErrorMessage(SoundDeviceStatus status) const {
    QString error;
    QString deviceName(tr("a device"));
    QString detailedError(tr("An unknown error occurred"));
    SoundDevicePointer pDevice = getErrorDevice();
    if (pDevice) {
        deviceName = pDevice->getDisplayName();
        detailedError = pDevice->getError();
    }
    switch (status) {
    case SoundDeviceStatus::ErrorDuplicateOutputChannel:
        error = tr("Two outputs cannot share channels on \"%1\"").arg(deviceName);
        break;
    default:
        error = tr("Error opening \"%1\"").arg(deviceName) + "\n" + detailedError;
        break;
    }
    return error;
}

void SoundManager::setBluetoothActive(bool active) {
    if (active == m_pBluetoothActive->toBool()) {
        return;
    }
    // The MASTER LEVEL of a DJ controller works on its own sound card: on the
    // Bluetooth speaker the main volume is [Master],gain (Dashboard, Audio). It holds
    // only there: back on the controller the main is whole again, and a speaker that
    // drops for a moment comes back as loud as it was
    if (active) {
        ControlObject::set(kMainGainKey, m_bluetoothMainGain);
    } else {
        m_bluetoothMainGain = ControlObject::get(kMainGainKey);
        ControlObject::set(kMainGainKey, 1.0);
    }
    m_pBluetoothActive->set(active ? 1 : 0);
}

SoundManagerConfig SoundManager::getConfig() const {
    return m_config;
}

void SoundManager::closeActiveConfig(bool async) {
    // Close open devices. After this call we will not get any more
    // onDeviceOutputCallback() or pushBuffer() calls because all the
    // SoundDevices are closed. closeDevices() blocks and can take a while.
    const bool sleepAfterClosing = true;
    closeDevices(sleepAfterClosing, async);
}

SoundDeviceStatus SoundManager::setConfig(const SoundManagerConfig& config, bool persist) {
    SoundDeviceStatus status = SoundDeviceStatus::Ok;
    m_config = config;
    checkConfig();

    closeActiveConfig();

    status = setupDevices();
    if (status == SoundDeviceStatus::Ok && persist) {
        m_config.writeToDisk();
        m_userConfig = m_config;
        ++m_userConfigSaves;
        m_inFallback = false;
    }
    return status;
}

void SoundManager::checkAudioHealth() {
#ifdef __ANDROID__
    // The main volume on the speaker is kept for the next start. Looked at here and not at
    // every change: a mapped knob moves it in many small steps
    if (m_pBluetoothActive->toBool()) {
        const double gain = ControlObject::get(kMainGainKey);
        if (gain != m_bluetoothMainGain) {
            m_bluetoothMainGain = gain;
            saveBluetoothSettings();
        }
    }
#endif
    bool anyOpen = false;
    bool dead = false;
    for (const auto& pDevice : std::as_const(m_devices)) {
        if (pDevice->isOpen()) {
            anyOpen = true;
            if (!pDevice->isStreamAlive()) {
                dead = true;
            }
        }
    }
    // The stream may claim to be active while nothing is delivered (the
    // system stopped the track): compare the callbacks with the expected rate
    const auto nowCb = std::chrono::steady_clock::now();
    const quint32 callbacks = mixxx::AudioCallbackStats::callbacksTotal();
    const qint64 budgetNs = mixxx::AudioCallbackStats::budgetNs();
    if (anyOpen && !dead && budgetNs > 0 && m_lastCbCheck.time_since_epoch().count() != 0) {
        const qint64 elapsedNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                nowCb - m_lastCbCheck)
                                         .count();
        const double expected = static_cast<double>(elapsedNs) / budgetNs;
        const double seen = static_cast<double>(callbacks - m_lastCbTotal);
        if (expected >= 20 && (seen < expected * 0.3 || seen > expected * 4)) {
            if (++m_stalledChecks >= 2) {
                qWarning() << "Audio: callbacks" << seen << "in" << expected
                           << "expected periods - stream stalled";
                dead = true;
            }
        } else {
            m_stalledChecks = 0;
        }
    } else {
        m_stalledChecks = 0;
    }
    m_lastCbCheck = nowCb;
    m_lastCbTotal = callbacks;
    const bool lost = dead || (m_wasOutputOpen && !anyOpen);
    if (anyOpen && !dead) {
        m_wasOutputOpen = true;
    }

    // Leaving the fallback output is driven by checkAudioDeviceChanges()
    if (!lost) {
        return;
    }
    // At most one attempt every 3 s
    const auto now = std::chrono::steady_clock::now();
    if (m_lastRecovery.time_since_epoch().count() != 0 &&
            now - m_lastRecovery < std::chrono::seconds(3)) {
        return;
    }
    qWarning() << "Audio output lost - rescanning the devices";
    m_reopenRetries = 0;
    reopenDevices();
}

void SoundManager::reopenDevices() {
    if (m_reopening) {
        // A nested event loop of the pass in progress fired the watchdog again
        qWarning() << "Audio: reopening already in progress";
        return;
    }
    m_reopening = true;
    struct ReopeningDone {
        bool& flag;
        ~ReopeningDone() {
            flag = false;
        }
    } reopeningDone{m_reopening};
    m_lastRecovery = std::chrono::steady_clock::now();

    // Fresh device list: the unplugged device disappears, a replugged one shows up
    clearDeviceList(false);
    queryDevices();
#ifdef __ANDROID__
    remapDevicesByName(&m_userConfig, m_devices);
    m_audioDeviceList = audioDeviceList();
#endif

    // Is the user's own device available?
    const QSet<SoundDeviceId> wanted = m_userConfig.getDevices();
    bool userDeviceBack = !wanted.isEmpty();
    for (const SoundDeviceId& id : wanted) {
        bool found = false;
        for (const auto& pDevice : std::as_const(m_devices)) {
            if (pDevice->getDeviceId() == id) {
                found = true;
                break;
            }
        }
        userDeviceBack = userDeviceBack && found;
    }

    if (userDeviceBack) {
        qWarning() << "Audio: opening the configured device";
        const SoundDeviceStatus status = setConfig(m_userConfig, false);
        if (status == SoundDeviceStatus::Ok) {
            m_inFallback = false;
            m_wasOutputOpen = true;
            m_reopenRetries = 0;
            return;
        }
        // A replugged USB device may need a moment before it can be opened. After the
        // first quick tries it is tried again at longer and longer intervals: every try
        // stops the default output for a moment, but giving up would leave the music
        // on the phone speaker until the next replug
        constexpr int kRetryMillis[] = {1500, 1500, 1500, 5000, 10000, 20000, 40000, 60000};
        if (m_reopenRetries < static_cast<int>(std::size(kRetryMillis))) {
            const int retryMillis = kRetryMillis[m_reopenRetries];
            ++m_reopenRetries;
            QTimer::singleShot(std::chrono::milliseconds(retryMillis), this, [this]() {
                if (m_inFallback) {
                    reopenDevices();
                }
            });
        }
    }
    // The configured device is gone: play on the default (built-in) output
    // until it is back, without touching the saved configuration
    SoundManagerConfig fallback = m_userConfig;
    fallback.loadDefaults(this, SoundManagerConfig::DEVICES);
    qWarning() << "Audio: configured device missing, using the default output";
    const SoundDeviceStatus status = setConfig(fallback, false);
    m_inFallback = true;
    m_wasOutputOpen = status == SoundDeviceStatus::Ok;
}

bool SoundManager::isBluetoothOutput(const QString& name) {
#ifdef __ANDROID__
    return bluetoothOutputNames().contains(name);
#else
    Q_UNUSED(name);
    return false;
#endif
}

QString SoundManager::bluetoothOutputName() const {
#ifdef __ANDROID__
    // From Android's list: also a speaker that connected after the last scan
    const QStringList lines = bluetoothOutputLines(audioDeviceList());
    if (!lines.isEmpty()) {
        return lines.first().section(QChar('|'), 2, 2);
    }
#endif
    return QString();
}

SoundDevicePointer SoundManager::bluetoothOutputDevice(const QString& api) const {
#ifdef __ANDROID__
    for (const auto& pDevice : m_devices) {
        if ((api.isEmpty() || pDevice->getHostAPI() == api) &&
                pDevice->getNumOutputChannels() >= 2 &&
                isBluetoothOutput(pDevice->getDeviceId().name)) {
            return pDevice;
        }
    }
#else
    Q_UNUSED(api);
#endif
    return SoundDevicePointer();
}

SoundManagerConfig SoundManager::effectiveConfig(
        const SoundManagerConfig& config, bool* pBluetooth) const {
    *pBluetooth = false;
#ifdef __ANDROID__
    if (!m_pBluetoothMain->toBool() || m_bluetoothFailed) {
        return config;
    }
    const SoundDevicePointer pSpeaker = bluetoothOutputDevice(config.getAPI());
    if (!pSpeaker) {
        return config;
    }
    // The main goes to the speaker, everything else (headphones on the DJ
    // controller, booth, ...) stays where it is; the speaker plays only the main
    SoundManagerConfig result = config;
    result.clearOutputs();
    const auto outputs = config.getOutputs();
    for (auto it = outputs.constBegin(); it != outputs.constEnd(); ++it) {
        if (it.value().getType() == AudioPathType::Main || it.key() == pSpeaker->getDeviceId()) {
            continue;
        }
        result.addOutput(it.key(), it.value());
    }
    result.addOutput(pSpeaker->getDeviceId(),
            AudioOutput(AudioPathType::Main, 0, mixxx::audio::ChannelCount::stereo(), 0));
    *pBluetooth = true;
    return result;
#else
    return config;
#endif
}

void SoundManager::updateBluetoothDelay(bool active) {
#ifdef __ANDROID__
    if (active) {
        if (!m_pBluetoothDelayApplied->toBool()) {
            m_pHeadDelayNormal->set(m_pHeadDelay->get());
            m_pBluetoothDelayApplied->set(1);
        }
        m_pHeadDelay->set(m_pBluetoothDelay->get());
        VisualPlayPosition::setOutputDelaySecs(m_pBluetoothDelay->get() / 1000);
        saveBluetoothSettings();
    } else {
        if (m_pBluetoothDelayApplied->toBool()) {
            m_pHeadDelay->set(m_pHeadDelayNormal->get());
            m_pBluetoothDelayApplied->set(0);
            saveBluetoothSettings();
        }
        VisualPlayPosition::setOutputDelaySecs(0);
    }
#else
    Q_UNUSED(active);
#endif
}

void SoundManager::measureBluetoothLatency() {
#ifdef __ANDROID__
    if (!m_pBluetoothMainDevice || !m_pBluetoothMainDevice->isOpen()) {
        return;
    }
    ++m_bluetoothMeasureCount;
    const double speaker = m_pBluetoothMainDevice->measuredOutputLatencyMs();
    if (speaker < 0) {
        if (m_bluetoothMeasureCount < 12) {
            QTimer::singleShot(std::chrono::seconds(2), this, [this]() {
                measureBluetoothLatency();
            });
        } else {
            qWarning() << "Bluetooth speaker: no timestamps, headphone delay left at"
                       << m_pBluetoothDelay->get() << "ms";
        }
        return;
    }
    double headphones = m_pBluetoothClockDevice && m_pBluetoothClockDevice->isOpen()
            ? m_pBluetoothClockDevice->measuredOutputLatencyMs()
            : 0;
    if (headphones < 0) {
        headphones = 0;
    }
    const double fifo = m_pBluetoothMainDevice->fifoLatencyMs();
    // The timestamps jitter by tens of ms: the median of the measurements
    m_bluetoothDelays.append(speaker + fifo - headphones);
    QList<double> sorted = m_bluetoothDelays;
    std::sort(sorted.begin(), sorted.end());
    const double median = sorted.size() % 2
            ? sorted[sorted.size() / 2]
            : (sorted[sorted.size() / 2 - 1] + sorted[sorted.size() / 2]) / 2;
    // The maximum of the headphone delay control is 500 ms
    const double delay = std::round(std::clamp(median, 0.0, 500.0));
    m_pBluetoothLatency->set(delay);
    qInfo() << "Bluetooth speaker latency" << speaker << "ms + buffer" << fifo
            << "ms, headphones" << headphones << "ms: the speaker is"
            << speaker + fifo - headphones << "ms late, median of"
            << m_bluetoothDelays.size() << delay << "ms"
            << (m_pBluetoothDelayAuto->toBool() ? "(applied)" : "(manual delay kept)");
    // Each change of the headphone delay jumps in the headphones: not for a
    // few ms
    if (m_pBluetoothDelayAuto->toBool() && std::abs(delay - m_pBluetoothDelay->get()) >= 5) {
        m_pBluetoothDelay->set(delay);
        m_pHeadDelay->set(delay);
        VisualPlayPosition::setOutputDelaySecs(delay / 1000);
        saveBluetoothSettings();
    }
    // Five measurements over ~40 s
    if (m_bluetoothDelays.size() < 5) {
        QTimer::singleShot(std::chrono::seconds(8), this, [this]() {
            measureBluetoothLatency();
        });
    }
#endif
}

void SoundManager::saveBluetoothSettings() {
#ifdef __ANDROID__
    const ControlObject* const controls[] = {m_pBluetoothMain.get(),
            m_pBluetoothDelayAuto.get(),
            m_pBluetoothDelay.get(),
            m_pHeadDelayNormal.get(),
            m_pBluetoothDelayApplied.get()};
    for (const ControlObject* pControl : controls) {
        m_pConfig->set(pControl->getKey(), ConfigValue(QString::number(pControl->get())));
    }
    m_pConfig->setValue(kBluetoothMainGainKey, m_bluetoothMainGain);
    m_pConfig->set(ConfigKey(QStringLiteral("[Master]"), QStringLiteral("headDelay")),
            ConfigValue(QString::number(m_pHeadDelay->get())));
    m_pConfig->save();
#endif
}

void SoundManager::slotBluetoothMainChanged(double value) {
#ifdef __ANDROID__
    qInfo() << "Audio: main on the Bluetooth speaker" << (value > 0 ? "on" : "off");
    saveBluetoothSettings();
    m_bluetoothFailed = false;
    m_reopenRetries = 0;
    reopenDevices();
#else
    Q_UNUSED(value);
#endif
}

void SoundManager::checkAudioDeviceChanges() {
#ifdef __ANDROID__
    const int generation = audioDeviceGeneration();
    const auto now = std::chrono::steady_clock::now();
    if (generation != m_audioDeviceGeneration) {
        m_audioDeviceGeneration = generation;
        m_audioDeviceChangedAt = now;
        m_audioDeviceChangePending = true;
        return;
    }
    if (!m_audioDeviceChangePending || now - m_audioDeviceChangedAt < kAudioDeviceSettleTime) {
        return;
    }
    m_audioDeviceChangePending = false;

    // Only the devices in use or configured matter: other devices coming
    // and going must not interrupt the audio
    QSet<QString> names;
    for (const SoundDeviceId& id : m_userConfig.getDevices()) {
        names.insert(id.name);
    }
    for (const SoundDeviceId& id : m_config.getDevices()) {
        names.insert(id.name);
    }
    const QString list = audioDeviceList();
    bool changed = filterAudioDeviceList(list, names) !=
            filterAudioDeviceList(m_audioDeviceList, names);
    const QStringList bluetoothLines = bluetoothOutputLines(list);
    const bool bluetoothChanged = bluetoothLines != bluetoothOutputLines(m_audioDeviceList);
    m_audioDeviceList = list;
    m_pBluetoothAvailable->set(bluetoothLines.isEmpty() ? 0 : 1);
    if (bluetoothChanged && m_pBluetoothMain->toBool()) {
        // The main moves to the speaker that connected, or back
        qInfo() << "Audio: Bluetooth output connected or disconnected"
                << "with the main on the Bluetooth speaker";
        m_bluetoothFailed = false;
        changed = true;
    }
    if (!changed) {
        return;
    }
    qInfo() << "Audio: configured device unplugged, replugged or re-enumerated"
            << "- reopening the sound devices";
    m_reopenRetries = 0;
    reopenDevices();
#endif
}

void SoundManager::checkConfig() {
    if (!m_config.checkAPI()) {
        m_config.setAPI(SoundManagerConfig::kDefaultAPI);
        m_config.loadDefaults(this, SoundManagerConfig::API | SoundManagerConfig::DEVICES);
    }
    if (!m_config.checkSampleRate(*this)) {
        m_config.setSampleRate(SoundManagerConfig::kFallbackSampleRate);
        m_config.loadDefaults(this, SoundManagerConfig::OTHER);
    }

    // Even if we have a two-deck skin, if someone has configured a deck > 2
    // then the configuration needs to know about that extra deck.
    m_config.setCorrectDeckCount(getConfiguredDeckCount());
    // latency checks itself for validity on SMConfig::setLatency()
}

void SoundManager::onDeviceOutputCallback(const SINT iFramesPerBuffer) {
    // Produce a block of samples for output. EngineMixer expects stereo
    // samples so multiply iFramesPerBuffer by 2.
    m_pEngineMixer->process(iFramesPerBuffer * 2);
}

void SoundManager::pushInputBuffers(const QList<AudioInputBuffer>& inputs,
                                    const SINT iFramesPerBuffer) {
   for (QList<AudioInputBuffer>::ConstIterator i = inputs.begin(),
                 e = inputs.end(); i != e; ++i) {
        const AudioInputBuffer& in = *i;
        CSAMPLE* pInputBuffer = in.getBuffer();
        for (auto it = m_registeredDestinations.constFind(in);
             it != m_registeredDestinations.constEnd() && it.key() == in; ++it) {
            it.value()->receiveBuffer(in, pInputBuffer, iFramesPerBuffer);
        }
    }
}

void SoundManager::writeProcess(SINT framesPerBuffer) const {
    for (const auto& pDevice: m_devices) {
        if (pDevice) {
            pDevice->writeProcess(framesPerBuffer);
        }
    }
}

void SoundManager::readProcess(SINT framesPerBuffer) const {
    for (const auto& pDevice: m_devices) {
        if (pDevice) {
            pDevice->readProcess(framesPerBuffer);
        }
    }
}

void SoundManager::registerOutput(const AudioOutput& output, AudioSource* src) {
    VERIFY_OR_DEBUG_ASSERT(!m_registeredSources.contains(output)) {
        return;
    }
    m_registeredSources.insert(output, src);
    emit outputRegistered(output, src);
}

void SoundManager::registerInput(const AudioInput& input, AudioDestination* dest) {
    // Vinyl control inputs are registered twice, once for timecode and once for
    // passthrough, each with different outputs. So unlike outputs, do not assert
    // that the input has not been registered yet.
    m_registeredDestinations.insert(input, dest);

    emit inputRegistered(input, dest);
}

QList<AudioOutput> SoundManager::registeredOutputs() const {
    return m_registeredSources.keys();
}

QList<AudioInput> SoundManager::registeredInputs() const {
    return m_registeredDestinations.keys();
}

void SoundManager::setJACKName() const {
#ifdef Q_OS_LINUX
    typedef PaError (*SetJackClientName)(const char *name);
    QLibrary portaudio("libportaudio.so.2");
    if (portaudio.load()) {
        SetJackClientName func(
            reinterpret_cast<SetJackClientName>(
                portaudio.resolve("PaJack_SetClientName")));
        if (func) {
            // PortAudio does not make a copy of the string we provide it so we
            // need to make sure it will last forever so we intentionally leak
            // this string.
            char* jackNameCopy = strdup(VersionStore::applicationName().toLocal8Bit().constData());
            if (!func(jackNameCopy)) {
                qDebug() << "JACK client name set";
            }
        } else {
            qWarning() << "failed to resolve JACK name method";
        }
    } else {
        qWarning() << "failed to load portaudio for JACK rename";
    }
#endif
}

void SoundManager::setConfiguredDeckCount(int count) {
    if (getConfiguredDeckCount() == count) {
        // Unchanged
        return;
    }
    m_config.setDeckCount(count);
    checkConfig();
    // The configuration in use may be a fallback (the controller is gone,
    // the phone speaker plays): what goes to disk is the one the user chose
    m_userConfig.setDeckCount(count);
    m_userConfig.writeToDisk();
}

int SoundManager::getConfiguredDeckCount() const {
    return m_config.getDeckCount();
}

void SoundManager::processUnderflowHappened(SINT framesPerBuffer) {
    if (m_underflowUpdateCount == 0) {
        if (atomicLoadRelaxed(m_underflowHappened)) {
            m_audioLatencyOverload.set(1.0);
            m_audioLatencyOverloadCount.set(
                    m_audioLatencyOverloadCount.get() + 1);
            m_underflowUpdateCount = CPU_OVERLOAD_DURATION *
                    m_config.getSampleRate() / framesPerBuffer / 1000;

            m_underflowHappened = 0; // resetting here is not thread safe,
                                     // but that is OK, because we count only
                                     // 1 underflow each 500 ms
        } else {
            m_audioLatencyOverload.set(0.0);
        }
    } else {
        --m_underflowUpdateCount;
    }
}
