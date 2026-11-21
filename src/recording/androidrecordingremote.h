#pragma once

#ifdef __ANDROID__

#include <QObject>
#include <QString>
#include <QTimer>

#include "preferences/usersettings.h"

class ControlProxy;

/// Recording of the main mix on Android, where the recording preferences
/// (DlgPrefRecord) do not exist:
/// - sets the defaults it would set: MP3 320 kbps in Music/UborosDJ/Recordings of the
///   shared storage (reachable with adb and from a computer);
/// - can be started and stopped with adb, for the demo videos:
///     adb shell am broadcast -a org.mixxx.action.RECORD --es cmd start
///     (cmd: start, stop, toggle or status; the reply says the state)
///   The receiver needs android.permission.DUMP, which the adb shell has and
///   other apps do not get;
/// - writes the phone clock (HH:mm:ss.zzz) at start and stop and the file to
///   mixxx.log ("Recording started/stopped"), to line the audio up with a
///   screen recording.
class AndroidRecordingRemote : public QObject {
    Q_OBJECT
  public:
    explicit AndroidRecordingRemote(UserSettingsPointer pConfig, QObject* pParent = nullptr);
    ~AndroidRecordingRemote() override;

  private slots:
    void slotStatusChanged(double value);
    void slotPollCommand();

  private:
    void start();
    void stop();
    void publishStatus(const QString& status);

    UserSettingsPointer m_pConfig;
    ControlProxy* m_pStatus;
    ControlProxy* m_pToggle;
    QTimer m_pollTimer;
    QString m_file;
    QString m_startedAt;
};

#endif // __ANDROID__
