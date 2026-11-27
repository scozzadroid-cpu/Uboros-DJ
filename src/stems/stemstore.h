#pragma once

#include <QHash>
#include <QString>
#include <QStringList>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "track/track_decl.h"

namespace mixxx {
namespace stems {

class StemCache;
struct StemFileInfo;

/// Keeps the stems separated on the phone next to their tracks
/// (MIXXX/STEMS/<hash>.mxflac, see stemfile.h) and copies them back into the
/// stem cache when a track is loaded again, so its stems are ready at once.
/// It also finds the files that no longer belong to a track (the track is
/// gone, or its audio changed) among the kept stems, the stems made on a PC
/// (.mxstem) and the analyses of the drives (MIXXX/ANLZ/*.mxa), for the
/// silent notice of the Dashboard that proposes to delete them.
///
/// Everything runs on its own thread at the lowest priority. Writing,
/// scanning and deleting wait while a deck plays (the drive must serve the
/// decks); copying stems back does not (the deck being loaded needs them).
class StemStore {
  public:
    struct Orphans {
        int stems = 0;    // stem files (.mxflac, .mxstem) without their track
        int analyses = 0; // analyses (.mxa) without their track
        qint64 bytes = 0;
        bool scanned = false; // a scan ran since the start
        int busy = 0;         // 1 scanning, 2 deleting
    };

    /// restoreDone runs on the store's thread when a cache is no longer
    /// marked as restoring (the separation may go on with it)
    explicit StemStore(std::function<void()> restoreDone);
    ~StemStore();

    /// Any thread (the deck's reader, which already reads the drive): the
    /// file with the kept stems of a track whose cache is not complete, or
    /// an empty string
    static QString findStemFile(const QString& trackLocation);

    /// Main thread: a deck loaded a track played with instant stems.
    /// stemFile: findStemFile() of it. The cache stays marked as restoring
    /// until its stems are copied in (or turn out not to match the track);
    /// a complete cache whose stems are not kept yet is kept.
    void trackLoaded(const QString& group,
            const TrackPointer& pTrack,
            const std::shared_ptr<StemCache>& pCache,
            const QString& stemFile);
    /// Any thread: the separation of a cache is complete (also after a pass
    /// at a better quality): keep its stems
    void separationComplete(const TrackPointer& pTrack,
            const std::shared_ptr<StemCache>& pCache);
    /// Main thread: a deck plays, or the performance mode is on
    void setPlaying(bool playing);
    /// Keep the stems next to the tracks ([Stems],keep_stems)
    void setKeepStems(bool keep);
    /// The phone is hot or its battery low: keeping stems waits (copying
    /// them back and the cleanup asked by the user do not)
    void setPaused(bool paused);
    /// Most bytes of kept stems per folder (a drive, the phone, the app
    /// data); the ones not used for the longest time make room. 0: no limit
    void setLimitBytes(qint64 bytes);
    /// Looks for the files left behind; without force at most every few
    /// minutes
    void requestScan(bool force);
    /// Deletes the files left behind (scans again first)
    void requestCleanup();
    Orphans orphans() const;

  private:
    struct Task {
        QString group;
        QString location;
        long frames = 0;
        TrackPointer pTrack; // restores only
        // Restores hold the cache of their deck. Keeps do not: a cache that
        // waits for the decks to stop must stay free to be removed when the
        // phone needs the room (StemCache); it is opened again when its turn
        // comes, if it is still there.
        std::shared_ptr<StemCache> pCache;
        std::weak_ptr<StemCache> pWeakCache;
        QString stemFile;
        std::shared_ptr<std::atomic<bool>> pCancel;
    };
    struct Orphan {
        QString path;
        qint64 bytes = 0;
        bool analysis = false;
    };

    void queueKeep(const QString& location, const std::shared_ptr<StemCache>& pCache);
    void workerLoop();
    void restore(const Task& task);
    /// False when it has to be done again later (a deck started playing)
    bool keep(const Task& task);
    /// False when it stopped because a deck started playing or a restore came
    bool scan(std::vector<Orphan>* pOrphans);
    void cleanup();
    /// Scan: is a kept stem file still the stems of its track?
    bool stemFileBelongs(const QString& path, const QString& root, const StemFileInfo& info);
    bool shouldYield() const;
    /// Removes the kept stems not used for the longest time until the folder
    /// is within the limit (never keepPath)
    void prune(const QString& folder, const QString& keepPath);

    std::function<void()> m_restoreDone;
    std::thread m_thread;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_quit = false;
    std::deque<Task> m_restores;
    std::deque<Task> m_keeps;
    bool m_scanRequested = false;
    bool m_cleanupRequested = false;
    std::chrono::steady_clock::time_point m_nextScan;
    std::chrono::steady_clock::time_point m_lastScan;
    QHash<QString, std::shared_ptr<std::atomic<bool>>> m_groupCancel; // main thread
    Orphans m_orphans;
    std::vector<Orphan> m_orphanFiles;

    std::atomic<bool> m_playing{false};
    std::atomic<bool> m_keepStems{true};
    std::atomic<bool> m_paused{false};
    std::atomic<qint64> m_limitBytes{0};
    std::atomic<bool> m_restorePending{false};
    // Stops a write (or a scan) when a deck starts playing or a restore comes
    std::atomic<bool> m_yield{false};
};

} // namespace stems
} // namespace mixxx
