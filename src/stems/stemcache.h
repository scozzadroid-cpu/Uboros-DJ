#pragma once

#include <QFile>
#include <QString>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>

namespace mixxx {
namespace stems {

/// The stems computed on the device for one track, in a memory mapped file
/// of the app cache (so they survive reloading the track and do not stay in
/// RAM). Written by the separation thread, read by the caching reader worker
/// (decoding) and checked by the engine (which chunks became ready).
///
/// Layout: header, one ready flag per reader chunk (kChunkFrames frames),
/// then frames × 6 int16 (drums L R, bass + melody L R, vocals L R). Bass + melody is the
/// track minus the other two (setBassMelodyToRest()): the three are always the track.
class StemCache {
  public:
    /// Frames per ready flag = CachingReaderChunk::kFrames, so that a chunk
    /// of the reader is either all stems or all mix
    static constexpr long kChunkFrames = 8192;

    /// Longest track separated by itself (live stems, best quality while no deck plays)
    static constexpr long kMaxAutoSeconds = 20 * 60;
    /// Longest track that gets stems at all, when asked for: 60 minutes at 48 kHz are 2 GB of
    /// cache and about 2 GB of memory while separating
    static constexpr long kMaxSeconds = 60 * 60;
    /// Above this rate the two limits are counted in frames of this rate (a 96 kHz track:
    /// half the time), as the cache and the memory grow with the frames
    static constexpr long kLimitRate = 48000;

    static constexpr bool isAutoLength(long frames, int sampleRate) {
        return frames <= kMaxAutoSeconds * std::min<long>(sampleRate, kLimitRate);
    }
    static constexpr bool isTooLong(long frames, int sampleRate) {
        return frames > kMaxSeconds * std::min<long>(sampleRate, kLimitRate);
    }

    /// Sample rates a track can have to get stems (the networks work at 44.1 kHz, the other
    /// rates are resampled by the separation, see ResamplingSeparator)
    static constexpr bool supports(int sampleRate) {
        return sampleRate >= 8000 && sampleRate <= 192000;
    }

    /// Opens (or creates) the cache of a track. nullptr on failure.
    static std::shared_ptr<StemCache> open(const QString& trackLocation,
            long frames,
            int sampleRate);
    /// The cache file of a track is there (it may have been removed to make
    /// room): open() would not create it
    static bool exists(const QString& trackLocation);
    ~StemCache();

    long frames() const {
        return m_frames;
    }
    int sampleRate() const {
        return m_sampleRate;
    }
    /// Takes the room on disk for the whole cache (old caches over the limit are removed):
    /// before writing into it. False when there is none (a long track must also leave the
    /// phone with 2 GB free). open() does it for the tracks of isAutoLength()
    bool reserve();
    long chunkCount() const {
        return (m_frames + kChunkFrames - 1) / kChunkFrames;
    }
    QString path() const {
        return m_file.fileName();
    }

    /// Quality of the stems of a chunk, kept in the ready flag of the file
    enum Level : uint8_t {
        kNotReady = 0,
        kLight = 1,    // Spleeter, for slow phones
        kBalanced = 2, // htdemucs
        kBest = 3,     // SCNet, separated while no deck plays
    };

    /// Separation thread: stores final stems (6 floats per frame) and marks
    /// the chunks that are now complete as ready at this level (never lower
    /// than the level a chunk already has)
    void write(long start, long count, const float* stems, Level level);
    /// Separation thread: a new pass over the track starts; the frames
    /// written per chunk are counted from zero again
    void beginPass();

    bool isChunkReady(long chunk) const;
    Level chunkLevel(long chunk) const;
    /// Lowest level among the chunks of the frames [start, end)
    Level minLevel(long start, long end) const;
    bool isFrameReady(long frame) const {
        return frame >= 0 && frame < m_frames && isChunkReady(frame / kChunkFrames);
    }
    long readyChunkCount() const;
    bool isComplete() const {
        return readyChunkCount() == chunkCount();
    }
    /// True while the stems kept next to the track are copied in (StemStore):
    /// the separation of the track waits for it
    bool restoring() const {
        return m_restoring.load(std::memory_order_acquire);
    }
    void setRestoring(bool restoring) {
        m_restoring.store(restoring, std::memory_order_release);
    }
    /// Drums and vocals of [start, start + count) as stored: count frames ×
    /// 4 int16 (drums L R, vocals L R; 16384 = full scale)
    void readDrumsVocals(long start, long count, int16_t* out4) const;
    /// Changes whenever chunks become ready (the engine polls it)
    uint32_t generation() const {
        return m_generation.load(std::memory_order_acquire);
    }

    /// Reader: the 8 channels (4 stereo slots) of [start, start + count).
    /// Ready frames get the stems (slot 3 silent), the others the mix in
    /// slot 2 (bass + melody) so that they sound like the plain track.
    /// mixStereo may be null when every frame is ready.
    void readSlots(long start, long count, const float* mixStereo, float* out8) const;

  private:
    StemCache(const QString& path, long frames);
    bool map(int sampleRate);

    QFile m_file;
    long m_frames;
    int m_sampleRate = 0;
    uint8_t* m_pReady = nullptr; // chunkCount() flags
    int16_t* m_pData = nullptr;  // frames × 6
    // Frames written per chunk (a chunk is ready when all its frames are)
    std::unique_ptr<std::atomic<int32_t>[]> m_chunkFill;
    std::atomic<uint32_t> m_generation{0};
    std::atomic<bool> m_restoring{false};
};

} // namespace stems
} // namespace mixxx
