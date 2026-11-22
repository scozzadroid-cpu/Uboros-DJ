#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantMap>

namespace mixxx {
namespace qml {

/// Track analysis, analysis caches and stems for the QML dashboard:
/// batch analysis with progress, the analysis options (BPM, key, stems,
/// USB drives) and the state of the caches, with their cleanup.
class QmlAnalysisProxy : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ isActive NOTIFY progressChanged)
    Q_PROPERTY(int currentTrack READ currentTrack NOTIFY progressChanged)
    Q_PROPERTY(int totalTracks READ totalTracks NOTIFY progressChanged)
    /// Progress of the current track (0..1). A signal of its own: it changes
    /// ten times a second while the text of the status line ("Analyzing 3/50")
    /// changes once per track, and must not make that binding run every time.
    Q_PROPERTY(double trackProgress READ trackProgress NOTIFY trackProgressChanged)
    /// The batch is held back while a deck plays or a loaded track is analyzed
    /// (not for the short pause while the library is scrolled)
    Q_PROPERTY(bool paused READ isPaused NOTIFY pausedChanged)
    /// name -> bool, see setOption()
    Q_PROPERTY(QVariantMap options READ options NOTIFY optionsChanged)
    /// "Loading USB drive…" / "Preparing USB drive… N/M", "" when idle
    Q_PROPERTY(QString deviceBusy READ deviceBusy NOTIFY deviceBusyChanged)
    /// True from the start until the library is ready: the files of the library
    /// were checked and every USB drive found at the start has been read and
    /// prepared. The start screen stays up while it is true.
    Q_PROPERTY(bool startupBusy READ startupBusy NOTIFY startupBusyChanged)
    QML_NAMED_ELEMENT(Analysis)
    QML_SINGLETON

  public:
    explicit QmlAnalysisProxy(QObject* parent = nullptr);

    static QmlAnalysisProxy* create(QQmlEngine* pQmlEngine, QJSEngine* pJsEngine);

    bool isActive() const {
        return m_active;
    }
    int currentTrack() const {
        return m_currentTrack;
    }
    int totalTracks() const {
        return m_totalTracks;
    }
    double trackProgress() const {
        return m_trackProgress;
    }
    QVariantMap options() const;
    bool isPaused() const {
        return m_paused;
    }

    /// The library list started (true) or stopped (false) moving: a drag, a
    /// flick, the scroll bar. The batch analysis sleeps (and the track table is
    /// not updated by it) until the list has been at rest for about 1.5 s. Cheap:
    /// called by the lists only when they start and stop moving. Off by
    /// the option "pauseWhileScrolling".
    Q_INVOKABLE void libraryScrolling(bool moving);

    /// Queues tracks for analysis. Already analyzed parts are skipped.
    /// scope: "missing" (no BPM or no waveform), "drives" (tracks on USB
    /// drives / SD cards), "all". Returns the number of queued tracks.
    Q_INVOKABLE int analyze(const QString& scope);
    Q_INVOKABLE void stop();
    QString deviceBusy() const {
        return m_deviceBusy;
    }
    bool startupBusy() const {
        return m_startupBusy;
    }

    /// Options: bpmDetection, bpmFixedTempo, bpmFast, bpmReanalyzeOnChange,
    /// bpmReanalyzeImported, bpmFromDrums, keyDetection, keyFast,
    /// keyReanalyzeOnChange, keyWithoutDrums, devicePreanalysis,
    /// deviceStore, stemAutoReset, pauseWhileScrolling (the batch analysis
    /// sleeps while the library scrolls), batchLittleCores (it runs on the
    /// little CPU cores only; read when a batch starts), replayGain
    /// (measure the loudness of tracks that have none)
    Q_INVOKABLE void setOption(const QString& name, bool value);

    /// Library and cache figures: libraryTracks, tracksWithoutBpm,
    /// tracksWithoutWaveform, tracksWithoutReplayGain, waveformBytes, summaryBytes, stemTracks,
    /// stemBytes, drives (list of {label, path, sidecars, bytes, writable}).
    Q_INVOKABLE QVariantMap cacheInfo() const;
    /// Deletes the waveforms cached on the phone: they are rebuilt when a
    /// track is loaded or analyzed (USB drive tracks reimport theirs).
    Q_INVOKABLE bool clearWaveformCache();
    /// Deletes Mixxx's analyses stored on a drive (only <drive>/MIXXX/ANLZ,
    /// never anything else). Refused while a deck plays. Returns the number
    /// of deleted files, -1 when refused.
    Q_INVOKABLE int deleteDriveAnalyses(const QString& drivePath);

  signals:
    void pausedChanged();
    void trackProgressChanged();
    void deviceBusyChanged();
    void startupBusyChanged();
    void progressChanged();
    void optionsChanged();
    void cacheChanged();

  private:
    QString m_deviceBusy;
    bool m_startupBusy{true};
    void updateStartupBusy();
    void onBatchProgress(double currentTrackProgress, int currentTrackNumber, int totalTracksCount);

    bool m_active{false};
    bool m_paused{false};
    int m_currentTrack{0};
    int m_totalTracks{0};
    double m_trackProgress{0};
    // Ends the pause for scrolling: 1.5 s after the list stopped, or 20 s after
    // the last message that it moves (a list that vanished while moving)
    QTimer m_scrollRestTimer;
};

} // namespace qml
} // namespace mixxx
