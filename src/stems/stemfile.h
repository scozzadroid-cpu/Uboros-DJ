#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <atomic>
#include <cstdint>
#include <functional>

namespace mixxx {
namespace stems {

/// The stems separated on the phone, kept next to their track (on its USB
/// drive or in the phone storage) so that they are ready the next time the
/// track is loaded, without separating it again:
/// <root>/MIXXX/STEMS/<hash>.mxflac, the folder of the stems made on a PC
/// (.mxstem) with the same names (first 24 hex digits of the SHA-1 of the
/// path relative to the root). When the drive cannot be written they go to
/// the app data (not the cache: Android does not clear it).
///
/// Format: FLAC with 4 channels, drums L R and vocals L R, int16 as in
/// StemCache (16384 = full scale: 6 dB of headroom). Bass + melody is not
/// stored: it is the track minus the other two, so with all the stems at
/// 100 % the deck plays exactly the track. Measured on a 5 minute htdemucs
/// separation: 10 MB per minute (the raw cache 30, three FLAC stems 15).
///
/// The link to the track is in the Vorbis comments: relative path, size and
/// modification time (the quick check) and a hash of the decoded audio at a
/// few places (the real check: a new tag does not change it, other audio
/// does, and then the stems are not used: the third one would be wrong).

constexpr int kStemFileChannels = 4;
constexpr int kStemFileFormat = 1;
constexpr float kStemFileScale = 16384.0f;
extern const QString kStemFileSuffix; // ".mxflac"
extern const QString kStemStoreDir;   // "MIXXX/STEMS"

struct StemFileInfo {
    QString relPath;
    qint64 fileSize = -1;
    qint64 fileMTime = -1; // seconds since the epoch
    qint64 frames = 0;
    int sampleRate = 0;
    QByteArray probe; // hex SHA-1, see computeProbe()
    int level = 0;    // StemCache::Level of the worst chunk
    int format = 0;
};

/// Where the stems of a track are (or would be) stored
struct StemFileLocation {
    QString root;    // empty for the app data folder
    QString relPath; // relative to root, or the absolute path of the track
    QString path;    // the .mxflac file
};

/// <hash of relPath>.mxflac
QString stemFileName(const QString& relPath);

/// The folder that holds MIXXX/ for a track: the nearest parent that already
/// has MIXXX/ or PIONEER/ (a drive prepared on a PC or by rekordbox), else
/// the root of its volume (/storage/XXXX-XXXX, /storage/emulated/0,
/// /media/...). Empty when there is none (e.g. the app's own files).
QString stemStoreRoot(const QString& trackLocation);

/// Folder of the stems kept in the app data, for the tracks whose drive
/// cannot be written
QString appStemStoreDir();

/// The places where the stems of a track may be, the preferred one first
/// (next to the track, then the app data)
QList<StemFileLocation> stemFileLocations(const QString& trackLocation);

/// Hash of the decoded audio of a track at 8 places (4096 frames each,
/// rounded to 16 bits): read(start, count, stereoOut) decodes count frames.
/// Empty when the track is too short or cannot be read.
QByteArray computeProbe(qint64 frames,
        const std::function<bool(qint64 start, qint64 count, float* stereo)>& read);

/// Writes the file atomically (temporary file + rename). fetch(start, count,
/// out) fills count frames × 4 int16. Stops (and leaves nothing) when
/// *pCancel becomes true or on an error.
bool writeStemFile(const QString& path,
        const StemFileInfo& info,
        const std::function<void(qint64 start, qint64 count, int16_t* out4)>& fetch,
        const std::atomic<bool>* pCancel);

/// Reads the comments and the stream info. False if it is not a stem file of
/// a known format.
bool readStemFileInfo(const QString& path, StemFileInfo* pInfo);

/// Decodes the whole file in order: sink(start, count, in4) gets count
/// frames × 4 int16; returning false stops. False on an error or a stop.
bool decodeStemFile(const QString& path,
        const std::function<bool(qint64 start, qint64 count, const int16_t* in4)>& sink);

/// Rewrites the quick check (size and modification time of the track) in
/// place, after a new tag changed them but not the audio
bool updateStemFileStamp(const QString& path, qint64 fileSize, qint64 fileMTime);

} // namespace stems
} // namespace mixxx
