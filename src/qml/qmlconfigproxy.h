#pragma once
#include <QColor>
#include <QElapsedTimer>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

#include "preferences/usersettings.h"

namespace mixxx {
namespace qml {

class QmlConfigProxy : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Config)
    QML_SINGLETON
    // Waveforms drawn by the GPU (WaveformRendererFilteredGpu) instead of
    // the CPU. Decided on the first start from what the GPU can do, then
    // chosen by the user in the dashboard.
    Q_PROPERTY(bool waveformGpu READ waveformGpu WRITE setWaveformGpu NOTIFY waveformGpuChanged)
    // Whether this GPU can draw them (OpenGL ES 3 with vertex texture fetch)
    Q_PROPERTY(bool waveformGpuSupported READ waveformGpuSupported CONSTANT)
    // OLED burn-in protection: whites a bit dimmer, the DJ view moved by a
    // couple of pixels every few minutes. No cost per frame.
    // First-run tutorial: true once finished or skipped, never shown again
    Q_PROPERTY(bool tutorialDone READ tutorialDone WRITE setTutorialDone NOTIFY tutorialDoneChanged)
    Q_PROPERTY(bool burnInProtection READ burnInProtection WRITE setBurnInProtection NOTIFY burnInProtectionChanged)
    // "Normalize volume": every track is played at the same level (the loudness
    // measured by the analysis: ReplayGain). On by default (22/11/2026); off, tracks
    // play at their own level, untouched. Takes effect at once, also on the tracks
    // that are playing.
    Q_PROPERTY(bool normalizeLevel READ normalizeLevel WRITE setNormalizeLevel NOTIFY normalizeLevelChanged)
    // DDJ-FLX4 SMART CFX as a switch: one press turns the stem mode (EQ knobs =
    // stem volumes) on for both decks and it stays on until the next press, so
    // both hands can turn the knobs of both decks. Off by default: the button is
    // held, as always. Read by the mapping through the control [Skin],stem_lock.
    Q_PROPERTY(bool stemLock READ stemLock WRITE setStemLock NOTIFY stemLockChanged)
    // The horizontal fader (crossfader) is off when the app starts and works
    // only after the SMART FADER button of the DDJ-FLX4 or its switch on screen
    // (res/qml/CrossfaderRow.qml). Read at start by QmlApplication.
    Q_PROPERTY(bool crossfaderOffAtStart READ crossfaderOffAtStart WRITE
                    setCrossfaderOffAtStart NOTIFY crossfaderOffAtStartChanged)
    // Screen turned black (nothing drawn, audio goes on) after these minutes
    // without DJ controller input or touches; 0 = never
    Q_PROPERTY(int screenOffMinutes READ screenOffMinutes WRITE setScreenOffMinutes NOTIFY screenOffMinutesChanged)
    /// Largest size of the log file (mixxx.log) in MB, 0 = no limit; applied at the next start
    Q_PROPERTY(int logMaxFileSizeMb READ logMaxFileSizeMb WRITE setLogMaxFileSizeMb NOTIFY logLimitsChanged)
    /// How many older log files (mixxx.log.1 ...) are kept; applied at the next start
    Q_PROPERTY(int logMaxOldFiles READ logMaxOldFiles WRITE setLogMaxOldFiles NOTIFY logLimitsChanged)
    // Set by QML while the screen is black: the touch that wakes it is
    // swallowed (does not press what is under the finger)
    Q_PROPERTY(bool screenAsleep READ screenAsleep WRITE setScreenAsleep NOTIFY screenAsleepChanged)
    // Interface profile ([Skin],interface_profile): "uboros" (default),
    // "club", "stack" or "stage". Anything else is ignored. Applied at once, no restart.
    Q_PROPERTY(QString interfaceProfile READ interfaceProfile WRITE setInterfaceProfile NOTIFY interfaceProfileChanged)
    // False in the build without the Stage profile (Play): its card is hidden and
    // "stage" is refused as a value.
    Q_PROPERTY(bool stageProfile READ stageProfile CONSTANT)
    // How the PREVIOUS run of the app ended, read once at start from Android
    // (ApplicationExitInfo). lastExitReason is the Android reason code (-1: not
    // known: first start, no record, not Android). lastExitUnexpected is true
    // only when the app did not end on purpose (crash, native crash, ANR, killed
    // for memory, signal, unknown); a stop by the user, "force-stop", an update
    // or the app quitting by itself count as on purpose. Lets QML keep a
    // session's state across a crash but drop it across a deliberate restart.
    Q_PROPERTY(int lastExitReason READ lastExitReason CONSTANT)
    Q_PROPERTY(bool lastExitUnexpected READ lastExitUnexpected CONSTANT)
  public:
    explicit QmlConfigProxy(
            UserSettingsPointer pConfig,
            QObject* parent = nullptr);

    // We use method here instead of properties as there is no way to achieve property binding
    // with UserSettings, since there is no synchronisation upon mutations.
    Q_INVOKABLE QVariantList getHotcueColorPalette();
    Q_INVOKABLE QVariantList getTrackColorPalette();
    Q_INVOKABLE int getMultiSamplingLevel();
    Q_INVOKABLE bool useAcceleration();

    // Waveform settings
    Q_INVOKABLE bool waveformZoomSynchronization();
    Q_INVOKABLE double waveformDefaultZoom();

    bool waveformGpu() const;
    void setWaveformGpu(bool enabled);
    static bool waveformGpuSupported();
    /// For the renderer factories (no QML engine needed)
    static bool useWaveformGpu();

    // Screen orientation requested to the OS (Android only, no-op elsewhere).
    // Values of ScreenOrientation.
    enum class ScreenOrientation {
        Landscape,
        Portrait,
        Any,
    };
    Q_ENUM(ScreenOrientation)
    Q_INVOKABLE void setScreenOrientation(mixxx::qml::QmlConfigProxy::ScreenOrientation orientation);

    bool tutorialDone() const;
    void setTutorialDone(bool done);
    bool burnInProtection() const;
    void setBurnInProtection(bool enabled);
    bool normalizeLevel() const;
    void setNormalizeLevel(bool enabled);
    bool stemLock() const;
    bool crossfaderOffAtStart() const;
    /// The same for QmlApplication, which has no proxy
    static bool crossfaderOffAtStart(const UserSettingsPointer& pConfig);
    void setCrossfaderOffAtStart(bool enabled);
    void setStemLock(bool enabled);
    int screenOffMinutes() const;
    void setScreenOffMinutes(int minutes);
    int logMaxFileSizeMb() const;
    void setLogMaxFileSizeMb(int megabytes);
    int logMaxOldFiles() const;
    void setLogMaxOldFiles(int files);
    bool screenAsleep() const {
        return m_screenAsleep;
    }
    void setScreenAsleep(bool asleep);
    QString interfaceProfile() const;
    bool stageProfile() const;
    int lastExitReason() const;
    bool lastExitUnexpected() const;
    void setInterfaceProfile(const QString& profile);

    static QmlConfigProxy* create(QQmlEngine* pQmlEngine, QJSEngine* pJsEngine);
    static inline void registerUserSettings(UserSettingsPointer pConfig) {
        s_pUserSettings = std::move(pConfig);
    }

    static UserSettingsPointer get() {
        return s_pUserSettings;
    }

  signals:
    void waveformGpuChanged(bool enabled);
    void tutorialDoneChanged(bool done);
    void burnInProtectionChanged(bool enabled);
    void normalizeLevelChanged(bool enabled);
    void stemLockChanged(bool enabled);
    void crossfaderOffAtStartChanged(bool enabled);
    void screenOffMinutesChanged(int minutes);
    void logLimitsChanged();
    void screenAsleepChanged(bool asleep);
    void interfaceProfileChanged(const QString& profile);
    /// DJ controller input or a touch (GUI thread)
    void userActivity();

  protected:
    bool eventFilter(QObject* pObject, QEvent* pEvent) override;

  private:
    bool m_screenAsleep = false;
    // Swallowing the rest of the touch that woke the screen
    bool m_swallowingTouch = false;
    // ... and for a moment after it ends (synthesized mouse events)
    QElapsedTimer m_swallowTimer;
    bool isSwallowWindowOpen() const;

    static inline UserSettingsPointer s_pUserSettings = nullptr;

    const UserSettingsPointer m_pConfig;
};

} // namespace qml
} // namespace mixxx
