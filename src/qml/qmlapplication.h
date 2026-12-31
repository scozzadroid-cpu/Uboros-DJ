#pragma once

#include <QApplication>
#include <QQmlApplicationEngine>
#include <vector>

#include "coreservices.h"
#include "soundio/soundmanagerconfig.h"
#include "qmlautoreload.h"

class ControlObject;
class ControlProxy;
class ControlPushButton;
class GuiTick;
class VisualsManager;
#ifdef __ANDROID__
class RemovableDriveGuard;
class AndroidRecordingRemote;
#endif

namespace mixxx {
namespace qml {

class KeySyncFollower;
class QmlDeckPrefsProxy;

class QmlApplication : public QObject {
    Q_OBJECT
  public:
    QmlApplication(
            QApplication* app,
            const CmdlineArgs& args);
    ~QmlApplication() override;

  public slots:
    void loadQml(const QString& path);

  protected:
    // Feeds key events of the QML window to Mixxx's KeyboardEventFilter
    // (the widget skin installs it on its widgets; QML had no keyboard).
    bool eventFilter(QObject* pObj, QEvent* pEvent) override;

  private:
    std::unique_ptr<CoreServices> m_pCoreServices;
    std::unique_ptr<::VisualsManager> m_visualsManager;

    QString m_mainFilePath;

    // [Skin],show_library: 0 hides the library in compact mode so the
    // waveforms get the whole height (toggled by the FLX4 BROWSE press).
    std::unique_ptr<ControlPushButton> m_pShowLibrary;
    // Pressed by the DDJ-FLX4 (SHIFT + MASTER CUE): the library list turns the star of the
    // highlighted track on or off (res/qml/Library/TrackList.qml)
    std::unique_ptr<ControlPushButton> m_pFavouriteSelected;
    // 1 while the DDJ-FLX4 SMART CFX is held (EQ knobs = stems), for the deck overlay
    std::unique_ptr<ControlObject> m_pStemMode;
    // 1 = SMART CFX is a switch (Mixxx.Config.stemLock), read by the controller script
    std::unique_ptr<ControlObject> m_pStemLock;
    // [Skin],crossfader_enabled: 1 = the horizontal fader (crossfader) works, 0 = the
    // decks are out of it ([ChannelN],orientation = center). Toggled by the FLX4
    // SMART FADER and by the switch on screen; starts as the setting says
    // (Mixxx.Config.crossfaderOffAtStart). A script cannot create controls.
    std::unique_ptr<ControlPushButton> m_pCrossfaderEnabled;
    // The orientation (left, center, right) each deck had before the crossfader was turned off
    double m_savedOrientation[4] = {0.0, 2.0, 0.0, 2.0};
    void applyCrossfaderEnabled(bool enabled);
    // Bumped by the FLX4 script at every SMART CFX double press ("STEMS OFF" on the decks)
    std::unique_ptr<ControlObject> m_pStemResetNotice;
    // Pad mode of the controller, for the pad panels of the decks
    // (res/qml/DeckPads.qml): [ChannelN],pad_mode, N = 1..4, -1 when no
    // controller reports it; written by the controller script (DDJ-FLX4:
    // 0 hot cue, 1 beat loop, 2 beat jump, 3 sampler, 4 key shift, 5 pad fx 1,
    // 6 pad fx 2, 7 keyboard/stems). [Skin],pad_beatjump_unit: beats of the
    // smallest BEAT JUMP pad. A script cannot create controls, so they are here.
    std::unique_ptr<ControlObject> m_pPadMode[4];
    // [ChannelN],tap_tempo_bpm: the BPM being tapped on the controller, 0 = none
    // (DeckTapNotice.qml; the controller script sets and clears it)
    std::unique_ptr<ControlObject> m_pTapTempoBpm[4];
    std::unique_ptr<ControlObject> m_pPadBeatjumpUnit;
    // [ChannelN],key_sync_enabled: Key Sync as a switch (KEY SYNC of rekordbox)
    std::unique_ptr<KeySyncFollower> m_pKeySyncFollower;
#ifdef __ANDROID__
    // Releases the files of a USB drive that is going away (vold SIGINT)
    std::unique_ptr<RemovableDriveGuard> m_pRemovableDriveGuard;
    // Recording of the main mix: defaults, adb control, clock in the log
    std::unique_ptr<AndroidRecordingRemote> m_pRecordingRemote;
    // [Config],android_dnd: Do Not Disturb while the app runs, switch of the Dashboard
    std::unique_ptr<ControlPushButton> m_pDndEnabled;
    // Do Not Disturb (DoNotDisturb.java) stays while a deck plays
    void watchDecksForDnd(int decks);
    void tellDndPlaying();
    std::vector<std::unique_ptr<ControlProxy>> m_deckPlayProxies;
    bool m_anyDeckPlaying = false;
#endif
    // Mixxx.DeckPrefs: the deck preferences saved in the config, applied to the decks at start-up
    std::unique_ptr<QmlDeckPrefsProxy> m_pDeckPrefs;

    // [Skin],performance_mode (created by CoreServices, 0 at every start)
    std::unique_ptr<ControlProxy> m_pPerformanceMode;
    void applyPerformanceMode(bool on);
    void setupPerfTrace();
    // Android performance hint session (PerformanceHintManager); the QJniObject
    // lives in the .cpp
    struct PerfHint;
    std::shared_ptr<PerfHint> m_pPerfHint;

    std::unique_ptr<QQmlApplicationEngine> m_pAppEngine;
    QmlAutoReload m_autoReload;

    // Android: started without the configured sound device (e.g. the DDJ-FLX4
    // plugged in after Mixxx) and fell back to the phone output. When a USB
    // device appears, the saved configuration is tried again.
    void tryRestoreSoundConfig();
    bool m_soundFallback = false;
    // SoundManager::userConfigSaves() at that moment: more of them = the user has
    // chosen another output meanwhile
    int m_soundFallbackSaves = 0;
    std::unique_ptr<SoundManagerConfig> m_pSavedSoundConfig;
};

} // namespace qml
} // namespace mixxx
