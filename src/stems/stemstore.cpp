#include "stems/stemstore.h"

#ifdef __linux__
#include <pthread.h>
#endif
#include <utime.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStorageInfo>
#include <algorithm>
#include <vector>

#include "library/rekordbox/deviceanalysisstore.h"
#include "sources/soundsourceproxy.h"
#include "stems/separator.h"
#include "stems/stemcache.h"
#include "stems/stemfile.h"
#include "track/track.h"
#include "util/logger.h"
#include "util/threadpriority.h"

namespace mixxx {
namespace stems {

namespace {

// The kept drums and vocals come back into the cache as they were
static_assert(kStemFileScale == kStemSteps);

// Restore: how much of a track may be unreadable and still be its end
constexpr qint64 kMaxHeldSeconds = 30;

const Logger kLogger("StemStore");

using Clock = std::chrono::steady_clock;
// The first look for files left behind, then every half hour (only while no
// deck plays)
constexpr auto kFirstScan = std::chrono::minutes(2);
constexpr auto kScanInterval = std::chrono::minutes(30);
// A scan asked by the interface (the Dashboard is opened) at most this often
constexpr auto kMinScanInterval = std::chrono::minutes(5);
// Sanity limit of the walk over a drive (for the stems made on a PC, whose
// files only name the track by a hash)
constexpr int kMaxWalkEntries = 200000;
// Copying kept stems back while a deck plays: multiple of real time (a 5
// minute track in ~15 s instead of ~3 s; the deck being loaded plays the
// plain track until then)
constexpr qint64 kRestoreSpeedWhilePlaying = 20;
// Free space left after writing kept stems: a drive must keep room for the
// analyses, the SoundCloud downloads and the rest; the phone as much as the
// stem cache leaves (StemCache)
constexpr qint64 kMinFreeOnDrive = qint64(1) << 30;
constexpr qint64 kMinFreeOnPhone = qint64(2) << 30;

AudioSourcePointer openStereo(const TrackPointer& pTrack) {
    AudioSource::OpenParams params;
    params.setChannelCount(audio::ChannelCount::stereo());
    auto pSource = SoundSourceProxy(pTrack).openAudioSource(params);
    if (!pSource ||
            pSource->getSignalInfo().getChannelCount() != audio::ChannelCount::stereo() ||
            !StemCache::supports(pSource->getSignalInfo().getSampleRate().value()) ||
            pSource->frameIndexRange().start() != 0) {
        return nullptr;
    }
    return pSource;
}

/// count frames of the mix from start (zeros past the end), as the deck and
/// the separation decode them
bool readMix(AudioSource& source,
        qint64 start,
        qint64 count,
        float* pStereo,
        bool* pShort = nullptr) {
    if (pShort) {
        *pShort = false;
    }
    std::fill(pStereo, pStereo + count * 2, 0.0f);
    const IndexRange wanted = IndexRange::forward(start, count);
    const IndexRange readable = intersect(wanted, source.frameIndexRange());
    if (readable.empty()) {
        return start >= 0;
    }
    const auto result = source.readSampleFrames(WritableSampleFrames(readable,
            SampleBuffer::WritableSlice(pStereo + (readable.start() - start) * 2,
                    readable.length() * 2)));
    if (pShort) {
        // Less than the source says it has: its end, or a read error
        *pShort = result.frameIndexRange() != readable;
    }
    return !result.frameIndexRange().empty();
}

/// Kept stems are ordered by last use with the time of their file
void touch(const QString& path) {
    ::utime(QFile::encodeName(path).constData(), nullptr);
}

QByteArray probeOf(AudioSource& source) {
    return computeProbe(source.frameLength(), [&source](qint64 start, qint64 count, float* pOut) {
        return readMix(source, start, count, pOut);
    });
}

/// The folders that may hold MIXXX/: the mounted drives, the shared storage
/// of the phone and the copies of the drives imported from USB
QStringList scanRoots() {
    QStringList roots;
    const auto add = [&roots](const QString& root) {
        if (!root.isEmpty() && !roots.contains(root) &&
                QFileInfo(root + QStringLiteral("/MIXXX")).isDir()) {
            roots.append(root);
        }
    };
    const QFileInfoList storage = QDir(QStringLiteral("/storage"))
                                          .entryInfoList(QDir::AllDirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& dir : storage) {
        if (dir.fileName() != QStringLiteral("emulated") && dir.fileName() != QStringLiteral("self")) {
            add(dir.absoluteFilePath());
        }
    }
    const QList<QStorageInfo> volumes = QStorageInfo::mountedVolumes();
    for (const QStorageInfo& volume : volumes) {
        const QString root = volume.rootPath();
        if ((root.startsWith(QStringLiteral("/storage/")) &&
                    !root.startsWith(QStringLiteral("/storage/emulated"))) ||
                root.startsWith(QStringLiteral("/media/")) ||
                root.startsWith(QStringLiteral("/run/media/")) ||
                root.startsWith(QStringLiteral("/mnt/"))) {
            add(root);
        }
    }
    add(QStringLiteral("/storage/emulated/0"));
    for (const QString& base : {QStringLiteral("/storage/emulated/0/RekordboxUSB"),
                 QStringLiteral("/storage/emulated/0/Documents/UborosDJ/RekordboxUSB")}) {
        const QFileInfoList drives = QDir(base).entryInfoList(QDir::AllDirs | QDir::NoDotAndDotDot);
        for (const QFileInfo& drive : drives) {
            add(drive.absoluteFilePath());
        }
    }
    return roots;
}

/// The volume of an absolute path (/storage/XXXX-XXXX, /media/user/LABEL...)
/// is there: a track of a drive that is not plugged in is not "gone"
bool volumeOfPathMounted(const QString& path) {
    const QStringList parts = path.split(QChar('/'), Qt::SkipEmptyParts);
    if (parts.size() >= 2 && parts[0] == QStringLiteral("storage")) {
        return QFileInfo(QStringLiteral("/storage/") + parts[1]).isDir();
    }
    if (parts.size() >= 3 && parts[0] == QStringLiteral("media")) {
        return QFileInfo(QStringLiteral("/media/") + parts[1] + QChar('/') + parts[2]).isDir();
    }
    if (parts.size() >= 4 && parts[0] == QStringLiteral("run") && parts[1] == QStringLiteral("media")) {
        return QFileInfo(QStringLiteral("/run/media/") + parts[2] + QChar('/') + parts[3]).isDir();
    }
    return true;
}

} // namespace

StemStore::StemStore(std::function<void()> restoreDone)
        : m_restoreDone(std::move(restoreDone)),
          m_nextScan(Clock::now() + kFirstScan),
          // The interface asks for a scan as soon as it is built: not during
          // the start of the app, the first one comes after kFirstScan
          m_lastScan(Clock::now()) {
    m_thread = std::thread([this] { workerLoop(); });
}

StemStore::~StemStore() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_quit = true;
        for (const auto& task : m_restores) {
            task.pCancel->store(true);
        }
        for (const auto& pCancel : std::as_const(m_groupCancel)) {
            pCancel->store(true);
        }
    }
    m_yield.store(true);
    m_wake.notify_all();
    if (m_thread.joinable()) {
        m_thread.join();
    }
}

// static
QString StemStore::findStemFile(const QString& trackLocation) {
    const QList<StemFileLocation> locations = stemFileLocations(trackLocation);
    for (const StemFileLocation& location : locations) {
        if (QFileInfo(location.path).isFile()) {
            return location.path;
        }
    }
    return QString();
}

void StemStore::trackLoaded(const QString& group,
        const TrackPointer& pTrack,
        const std::shared_ptr<StemCache>& pCache,
        const QString& stemFile) {
    // A restore still running for the previous track of the deck stops
    auto& pCancel = m_groupCancel[group];
    if (pCancel) {
        pCancel->store(true);
    }
    pCancel = std::make_shared<std::atomic<bool>>(false);
    if (!pTrack || !pCache) {
        return;
    }
    const bool complete = pCache->isComplete();
    if (complete) {
        // Separated before (or kept on another drive): keep them next to it
        queueKeep(pTrack->getLocation(), pCache);
        return;
    }
    if (stemFile.isEmpty()) {
        return;
    }
    Task task;
    task.group = group;
    task.location = pTrack->getLocation();
    task.frames = pCache->frames();
    task.sampleRate = pCache->sampleRate();
    task.pTrack = pTrack;
    task.pCache = pCache;
    task.stemFile = stemFile;
    task.pCancel = pCancel;
    std::lock_guard<std::mutex> lock(m_mutex);
    // Until the stems are copied in, the separation waits (no work done
    // twice)
    pCache->setRestoring(true);
    m_restores.push_back(std::move(task));
    m_restorePending.store(true);
    m_yield.store(true);
    m_wake.notify_all();
}

void StemStore::queueKeep(const QString& location, const std::shared_ptr<StemCache>& pCache) {
    Task task;
    task.location = location;
    task.frames = pCache->frames();
    task.sampleRate = pCache->sampleRate();
    task.pWeakCache = pCache;
    task.pCancel = std::make_shared<std::atomic<bool>>(false);
    std::lock_guard<std::mutex> lock(m_mutex);
    // Once per track (it may be loaded many times while the decks play)
    m_keeps.erase(std::remove_if(m_keeps.begin(),
                          m_keeps.end(),
                          [&location](const Task& other) {
                              return other.location == location;
                          }),
            m_keeps.end());
    m_keeps.push_back(std::move(task));
    m_wake.notify_all();
}

void StemStore::separationComplete(const TrackPointer& pTrack,
        const std::shared_ptr<StemCache>& pCache) {
    if (!pTrack || !pCache || !pCache->isComplete()) {
        return;
    }
    queueKeep(pTrack->getLocation(), pCache);
}

void StemStore::setPlaying(bool playing) {
    if (m_playing.exchange(playing) == playing) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_yield.store(playing || m_restorePending.load());
    m_wake.notify_all();
}

void StemStore::setKeepStems(bool keep) {
    m_keepStems.store(keep);
}

void StemStore::setLimitBytes(qint64 bytes) {
    m_limitBytes.store(bytes);
}

void StemStore::prune(const QString& folder, const QString& keepPath) {
    const qint64 limit = m_limitBytes.load();
    if (limit <= 0) {
        return;
    }
    QFileInfoList files = QDir(folder).entryInfoList(
            {QStringLiteral("*") + kStemFileSuffix}, QDir::Files);
    qint64 total = 0;
    for (const QFileInfo& file : std::as_const(files)) {
        total += file.size();
    }
    if (total <= limit) {
        return;
    }
    std::sort(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
        return a.lastModified() < b.lastModified();
    });
    int removed = 0;
    qint64 bytes = 0;
    for (const QFileInfo& file : std::as_const(files)) {
        if (total <= limit || shouldYield()) {
            break;
        }
        if (file.absoluteFilePath() == keepPath) {
            continue;
        }
        if (QFile::remove(file.absoluteFilePath())) {
            total -= file.size();
            bytes += file.size();
            ++removed;
        }
    }
    if (removed > 0) {
        kLogger.info() << "Removed the" << removed << "kept stems not used for the longest time in"
                       << folder << "," << bytes / (1 << 20) << "MB, limit" << limit / (1 << 20)
                       << "MB";
    }
}

void StemStore::requestScan(bool force) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!force && Clock::now() - m_lastScan < kMinScanInterval) {
        return;
    }
    m_scanRequested = true;
    m_wake.notify_all();
}

void StemStore::requestCleanup() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_cleanupRequested = true;
    m_wake.notify_all();
}

StemStore::Orphans StemStore::orphans() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_orphans;
}

bool StemStore::shouldYield() const {
    return m_yield.load(std::memory_order_relaxed);
}

void StemStore::workerLoop() {
#ifdef __linux__
    pthread_setname_np(pthread_self(), "StemStore");
#endif
    mixxx::demoteCurrentThreadToBackground(mixxx::kThreadNiceLowest, "StemStore");
    std::unique_lock<std::mutex> lock(m_mutex);
    while (!m_quit) {
        if (!m_restores.empty()) {
            const Task task = std::move(m_restores.front());
            m_restores.pop_front();
            lock.unlock();
            restore(task);
            lock.lock();
            m_restorePending.store(!m_restores.empty());
            m_yield.store(m_playing.load() || m_restorePending.load());
            continue;
        }
        if (!m_playing.load()) {
            if (!m_keeps.empty()) {
                Task task = std::move(m_keeps.front());
                m_keeps.pop_front();
                lock.unlock();
                const bool done = keep(task);
                lock.lock();
                if (!done) {
                    // A deck started playing or a restore came: later
                    m_keeps.push_front(std::move(task));
                }
                continue;
            }
            if (m_cleanupRequested) {
                m_cleanupRequested = false;
                m_orphans.busy = 2;
                lock.unlock();
                cleanup();
                lock.lock();
                m_orphans.busy = 0;
                continue;
            }
            if (m_scanRequested || Clock::now() >= m_nextScan) {
                m_scanRequested = false;
                m_orphans.busy = 1;
                lock.unlock();
                std::vector<Orphan> found;
                const bool complete = scan(&found);
                lock.lock();
                m_orphans.busy = 0;
                m_nextScan = Clock::now() + kScanInterval;
                if (complete) {
                    m_lastScan = Clock::now();
                    Orphans orphans;
                    for (const Orphan& orphan : found) {
                        (orphan.analysis ? orphans.analyses : orphans.stems) += 1;
                        orphans.bytes += orphan.bytes;
                    }
                    orphans.scanned = true;
                    m_orphans = orphans;
                    m_orphanFiles = std::move(found);
                } else {
                    // Stopped by a deck that plays: again when they stop
                    m_scanRequested = true;
                }
                continue;
            }
        }
        if (m_playing.load()) {
            // setPlaying() and the requests wake it
            m_wake.wait(lock);
        } else {
            m_wake.wait_until(lock, m_nextScan);
        }
    }
}

void StemStore::restore(const Task& task) {
    StemCache& cache = *task.pCache;
    const auto finish = [this, &task]() {
        task.pCache->setRestoring(false);
        m_restoreDone();
    };
    const auto started = Clock::now();
    const QString& location = task.location;
    StemFileInfo info;
    if (task.pCancel->load() || !readStemFileInfo(task.stemFile, &info)) {
        if (!task.pCancel->load()) {
            kLogger.warning() << "Not a readable stem file:" << task.stemFile;
        }
        finish();
        return;
    }
    const auto level = static_cast<StemCache::Level>(
            std::clamp(info.level, int(StemCache::kLight), int(StemCache::kBest)));
    if (cache.minLevel(0, cache.frames()) >= level) {
        finish();
        return;
    }
    AudioSourcePointer pSource;
    if (info.frames == cache.frames() && info.sampleRate == cache.sampleRate()) {
        pSource = openStereo(task.pTrack);
    }
    if (!pSource || pSource->frameLength() != cache.frames() ||
            static_cast<int>(pSource->getSignalInfo().getSampleRate().value()) != cache.sampleRate() ||
            probeOf(*pSource) != info.probe) {
        // The link is broken: the track is separated as if it had none, and
        // the Dashboard proposes to delete the old file (it is also replaced
        // when the new stems are kept)
        kLogger.info() << "The kept stems" << task.stemFile << "do not match"
                       << location << "any more: not used";
        finish();
        requestScan(true);
        return;
    }
    if (!cache.reserve()) { // a long track: no room on the phone for its stems
        finish();
        return;
    }
    std::vector<float> mix;
    std::vector<float> stems;
    struct Held {
        qint64 start;
        qint64 count;
        std::vector<float> stems;
    };
    std::vector<Held> held;
    qint64 heldFrames = 0;
    const bool ok = decodeStemFile(task.stemFile,
            [&](qint64 start, qint64 count, const int16_t* pIn) {
                if (task.pCancel->load(std::memory_order_relaxed)) {
                    return false;
                }
                if (cache.minLevel(start, start + count) >= level) {
                    return true; // as good already
                }
                mix.resize(size_t(count) * 2);
                bool shortRead = false;
                readMix(*pSource, start, count, mix.data(), &shortRead);
                if (!shortRead && !held.empty()) {
                    // The track could not be read before this point, and
                    // can again: a read error, not its end. Bass + melody
                    // (track - drums - vocals) would be wrong there.
                    held.clear();
                    kLogger.warning() << "Read error in" << location
                                      << ": its stems are not copied from here on";
                    return false;
                }
                stems.resize(size_t(count) * 6);
                for (qint64 i = 0; i < count; ++i) {
                    const float drumsL = pIn[4 * i] / kStemFileScale;
                    const float drumsR = pIn[4 * i + 1] / kStemFileScale;
                    const float vocalsL = pIn[4 * i + 2] / kStemFileScale;
                    const float vocalsR = pIn[4 * i + 3] / kStemFileScale;
                    float* pOut = stems.data() + 6 * i;
                    pOut[0] = drumsL;
                    pOut[1] = drumsR;
                    pOut[4] = vocalsL;
                    pOut[5] = vocalsR;
                    // Bass + melody: the rest of the track, as the separation writes it
                    setBassMelodyToRest(pOut, mix[2 * i], mix[2 * i + 1]);
                }
                if (shortRead) {
                    // Written at the end, if nothing readable follows. A file a few seconds
                    // shorter than it says is its end; much more is a drive gone (an hour of
                    // held stems would not fit in memory)
                    heldFrames += count;
                    if (heldFrames > kMaxHeldSeconds * cache.sampleRate()) {
                        held.clear();
                        kLogger.warning() << "Cannot read" << location
                                          << ": its stems are not copied from here on";
                        return false;
                    }
                    held.push_back({start, count, stems});
                    return true;
                }
                cache.write(start, count, stems.data(), level);
                if (m_playing.load(std::memory_order_relaxed)) {
                    // A deck plays (maybe from the same drive): at most ~20
                    // times real time, its reads and the audio come first
                    std::this_thread::sleep_for(std::chrono::microseconds(
                            count * 1000000 / (cache.sampleRate() * kRestoreSpeedWhilePlaying)));
                }
                return true;
            });
    if (ok) {
        for (const Held& block : held) {
            cache.write(block.start, block.count, block.stems.data(), level);
        }
    }
    // A chunk left half copied (damaged file, deck reloaded) must not count
    // as half written for the separation that goes on with this cache
    cache.beginPass();
    const double seconds = std::chrono::duration<double>(Clock::now() - started).count();
    if (ok) {
        kLogger.info() << "Stems of" << location << "copied from" << task.stemFile
                       << "in" << seconds << "s, level" << int(level) << ","
                       << cache.readyChunkCount() << "/" << cache.chunkCount() << "chunks ready";
        touch(task.stemFile); // used now
        // A new tag changed the size or the time of the file, not its audio
        const QFileInfo trackInfo(location);
        if (!m_playing.load() &&
                (trackInfo.size() != info.fileSize ||
                        trackInfo.lastModified().toSecsSinceEpoch() != info.fileMTime)) {
            updateStemFileStamp(task.stemFile,
                    trackInfo.size(),
                    trackInfo.lastModified().toSecsSinceEpoch());
        }
    } else if (!task.pCancel->load()) {
        kLogger.warning() << "Could not copy all the stems of" << location << "from"
                          << task.stemFile << "(damaged file?):"
                          << cache.readyChunkCount() << "/" << cache.chunkCount()
                          << "chunks ready, the rest is separated";
    }
    finish();
}

bool StemStore::keep(const Task& task) {
    if (!m_keepStems.load()) {
        return true;
    }
    const QString& location = task.location;
    std::shared_ptr<StemCache> pCache = task.pWeakCache.lock();
    if (!pCache) {
        // No deck has it any more: only if it was not removed to make room
        if (!StemCache::exists(location)) {
            return true;
        }
        pCache = StemCache::open(location, task.frames, task.sampleRate);
        if (!pCache) {
            return true;
        }
    }
    StemCache& cache = *pCache;
    if (!cache.isComplete()) {
        return true;
    }
    const auto started = Clock::now();
    const StemCache::Level level = cache.minLevel(0, cache.frames());
    const QFileInfo trackInfo(location);
    if (!trackInfo.isFile()) {
        return true;
    }
    const qint64 trackSize = trackInfo.size();
    const qint64 trackMTime = trackInfo.lastModified().toSecsSinceEpoch();
    const QList<StemFileLocation> locations = stemFileLocations(location);
    // Kept already, at this quality or a better one? Files whose track has
    // another size or time now are compared by the audio below.
    QList<QPair<QString, QByteArray>> restamped;
    for (const StemFileLocation& existing : locations) {
        StemFileInfo info;
        if (QFileInfo(existing.path).isFile() && readStemFileInfo(existing.path, &info) &&
                info.frames == cache.frames() && info.level >= level) {
            if (info.fileSize == trackSize && info.fileMTime == trackMTime) {
                touch(existing.path); // used now
                return true;
            }
            restamped.append({existing.path, info.probe});
        }
    }
    const AudioSourcePointer pSource = openStereo(Track::newTemporary(location));
    if (!pSource || pSource->frameLength() != cache.frames() ||
            static_cast<int>(pSource->getSignalInfo().getSampleRate().value()) != cache.sampleRate()) {
        return true;
    }
    StemFileInfo info;
    info.probe = probeOf(*pSource);
    if (info.probe.isEmpty()) {
        return true;
    }
    for (const auto& existing : std::as_const(restamped)) {
        if (existing.second == info.probe) {
            // Same audio (a new tag): only the stamp is brought up to date
            updateStemFileStamp(existing.first, trackSize, trackMTime);
            return true;
        }
    }
    info.fileSize = trackSize;
    info.fileMTime = trackMTime;
    info.frames = cache.frames();
    info.sampleRate = cache.sampleRate();
    info.level = level;
    const auto fetch = [&cache](qint64 start, qint64 count, int16_t* pOut) {
        cache.readDrumsVocals(static_cast<long>(start), static_cast<long>(count), pOut);
    };
    // Upper bound of the file (FLAC is about 1/3 of this)
    const qint64 rawBytes = qint64(cache.frames()) * kStemFileChannels * qint64(sizeof(int16_t));
    for (const StemFileLocation& target : locations) {
        if (shouldYield()) {
            return false;
        }
        {
            const QString folder = QFileInfo(target.path).absolutePath();
            QString existing = folder;
            while (!QFileInfo(existing).isDir() && existing.contains(QChar('/'))) {
                existing = existing.left(existing.lastIndexOf(QChar('/')));
            }
            const qint64 minFree = target.root.isEmpty() ||
                            target.root.startsWith(QStringLiteral("/storage/emulated"))
                    ? kMinFreeOnPhone
                    : kMinFreeOnDrive;
            const qint64 available = QStorageInfo(existing).bytesAvailable();
            if (available >= 0 && available - rawBytes < minFree) {
                kLogger.info() << "Not enough room to keep the stems in" << folder << ":"
                               << available / (1 << 20) << "MB free";
                continue;
            }
        }
        info.relPath = target.relPath;
        if (writeStemFile(target.path, info, fetch, &m_yield)) {
            kLogger.info() << "Kept the stems of" << location << "in" << target.path
                           << QFileInfo(target.path).size() / (1 << 20) << "MB, level"
                           << int(level) << ","
                           << std::chrono::duration<double>(Clock::now() - started).count()
                           << "s";
            if (!target.root.isEmpty()) {
                // A copy kept in the app data while the drive was read-only
                QFile::remove(locations.last().path);
            }
            prune(QFileInfo(target.path).absolutePath(), target.path);
            return true;
        }
        if (shouldYield()) {
            return false;
        }
        kLogger.info() << "Cannot write" << target.path;
    }
    return true;
}

bool StemStore::stemFileBelongs(const QString& path, const QString& root, const StemFileInfo& info) {
    const QString trackPath = root.isEmpty() ? info.relPath : root + QChar('/') + info.relPath;
    // Only under the name of its own path (a file renamed by hand is not used)
    if (QFileInfo(path).fileName() != stemFileName(info.relPath)) {
        return false;
    }
    const QFileInfo trackInfo(trackPath);
    if (!trackInfo.isFile()) {
        // A track of a drive that is not plugged in is not gone
        return root.isEmpty() && !volumeOfPathMounted(trackPath);
    }
    if (trackInfo.size() == info.fileSize &&
            trackInfo.lastModified().toSecsSinceEpoch() == info.fileMTime) {
        return true;
    }
    // Size or time changed: a new tag, or other audio? Decode a few places.
    const AudioSourcePointer pSource = openStereo(Track::newTemporary(trackPath));
    if (!pSource || pSource->frameLength() != info.frames || probeOf(*pSource) != info.probe) {
        return false;
    }
    updateStemFileStamp(path, trackInfo.size(), trackInfo.lastModified().toSecsSinceEpoch());
    return true;
}

bool StemStore::scan(std::vector<Orphan>* pOrphans) {
    const auto started = Clock::now();
    const auto addOrphan = [pOrphans](const QFileInfo& file, bool analysis) {
        pOrphans->push_back(Orphan{file.absoluteFilePath(), file.size(), analysis});
    };
    // Kept stems: <root>/MIXXX/STEMS, and the app data (root "")
    QStringList roots = scanRoots();
    roots.append(QString());
    for (const QString& root : std::as_const(roots)) {
        const QDir stemsDir(root.isEmpty() ? appStemStoreDir() : root + QChar('/') + kStemStoreDir);
        const QFileInfoList stemFiles = stemsDir.entryInfoList(
                {QStringLiteral("*") + kStemFileSuffix,
                        QStringLiteral("*") + kStemFileSuffix + QStringLiteral(".part"),
                        QStringLiteral("*.mxstem")},
                QDir::Files);
        // The stems made on a PC only name their track by the hash of its
        // path: the hashes of the files of the drive, when there are some
        QSet<QString> hashes;
        bool hashesReady = false;
        for (const QFileInfo& file : stemFiles) {
            if (shouldYield()) {
                return false;
            }
            const QString name = file.fileName();
            if (name.endsWith(QStringLiteral(".part"))) {
                // Left by a write that stopped (this thread is the writer)
                addOrphan(file, false);
                continue;
            }
            if (name.endsWith(QStringLiteral(".mxstem"))) {
                if (root.isEmpty()) {
                    continue;
                }
                if (!hashesReady) {
                    QStringList dirs{root};
                    int entries = 0;
                    bool complete = true;
                    while (!dirs.isEmpty()) {
                        const QString dir = dirs.takeLast();
                        const QFileInfoList children = QDir(dir).entryInfoList(
                                QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
                        for (const QFileInfo& child : children) {
                            if (++entries > kMaxWalkEntries) {
                                complete = false;
                                break;
                            }
                            if (child.isDir()) {
                                const QString childName = child.fileName();
                                if (!childName.startsWith(QChar('.')) &&
                                        childName != QStringLiteral("MIXXX") &&
                                        childName != QStringLiteral("PIONEER") &&
                                        childName != QStringLiteral("Android") &&
                                        childName != QStringLiteral("LOST.DIR") &&
                                        childName != QStringLiteral("System Volume Information")) {
                                    dirs.append(child.absoluteFilePath());
                                }
                                continue;
                            }
                            hashes.insert(stemFileName(QDir(root).relativeFilePath(
                                                               child.absoluteFilePath()))
                                            .left(24));
                        }
                        if (!complete) {
                            break;
                        }
                        if (shouldYield()) {
                            return false;
                        }
                    }
                    hashesReady = true;
                    if (!complete) {
                        kLogger.info() << "Too many files on" << root
                                       << ": the stems made on a PC are not checked";
                        hashes.clear();
                    }
                }
                if (!hashes.isEmpty() && !hashes.contains(name.left(24))) {
                    addOrphan(file, false);
                }
                continue;
            }
            StemFileInfo info;
            if (!readStemFileInfo(file.absoluteFilePath(), &info)) {
                continue; // not ours or of another version: left alone
            }
            if (!stemFileBelongs(file.absoluteFilePath(), root, info)) {
                addOrphan(file, false);
            }
        }
        // A limit made smaller in the options
        prune(stemsDir.absolutePath(), QString());
        if (root.isEmpty()) {
            continue;
        }
        // Analyses of the drive
        const QFileInfoList analyses = QDir(root + QStringLiteral("/MIXXX/ANLZ"))
                                               .entryInfoList({QStringLiteral("*.mxa")}, QDir::Files);
        for (const QFileInfo& file : analyses) {
            if (shouldYield()) {
                return false;
            }
            if (deviceanalysis::sidecarState(root, file.absoluteFilePath()) !=
                    deviceanalysis::SidecarState::Valid) {
                addOrphan(file, true);
            }
        }
    }
    qint64 bytes = 0;
    for (const Orphan& orphan : *pOrphans) {
        bytes += orphan.bytes;
    }
    kLogger.info() << "Looked for files left behind in" << roots.size() - 1 << "drives in"
                   << std::chrono::duration<double>(Clock::now() - started).count() << "s:"
                   << pOrphans->size() << "files," << bytes / (1 << 20) << "MB";
    return true;
}

void StemStore::cleanup() {
    std::vector<Orphan> found;
    if (!scan(&found)) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_cleanupRequested = true; // when the decks stop
        return;
    }
    std::vector<Orphan> left;
    int deleted = 0;
    qint64 bytes = 0;
    for (const Orphan& orphan : found) {
        if (!shouldYield() && QFile::remove(orphan.path)) {
            ++deleted;
            bytes += orphan.bytes;
        } else {
            left.push_back(orphan);
        }
    }
    kLogger.info() << "Deleted" << deleted << "files left behind," << bytes / (1 << 20) << "MB";
    std::lock_guard<std::mutex> lock(m_mutex);
    Orphans orphans;
    for (const Orphan& orphan : left) {
        (orphan.analysis ? orphans.analyses : orphans.stems) += 1;
        orphans.bytes += orphan.bytes;
    }
    orphans.scanned = true;
    m_orphans = orphans;
    m_orphanFiles = std::move(left);
    m_lastScan = Clock::now();
}

} // namespace stems
} // namespace mixxx
