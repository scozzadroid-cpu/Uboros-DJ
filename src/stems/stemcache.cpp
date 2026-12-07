#include "stems/stemcache.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QMutex>
#include <QHash>
#include <QStandardPaths>
#include <QStorageInfo>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <linux/falloc.h>
#include <sys/stat.h>

#include "stems/separator.h"
#include "util/logger.h"

namespace mixxx {
namespace stems {

namespace {

const Logger kLogger("StemCache");

// 2: the ready flag of a chunk is its quality level. In version 1 it was
// 1 for ready, and only htdemucs existed: read as kBalanced.
constexpr char kMagic[8] = {'M', 'X', 'S', 'T', 'E', 'M', 'C', '2'};
constexpr char kMagicV1[8] = {'M', 'X', 'S', 'T', 'E', 'M', 'C', '1'};
constexpr int kHeaderSize = 64;
constexpr int kSlots = 6;               // 3 stereo stems
constexpr float kScale = kStemSteps;    // int16 with 2x headroom (stems can exceed the mix)

struct Header {
    char magic[8];
    int64_t frames;
    int32_t sampleRate;
    int32_t chunkFrames;
};

QString cacheDir() {
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) +
            QStringLiteral("/stems");
}

// A track takes ~30 MB per minute: keep about 20 tracks, and never leave
// the phone with less than 2 GB free because of the stems
constexpr qint64 kMaxCacheBytes = qint64(3) << 30;
constexpr qint64 kMinFreeBytes = qint64(2) << 30;

QString cachePath(const QString& trackLocation) {
    const QByteArray hash = QCryptographicHash::hash(
            trackLocation.toUtf8(), QCryptographicHash::Sha1)
                                    .toHex()
                                    .left(24);
    return cacheDir() + QChar('/') + QString::fromLatin1(hash) +
            QStringLiteral(".stemcache");
}

QMutex s_openMutex;
QHash<QString, int> s_openPaths; // caches mapped right now (per deck), never removed
// The cache of a track that is open now: the decks that load the same track
// share it (one count of the frames written, one generation)
QHash<QString, std::weak_ptr<StemCache>> s_openCaches;

bool isNoRoom(int error) {
    return error == ENOSPC || error == EFBIG || error == EDQUOT;
}

/// Disk space a file takes (a long track's cache is only given its length at first)
qint64 allocatedBytes(const QString& path) {
    struct stat info;
    return ::stat(QFile::encodeName(path).constData(), &info) == 0
            ? static_cast<qint64>(info.st_blocks) * 512
            : 0;
}

/// Removes the least recently used caches until the limits are met.
/// keepBytes: room needed for the cache at keepPath, which stays.
void pruneCache(qint64 keepBytes, const QString& keepPath) {
    QFileInfoList files = QDir(cacheDir()).entryInfoList(
            {QStringLiteral("*.stemcache")}, QDir::Files);
    std::sort(files.begin(), files.end(), [](const QFileInfo& a, const QFileInfo& b) {
        return a.lastModified() < b.lastModified();
    });
    qint64 total = keepBytes;
    for (const auto& file : std::as_const(files)) {
        if (file.absoluteFilePath() != keepPath) {
            total += allocatedBytes(file.absoluteFilePath());
        }
    }
    qint64 free = QStorageInfo(cacheDir()).bytesAvailable() -
            std::max<qint64>(0, keepBytes - allocatedBytes(keepPath));
    QMutexLocker locker(&s_openMutex);
    for (const auto& file : std::as_const(files)) {
        if (total <= kMaxCacheBytes && free >= kMinFreeBytes) {
            break;
        }
        if (s_openPaths.contains(file.absoluteFilePath())) {
            continue;
        }
        const qint64 size = allocatedBytes(file.absoluteFilePath());
        if (QFile::remove(file.absoluteFilePath())) {
            kLogger.info() << "Removed the old stems" << file.fileName()
                           << size / (1 << 20) << "MB";
            total -= size;
            free += size;
        }
    }
}

} // namespace

StemCache::StemCache(const QString& path, long frames)
        : m_file(path),
          m_frames(frames) {
}
// m_sampleRate is set by map()

StemCache::~StemCache() {
    if (m_pReady) {
        m_file.unmap(m_pReady - kHeaderSize);
    }
    m_file.close();
    QMutexLocker locker(&s_openMutex);
    const QString path = QFileInfo(m_file.fileName()).absoluteFilePath();
    if (--s_openPaths[path] <= 0) {
        s_openPaths.remove(path);
    }
    if (const auto it = s_openCaches.constFind(path);
            it != s_openCaches.constEnd() && it->expired()) {
        s_openCaches.erase(it);
    }
}

std::shared_ptr<StemCache> StemCache::open(const QString& trackLocation,
        long frames,
        int sampleRate) {
    if (frames <= 0 || sampleRate <= 0) {
        return nullptr;
    }
    if (isTooLong(frames, sampleRate)) {
        kLogger.info() << "Too long for instant stems:" << trackLocation << frames << "frames at"
                       << sampleRate << "Hz";
        return nullptr;
    }
    QDir().mkpath(cacheDir());
    const QString path = cachePath(trackLocation);
    const QString absolutePath = QFileInfo(path).absoluteFilePath();
    {
        QMutexLocker locker(&s_openMutex);
        if (const auto pOpen = s_openCaches.value(absolutePath).lock();
                pOpen && pOpen->m_frames == frames && pOpen->m_sampleRate == sampleRate) {
            return pOpen;
        }
        ++s_openPaths[absolutePath];
    }
    std::shared_ptr<StemCache> pCache(new StemCache(path, frames));
    // Old caches go before the new one is created: on a full phone even its header would fail
    if (isAutoLength(frames, sampleRate) && !QFile::exists(path)) {
        pruneCache(kHeaderSize + qint64(frames) * kSlots * qint64(sizeof(int16_t)), absolutePath);
    }
    if (!pCache->map(sampleRate)) {
        return nullptr;
    }
    // A track separated by itself takes its room now; a longer one only when its stems are
    // asked for: only loading it must not push the others out of the cache
    if (isAutoLength(frames, sampleRate) && !pCache->reserve()) {
        pCache->m_file.remove();
        return nullptr;
    }
    {
        QMutexLocker locker(&s_openMutex);
        s_openCaches.insert(absolutePath, pCache);
    }
    // The modification time orders the caches by last use
    pCache->m_file.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
    return pCache;
}

// static
bool StemCache::exists(const QString& trackLocation) {
    return QFile::exists(cachePath(trackLocation));
}

bool StemCache::reserve() {
    const qint64 size = m_file.size();
    const QString path = QFileInfo(m_file.fileName()).absoluteFilePath();
    const qint64 allocated = allocatedBytes(path);
    if (allocated >= size) {
        return true;
    }
    pruneCache(size, path);
    // A failed allocation keeps the blocks it got: only start with the room there
    const qint64 available = QStorageInfo(cacheDir()).bytesAvailable();
    const qint64 keepFree = isAutoLength(m_frames, m_sampleRate) ? 0 : kMinFreeBytes;
    if (available >= 0 && available - (size - allocated) < keepFree) {
        kLogger.warning() << "No room for the stems of this track (" << size / (1 << 20) << "MB,"
                          << available / (1 << 20) << "MB free )";
        return false;
    }
    // A file only given its length gets its blocks when the separation writes through the
    // mapping: on a phone that filled up meanwhile that write ends the app (SIGBUS)
    const int error = ::posix_fallocate(m_file.handle(), 0, size);
    if (isNoRoom(error)) {
        kLogger.warning() << "No room for the stems of this track (" << size / (1 << 20)
                          << "MB ):" << std::strerror(error);
#ifdef FALLOC_FL_PUNCH_HOLE
        // Filled up meanwhile: what was just taken goes back (the file stays mapped)
        if (readyChunkCount() == 0) {
            const qint64 head = kHeaderSize + chunkCount();
            ::fallocate(m_file.handle(),
                    FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE,
                    head,
                    size - head);
        }
#endif
        return false;
    }
    return true;
}

bool StemCache::map(int sampleRate) {
    m_sampleRate = sampleRate;
    const qint64 size = kHeaderSize + chunkCount() +
            qint64(m_frames) * kSlots * qint64(sizeof(int16_t));
    if (!m_file.open(QIODevice::ReadWrite)) {
        kLogger.warning() << "Cannot open" << m_file.fileName() << m_file.errorString();
        return false;
    }
    Header header;
    bool valid = false;
    bool upgradeV1 = false;
    if (m_file.size() == size &&
            m_file.read(reinterpret_cast<char*>(&header), sizeof(header)) == sizeof(header)) {
        upgradeV1 = std::memcmp(header.magic, kMagicV1, sizeof(kMagicV1)) == 0;
        valid = (upgradeV1 || std::memcmp(header.magic, kMagic, sizeof(kMagic)) == 0) &&
                header.frames == m_frames && header.sampleRate == sampleRate &&
                header.chunkFrames == kChunkFrames;
    }
    if (!valid) {
        // New (or stale) cache: header, all chunks not ready
        if (!m_file.resize(0) || !m_file.resize(size)) {
            kLogger.warning() << "Cannot allocate" << size << "bytes for" << m_file.fileName();
            return false;
        }
        // The header and the flags are written right away: a write into a file with no
        // blocks on a full phone ends the app (SIGBUS)
        const int error = ::posix_fallocate(m_file.handle(), 0, kHeaderSize + chunkCount());
        if (isNoRoom(error)) {
            kLogger.warning() << "No room for the stems:" << std::strerror(error);
            m_file.remove();
            return false;
        }
        std::memset(&header, 0, sizeof(header));
        std::memcpy(header.magic, kMagic, sizeof(kMagic));
        header.frames = m_frames;
        header.sampleRate = sampleRate;
        header.chunkFrames = kChunkFrames;
        m_file.seek(0);
        m_file.write(reinterpret_cast<const char*>(&header), sizeof(header));
        m_file.flush();
    }
    uchar* pMap = m_file.map(0, size);
    if (!pMap) {
        kLogger.warning() << "Cannot map" << m_file.fileName();
        return false;
    }
    m_pReady = pMap + kHeaderSize;
    m_pData = reinterpret_cast<int16_t*>(m_pReady + chunkCount());
    m_chunkFill = std::make_unique<std::atomic<int32_t>[]>(chunkCount());
    for (long c = 0; c < chunkCount(); ++c) {
        if (!isChunkReady(c)) {
            // A chunk only half written by an earlier session is redone
            m_pReady[c] = 0;
        }
        if (upgradeV1 && isChunkReady(c)) {
            m_pReady[c] = kBalanced;
        }
        m_chunkFill[c].store(0, std::memory_order_relaxed);
    }
    if (upgradeV1) {
        std::memcpy(pMap, kMagic, sizeof(kMagic));
    }
    kLogger.info() << (valid ? "Reopened" : "Created") << m_file.fileName()
                   << readyChunkCount() << "/" << chunkCount() << "chunks ready";
    return true;
}

bool StemCache::isChunkReady(long chunk) const {
    if (chunk < 0 || chunk >= chunkCount()) {
        return false;
    }
    return __atomic_load_n(&m_pReady[chunk], __ATOMIC_ACQUIRE) != 0;
}

long StemCache::readyChunkCount() const {
    long count = 0;
    for (long c = 0; c < chunkCount(); ++c) {
        count += isChunkReady(c) ? 1 : 0;
    }
    return count;
}

void StemCache::beginPass() {
    for (long c = 0; c < chunkCount(); ++c) {
        m_chunkFill[c].store(0, std::memory_order_relaxed);
    }
}

StemCache::Level StemCache::chunkLevel(long chunk) const {
    if (chunk < 0 || chunk >= chunkCount()) {
        return kNotReady;
    }
    return static_cast<Level>(__atomic_load_n(&m_pReady[chunk], __ATOMIC_ACQUIRE));
}

StemCache::Level StemCache::minLevel(long start, long end) const {
    start = std::max(0L, start);
    end = std::min(end, m_frames);
    if (start >= end) {
        return kBest;
    }
    Level level = kBest;
    for (long c = start / kChunkFrames; c <= (end - 1) / kChunkFrames; ++c) {
        level = std::min(level, chunkLevel(c));
    }
    return level;
}

void StemCache::write(long start, long count, const float* stems, Level level) {
    start = std::max(0L, start);
    count = std::min(count, m_frames - start);
    if (count <= 0) {
        return;
    }
    bool changed = false;
    for (long frame = start; frame < start + count;) {
        const long chunk = frame / kChunkFrames;
        const long chunkStart = chunk * kChunkFrames;
        const long chunkLength = std::min(kChunkFrames, m_frames - chunkStart);
        const long n = std::min(start + count, chunkStart + chunkLength) - frame;
        if (chunkLevel(chunk) > level) {
            // Better stems are there already (kept next to the track, or
            // from a pass at the best quality): they stay
            frame += n;
            continue;
        }
        int16_t* dst = m_pData + frame * kSlots;
        const float* src = stems + (frame - start) * kSlots;
        for (long i = 0; i < n * kSlots; ++i) {
            const float v = std::clamp(src[i] * kScale, -32768.0f, 32767.0f);
            dst[i] = static_cast<int16_t>(v);
        }
        const int32_t filled = m_chunkFill[chunk].fetch_add(
                static_cast<int32_t>(n), std::memory_order_acq_rel) + static_cast<int32_t>(n);
        if (filled >= chunkLength && chunkLevel(chunk) < level) {
            // The data above is visible before the flag (release)
            __atomic_store_n(&m_pReady[chunk], static_cast<uint8_t>(level), __ATOMIC_RELEASE);
            changed = true;
        }
        frame += n;
    }
    if (changed) {
        m_generation.fetch_add(1, std::memory_order_acq_rel);
    }
}

void StemCache::readDrumsVocals(long start, long count, int16_t* out4) const {
    for (long i = 0; i < count; ++i) {
        const long frame = start + i;
        int16_t* o = out4 + i * 4;
        if (frame < 0 || frame >= m_frames) {
            o[0] = o[1] = o[2] = o[3] = 0;
            continue;
        }
        const int16_t* s = m_pData + frame * kSlots;
        o[0] = s[0];
        o[1] = s[1];
        o[2] = s[4];
        o[3] = s[5];
    }
}

void StemCache::readSlots(long start, long count, const float* mixStereo, float* out8) const {
    constexpr float kInverseScale = 1.0f / kScale;
    // One look at the ready flag per chunk, then plain loops
    for (long i = 0; i < count;) {
        const long frame = start + i;
        long n = count - i;
        bool ready = false;
        if (frame < 0) {
            n = std::min(n, -frame);
        } else if (frame < m_frames) {
            const long chunk = frame / kChunkFrames;
            n = std::min({n, (chunk + 1) * kChunkFrames - frame, m_frames - frame});
            ready = isChunkReady(chunk);
        }
        float* o = out8 + i * 8;
        if (ready) {
            const int16_t* s = m_pData + frame * kSlots;
            for (long k = 0; k < n; ++k, s += kSlots, o += 8) {
                o[0] = s[0] * kInverseScale; // drums
                o[1] = s[1] * kInverseScale;
                o[2] = s[2] * kInverseScale; // bass + melody
                o[3] = s[3] * kInverseScale;
                o[4] = 0.0f;                 // silent third slot
                o[5] = 0.0f;
                o[6] = s[4] * kInverseScale; // vocals
                o[7] = s[5] * kInverseScale;
            }
        } else {
            const float* m = mixStereo + 2 * i;
            for (long k = 0; k < n; ++k, m += 2, o += 8) {
                o[0] = o[1] = 0.0f;
                o[2] = m[0];
                o[3] = m[1];
                o[4] = o[5] = o[6] = o[7] = 0.0f;
            }
        }
        i += n;
    }
}

} // namespace stems
} // namespace mixxx
