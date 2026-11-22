#include "library/analysis/analysisfeature.h"

#include <QList>
#include <QtDebug>

#include "analyzer/analyzerscheduledtrack.h"
#include "controllers/keyboard/keyboardeventfilter.h"
#include "library/analysis/dlganalysis.h"
#include "library/basetrackcache.h"
#include "library/library.h"
#include "library/trackcollectionmanager.h"
#include "mixer/playerinfo.h"
#include "moc_analysisfeature.cpp"
#include "sources/soundsourceproxy.h"
#include "util/dnd.h"
#include "util/logger.h"
#include "widget/wlibrary.h"

namespace {

const mixxx::Logger kLogger("AnalysisFeature");

const QString kViewName = QStringLiteral("Analysis");

#ifdef __ANDROID__
// On phones the batch analysis runs in the background while playing: all
// the cores would compete with the audio and GUI threads and cause stutter.
const int kNumberOfAnalyzerThreads = 1;
#else
// Utilize all available cores for batch analysis of tracks
const int kNumberOfAnalyzerThreads = math_max(1, QThread::idealThreadCount());
#endif

inline
int numberOfAnalyzerThreads() {
    return kNumberOfAnalyzerThreads;
}

inline
AnalyzerModeFlags getAnalyzerModeFlags(
        const UserSettingsPointer& pConfig) {
    // Always enable at least BPM detection for batch analysis, even if disabled
    // in the config for ad-hoc analysis of tracks.
    // NOTE(uklotzde, 2018-12-26): The previous comment just states the status-quo
    // of the existing code. We should rethink the configuration of analyzers when
    // refactoring/redesigning the analyzer framework.
    int modeFlags = AnalyzerModeFlags::WithBeats | AnalyzerModeFlags::LowPriority;
    if (pConfig->getValue<bool>(ConfigKey("[Library]", "EnableWaveformGenerationWithAnalysis"), true)) {
        modeFlags |= AnalyzerModeFlags::WithWaveform;
    }
    return static_cast<AnalyzerModeFlags>(modeFlags);
}

} // anonymous namespace

AnalysisFeature::AnalysisFeature(
        Library* pLibrary,
        UserSettingsPointer pConfig)
        : LibraryFeature(pLibrary, pConfig, QStringLiteral("prepare")),
          m_baseTitle(tr("Analyze")),
          m_pTrackAnalysisScheduler(TrackAnalysisScheduler::NullPointer()),
          m_pSidebarModel(make_parented<TreeItemModel>(this)),
          m_pAnalysisView(nullptr),
          m_title(m_baseTitle) {
    m_deckAnalysisWatchdog.setSingleShot(true);
    m_deckAnalysisWatchdog.setInterval(5000);
    connect(&m_deckAnalysisWatchdog, &QTimer::timeout, this, [this]() {
        if (!m_pausedForDeckAnalysis) {
            return;
        }
        if (m_deckAnalysisLastBusy.isValid() && m_deckAnalysisLastBusy.elapsed() < 15000) {
            m_deckAnalysisWatchdog.start();
            return;
        }
        kLogger.warning() << "No progress of the loaded track's analysis for 15 s: "
                             "the batch analysis is not held back any longer";
        resumeAnalysis();
    });
#ifdef __ANDROID__
    connect(&PlayerInfo::instance(),
            &PlayerInfo::currentPlayingDeckChanged,
            this,
            &AnalysisFeature::slotPlayingDeckChanged);
    // [Skin],performance_mode is created by CoreServices before the Library.
    m_pPerformanceMode = std::make_unique<ControlProxy>(
            QStringLiteral("[Skin]"), QStringLiteral("performance_mode"), this);
    m_pPerformanceMode->connectValueChanged(this, [this](double) {
        slotPlayingDeckChanged(PlayerInfo::instance().getCurrentPlayingDeck());
    });
    m_pausedForPlayback = PlayerInfo::instance().getCurrentPlayingDeck() >= 0 ||
            m_pPerformanceMode->toBool();
#endif
}

#ifdef __ANDROID__
void AnalysisFeature::slotPlayingDeckChanged(int deck) {
    const bool playing = deck >= 0 || (m_pPerformanceMode && m_pPerformanceMode->toBool());
    if (playing == m_pausedForPlayback) {
        return;
    }
    m_pausedForPlayback = playing;
    applySuspendState();
}
#endif

void AnalysisFeature::applySuspendState() {
    const bool paused = isPaused();
    if (paused != m_pausedSignaled) {
        m_pausedSignaled = paused;
        emit pausedChanged(paused);
    }
    if (!m_pTrackAnalysisScheduler) {
        return; // inactive: a scheduler created later asks again
    }
    if (paused || m_pausedForScroll) {
        // The reasons are the same flags that resume() waits for: playback
        // first, then the loaded tracks, then a smooth library list
        if (!m_schedulerSuspended) {
            kLogger.info() << "Suspending analysis: playback" << m_pausedForPlayback
                           << "loaded track" << m_pausedForDeckAnalysis
                           << "scrolling" << m_pausedForScroll;
        }
        m_schedulerSuspended = true;
        m_pTrackAnalysisScheduler->suspend();
    } else {
        if (m_schedulerSuspended) {
            kLogger.info() << "Resuming analysis";
        }
        m_schedulerSuspended = false;
        // Also wakes the workers that sleep without work after tracks were scheduled
        m_pTrackAnalysisScheduler->resume();
    }
}

void AnalysisFeature::setScrollPaused(bool paused) {
    if (m_pausedForScroll == paused) {
        return;
    }
    m_pausedForScroll = paused;
    // While the list moves, the changes of the analyzed tracks wait too
    // (BaseTrackCache): nothing of the batch may redraw the visible rows now
    BaseTrackCache::setHoldUpdates(paused);
    applySuspendState();
}

void AnalysisFeature::resetTitle() {
    m_title = m_baseTitle;
    emit featureIsLoading(this, false);
}

void AnalysisFeature::setTitleProgress(int currentTrackNumber, int totalTracksCount) {
    m_title = QString("%1 (%2 / %3)")
                      .arg(m_baseTitle,
                              QString::number(currentTrackNumber),
                              QString::number(totalTracksCount));
    emit featureIsLoading(this, false);
}

void AnalysisFeature::bindLibraryWidget(WLibrary* libraryWidget,
                                 KeyboardEventFilter* keyboard) {
    m_pAnalysisView = new DlgAnalysis(libraryWidget,
                                      m_pConfig,
                                      m_pLibrary);
    connect(m_pAnalysisView,
            &DlgAnalysis::loadTrack,
            this,
            &AnalysisFeature::loadTrack);
    connect(m_pAnalysisView,
            &DlgAnalysis::loadTrackToPlayer,
            this,
            [=, this](TrackPointer track, const QString& group) {
                emit loadTrackToPlayer(track, group,
#ifdef __STEM__
                        mixxx::StemChannelSelection(),
#endif
                        false);
            });
    connect(m_pAnalysisView,
            &DlgAnalysis::analyzeTracks,
            this,
            &AnalysisFeature::analyzeTracks);
    connect(m_pAnalysisView,
            &DlgAnalysis::stopAnalysis,
            this,
            &AnalysisFeature::stopAnalysis);

    connect(m_pAnalysisView,
            &DlgAnalysis::trackSelected,
            this,
            &AnalysisFeature::trackSelected);

    connect(this,
            &AnalysisFeature::analysisActive,
            m_pAnalysisView,
            &DlgAnalysis::slotAnalysisActive);

    m_pAnalysisView->installEventFilter(keyboard);

    // Let the DlgAnalysis know whether or not analysis is active.
    emit analysisActive(static_cast<bool>(m_pTrackAnalysisScheduler));

    libraryWidget->registerView(kViewName, m_pAnalysisView);
}

TreeItemModel* AnalysisFeature::sidebarModel() const {
    return m_pSidebarModel;
}

void AnalysisFeature::refreshLibraryModels() {
    if (m_pAnalysisView) {
        m_pAnalysisView->onShow();
    }
}

void AnalysisFeature::activate() {
    //qDebug() << "AnalysisFeature::activate()";
    emit switchToView(kViewName);
    if (m_pAnalysisView) {
        emit restoreSearch(m_pAnalysisView->currentSearch());
    }
    emit enableCoverArtDisplay(true);
}

void AnalysisFeature::analyzeTracks(const QList<AnalyzerScheduledTrack>& tracks) {
    if (!m_pTrackAnalysisScheduler) {
        const int numAnalyzerThreads = numberOfAnalyzerThreads();
        kLogger.info()
                << "Starting analysis using"
                << numAnalyzerThreads
                << "analyzer threads";
        m_pTrackAnalysisScheduler = m_pLibrary->createTrackAnalysisScheduler(
                numAnalyzerThreads,
                getAnalyzerModeFlags(m_pConfig));

        // No widget view in the QML interface
        if (m_pAnalysisView) {
            connect(m_pTrackAnalysisScheduler.get(),
                    &TrackAnalysisScheduler::progress,
                    m_pAnalysisView,
                    &DlgAnalysis::onTrackAnalysisSchedulerProgress);
            connect(m_pTrackAnalysisScheduler.get(),
                    &TrackAnalysisScheduler::finished,
                    m_pAnalysisView,
                    &DlgAnalysis::onTrackAnalysisSchedulerFinished);
        }
        connect(m_pTrackAnalysisScheduler.get(),
                &TrackAnalysisScheduler::progress,
                this,
                &AnalysisFeature::onTrackAnalysisSchedulerProgress);
        connect(m_pTrackAnalysisScheduler.get(),
                &TrackAnalysisScheduler::finished,
                this,
                &AnalysisFeature::onTrackAnalysisSchedulerFinished);
        // Forward the signal to be picked up by Library.
        // Used by WOverview to render the re-analysis progress of loaded tracks.
        // This is the equivalent to PlayerManager's progress signal fired for
        // analysis triggered by loading a track.
        connect(m_pTrackAnalysisScheduler.get(),
                &TrackAnalysisScheduler::trackProgress,
                this,
                &AnalysisFeature::trackProgress);

        // The workers of a new scheduler start suspended
        m_schedulerSuspended = true;
        // While the batch runs, the table gets the changes of the analyzed
        // tracks in groups, not one by one (BaseTrackCache)
        BaseTrackCache::setCoalesceUpdates(true);
        emit analysisActive(true);
    }

    if (m_pTrackAnalysisScheduler->scheduleTracks(tracks) > 0) {
        // Starts the workers, unless a deck plays, a loaded track is being
        // analyzed or the library is being scrolled: then they start later
        applySuspendState();
    }
}

void AnalysisFeature::suspendAnalysis() {
    m_pausedForDeckAnalysis = true;
    m_deckAnalysisLastBusy.restart();
    if (!m_deckAnalysisWatchdog.isActive()) {
        m_deckAnalysisWatchdog.start();
    }
    applySuspendState();
}

void AnalysisFeature::resumeAnalysis() {
    m_deckAnalysisWatchdog.stop();
    m_pausedForDeckAnalysis = false;
    applySuspendState();
}

void AnalysisFeature::stopAnalysis() {
    if (!m_pTrackAnalysisScheduler) {
        return; // inactive
    }
    kLogger.info() << "Stopping analysis";
    m_pTrackAnalysisScheduler->stop();
}

void AnalysisFeature::onTrackAnalysisSchedulerProgress(
        AnalyzerProgress currentTrackProgress,
        int currentTrackNumber,
        int totalTracksCount) {
    // Ignore any delayed progress updates after the analysis
    // has already been stopped.
    if (!m_pTrackAnalysisScheduler) {
        return; // inactive
    }
    emit batchProgress(currentTrackProgress, currentTrackNumber, totalTracksCount);
    if (totalTracksCount > 0) {
        // The progress of the current track arrives ten times a second, the
        // title ("Analyze (3 / 200)") changes once per track: rebuild it and
        // tell the sidebar only then
        if (currentTrackNumber != m_titleTrackNumber || totalTracksCount != m_titleTrackCount) {
            m_titleTrackNumber = currentTrackNumber;
            m_titleTrackCount = totalTracksCount;
            setTitleProgress(currentTrackNumber, totalTracksCount);
        }
    } else {
        m_titleTrackNumber = -1;
        m_titleTrackCount = -1;
        resetTitle();
    }
}

void AnalysisFeature::onTrackAnalysisSchedulerFinished() {
    if (!m_pTrackAnalysisScheduler) {
        return; // already inactive
    }
    kLogger.info() << "Finishing analysis";
    if (m_pTrackAnalysisScheduler) {
        // Free resources by abandoning the queue after the batch analysis
        // has completed. Batch analysis are not started very frequently
        // during a session and should be avoided while performing live.
        // If the user decides to start a new batch analysis the setup costs
        // for creating the queue with its worker threads are acceptable.
        m_pTrackAnalysisScheduler.reset();
    }
    m_titleTrackNumber = -1;
    m_titleTrackCount = -1;
    resetTitle();
    // The table now takes the changes one by one again (the ones still waiting
    // are delivered within a moment)
    BaseTrackCache::setCoalesceUpdates(false);
    emit batchProgress(0, 0, 0);
    emit analysisActive(false);
}

bool AnalysisFeature::dropAccept(const QList<QUrl>& urls, QObject* pSource) {
    const QList<mixxx::FileInfo> fileInfos =
            // collect all tracks, accept playlist files
            DragAndDropHelper::supportedTracksFromUrls(urls, false, true);
    const QList<TrackId> trackIds =
            m_pLibrary->trackCollectionManager()->resolveTrackIds(fileInfos, pSource);
    QList<AnalyzerScheduledTrack> tracks;
    for (auto trackId : trackIds) {
        tracks.append(trackId);
    }
    analyzeTracks(tracks);
    return tracks.size() > 0;
}

bool AnalysisFeature::dragMoveAccept(const QList<QUrl>& urls) {
    return DragAndDropHelper::urlsContainSupportedTrackFiles(urls, false);
}
