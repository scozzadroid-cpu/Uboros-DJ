#include "recording/androidrecordingremote.h"

#ifdef __ANDROID__

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJniEnvironment>
#include <QJniObject>
#include <QStorageInfo>
#include <QtDebug>

#include "control/controlproxy.h"
#include "moc_androidrecordingremote.cpp"
#include "recording/defs_recording.h"

namespace {

constexpr const char* kRecordControlClass = "org/mixxx/RecordControl";
const QString kDefaultDirectory = QStringLiteral("/storage/emulated/0/Music/UborosDJ/Recordings");
// Do not start below this (an MP3 320 takes ~2.4 MB per minute, a WAV ~11)
constexpr qint64 kMinFreeBytes = 500LL * 1024 * 1024;
// Commands sent with adb while filming: half a second is soon enough
constexpr int kPollMillis = 500;

QString clockNow() {
    return QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"));
}

} // namespace

AndroidRecordingRemote::AndroidRecordingRemote(UserSettingsPointer pConfig, QObject* pParent)
        : QObject(pParent),
          m_pConfig(std::move(pConfig)),
          m_pStatus(new ControlProxy(RECORDING_PREF_KEY, QStringLiteral("status"), this)),
          m_pToggle(new ControlProxy(RECORDING_PREF_KEY, QStringLiteral("toggle_recording"), this)) {
    // DlgPrefRecord (built by the QML app for its settings) puts the default
    // in QStandardPaths::MusicLocation, which on Android is the app's own
    // folder in Android/data: hard to reach and deleted with the app
    const ConfigKey directoryKey(RECORDING_PREF_KEY, QStringLiteral("Directory"));
    const QString directory = m_pConfig->getValueString(directoryKey);
    if (directory.isEmpty() || directory.contains(QStringLiteral("/Android/data/"))) {
        m_pConfig->set(directoryKey, ConfigValue(kDefaultDirectory));
        qInfo() << "Recording: folder" << kDefaultDirectory;
    }
    // MP3 320 kbps CBR (~2.4 MB per minute, good enough for the demo videos;
    // WAV is ~11 MB per minute). Applied once: there is no recording
    // preference page on Android yet, a later one can change it.
    const ConfigKey defaultsKey(RECORDING_PREF_KEY, QStringLiteral("AndroidDefaults"));
    if (m_pConfig->getValue(defaultsKey, 0) < 1) {
        m_pConfig->set(ConfigKey(RECORDING_PREF_KEY, QStringLiteral("Encoding")),
                ConfigValue(QStringLiteral(ENCODING_MP3)));
        // Index in EncoderMp3Settings' bitrate list: 11 = 320 kbps
        m_pConfig->set(ConfigKey(RECORDING_PREF_KEY, QStringLiteral("MP3_Quality")),
                ConfigValue(11));
        // EncoderMp3Settings::ENCODING_MODE_GROUP: 0 = CBR
        m_pConfig->set(ConfigKey(RECORDING_PREF_KEY, QStringLiteral("MP3_VBR_MODE")),
                ConfigValue(0));
        m_pConfig->setValue(defaultsKey, 1);
        qInfo() << "Recording: format MP3 320 kbps CBR";
    }

    m_pStatus->connectValueChanged(this, &AndroidRecordingRemote::slotStatusChanged);

    QJniEnvironment env;
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    QJniObject::callStaticMethod<void>(kRecordControlClass,
            "register",
            "(Landroid/content/Context;)V",
            context.object<jobject>());
    if (env.checkAndClearExceptions()) {
        qWarning() << "Recording: the adb receiver could not be registered";
    }
    publishStatus(QStringLiteral("idle"));

    connect(&m_pollTimer, &QTimer::timeout, this, &AndroidRecordingRemote::slotPollCommand);
    m_pollTimer.start(kPollMillis);
}

AndroidRecordingRemote::~AndroidRecordingRemote() = default;

void AndroidRecordingRemote::slotPollCommand() {
    const jint command = QJniObject::callStaticMethod<jint>(kRecordControlClass, "takeCommand");
    switch (command) {
    case 1:
        qInfo().noquote() << "Recording: adb asks to start at" << clockNow();
        start();
        break;
    case 2:
        qInfo().noquote() << "Recording: adb asks to stop at" << clockNow();
        stop();
        break;
    case 3:
        qInfo().noquote() << "Recording: adb asks to toggle at" << clockNow();
        if (m_pStatus->get() == RECORD_OFF) {
            start();
        } else {
            stop();
        }
        break;
    default:
        break;
    }
}

void AndroidRecordingRemote::start() {
    if (m_pStatus->get() != RECORD_OFF) {
        qInfo() << "Recording: already recording" << m_file;
        return;
    }
    const QString directory = m_pConfig->getValueString(
            ConfigKey(RECORDING_PREF_KEY, QStringLiteral("Directory")));
    QDir().mkpath(directory);
    const QStorageInfo storage(directory);
    if (storage.isValid() && storage.bytesAvailable() < kMinFreeBytes) {
        qWarning() << "Recording: not started, only" << storage.bytesAvailable() / (1024 * 1024)
                   << "MB free in" << directory;
        publishStatus(QStringLiteral("not started: storage full"));
        return;
    }
    // A push button: the press toggles
    m_pToggle->set(1.0);
    m_pToggle->set(0.0);
}

void AndroidRecordingRemote::stop() {
    if (m_pStatus->get() == RECORD_OFF) {
        return;
    }
    m_pToggle->set(1.0);
    m_pToggle->set(0.0);
}

void AndroidRecordingRemote::slotStatusChanged(double value) {
    if (value == RECORD_READY) {
        m_file = m_pConfig->getValueString(ConfigKey(RECORDING_PREF_KEY, QStringLiteral("Path")));
        qInfo().noquote() << "Recording: opening" << m_file << "at" << clockNow();
        publishStatus(QStringLiteral("starting ") + m_file);
    } else if (value == RECORD_ON || value == RECORD_SPLIT_CONTINUE) {
        m_file = m_pConfig->getValueString(ConfigKey(RECORDING_PREF_KEY, QStringLiteral("Path")));
        m_startedAt = clockNow();
        qInfo().noquote() << "Recording started at" << m_startedAt << "(phone clock), file" << m_file;
        publishStatus(QStringLiteral("recording ") + m_file + QStringLiteral(" since ") +
                m_startedAt);
    } else if (value == RECORD_OFF) {
        const QString stoppedAt = clockNow();
        const qint64 size = QFileInfo(m_file).size();
        qInfo().noquote() << "Recording stopped at" << stoppedAt << "(phone clock), file" << m_file
                << "started at" << m_startedAt << "size" << size << "bytes";
        publishStatus(m_file.isEmpty()
                        ? QStringLiteral("idle")
                        : QStringLiteral("idle, last file ") + m_file + QStringLiteral(" ") +
                                m_startedAt + QStringLiteral(" - ") + stoppedAt);
    }
}

void AndroidRecordingRemote::publishStatus(const QString& status) {
    QJniObject::callStaticMethod<void>(kRecordControlClass,
            "setStatus",
            "(Ljava/lang/String;)V",
            QJniObject::fromString(status).object<jstring>());
    QJniEnvironment env;
    env.checkAndClearExceptions();
}

#endif // __ANDROID__
