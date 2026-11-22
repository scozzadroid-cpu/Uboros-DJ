#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariant>

#include "analyzer/trackanalysisscheduler.h"
#include "control/controlproxy.h"
#include "library/libraryfeature.h"
#include "library/treeitemmodel.h"
#include "preferences/usersettings.h"
#include "util/parented_ptr.h"

class DlgAnalysis;

class AnalysisFeature : public LibraryFeature {
    Q_OBJECT
  public:
    AnalysisFeature(Library* pLibrary,
                    UserSettingsPointer pConfig);
    ~AnalysisFeature() override = default;

    QVariant title() override {
        return m_title;
    }

    bool dropAccept(const QList<QUrl>& urls, QObject* pSource) override;
    bool dragMoveAccept(const QList<QUrl>& urls) override;
    void bindLibraryWidget(WLibrary* libraryWidget,
                    KeyboardEventFilter* keyboard) override;

    TreeItemModel* sidebarModel() const override;
    void refreshLibraryModels();

    /// True while the batch analysis is held back for a long reason: a deck
    /// plays, or a loaded track is being analyzed (not for the short pause
    /// while the library is scrolled)
    bool isPaused() const {
        return m_pausedForPlayback || m_pausedForDeckAnalysis;
    }

    /// The library list is being scrolled (QmlAnalysisProxy tells, with a rest
    /// of a second or two after the last movement): the batch analysis sleeps,
    /// and the track table is not updated, until the scrolling stops. Scrolling
    /// must stay smooth and the analysis can wait.
    void setScrollPaused(bool paused);

  signals:
    /// isPaused() changed
    void pausedChanged(bool paused);
    void analysisActive(bool bActive);
    void trackProgress(TrackId trackId, AnalyzerProgress progress);
    /// Batch analysis progress: progress of the current track (0..1),
    /// its number and the number of tracks in the batch. (0, 0, 0) when the
    /// batch has finished or was stopped.
    void batchProgress(AnalyzerProgress currentTrackProgress,
            int currentTrackNumber,
            int totalTracksCount);

  public slots:
    void activate() override;
    void analyzeTracks(const QList<AnalyzerScheduledTrack>& tracks);

    /// A loaded track is being analyzed (Library): the batch gives way
    void suspendAnalysis();
    /// The loaded tracks are done. The batch resumes only if no other reason
    /// holds it back (a deck playing, the library scrolling).
    void resumeAnalysis();
    void stopAnalysis();

  private slots:
    void onTrackAnalysisSchedulerProgress(AnalyzerProgress currentTrackProgress, int currentTrackNumber, int totalTracksCount);
    void onTrackAnalysisSchedulerFinished();

#ifdef __ANDROID__
    // Batch analysis is paused while a deck is playing: playback first.
    void slotPlayingDeckChanged(int deck);
#endif

  private:
    /// Suspends or resumes the scheduler according to all the reasons to wait
    /// (m_pausedFor*), and tells pausedChanged() when the long reasons changed.
    /// Called after every change of a reason and after tracks were scheduled
    /// (resume() also wakes the workers that sleep without work).
    void applySuspendState();

    // Sets the title of this feature to the default name, given by
    // m_sAnalysisTitleName
    void resetTitle();

    // Sets the title of this feature to the default name followed by (x / y)
    // where x is the current track being analyzed and y is the total number of
    // tracks in the job
    void setTitleProgress(int currentTrackNumber, int totalTracksCount);

    const QString m_baseTitle;

    TrackAnalysisScheduler::Pointer m_pTrackAnalysisScheduler;

    parented_ptr<TreeItemModel> m_pSidebarModel;
    DlgAnalysis* m_pAnalysisView;

    // The title is dynamic and reflects the current progress
    QString m_title;
    // Reasons that hold the batch back; it runs only when none is set
    bool m_pausedForPlayback{false};    // a deck plays (Android)
    bool m_pausedForDeckAnalysis{false}; // a track loaded on a deck is analyzed
    // The loaded tracks' analysis says "busy" many times a second and "idle"
    // once. If the idle never comes (a track that could not be queued), the
    // batch must not stay held back forever: it resumes 15 s after the last "busy".
    QElapsedTimer m_deckAnalysisLastBusy;
    QTimer m_deckAnalysisWatchdog;
    bool m_pausedForScroll{false};       // the library list is moving
    // What the scheduler was last told, and what pausedChanged() last said
    bool m_schedulerSuspended{true}; // a new scheduler starts suspended
    bool m_pausedSignaled{false};
    // Last progress shown in the title, to rebuild the title only when it changes
    int m_titleTrackNumber{-1};
    int m_titleTrackCount{-1};
    std::unique_ptr<ControlProxy> m_pPerformanceMode;
};
