#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <atomic>
#include <memory>

#include "preferences/configobject.h"
#include "track/track_decl.h"

class AnalysisDao;

/// Keeps the Mixxx analysis of the tracks of a removable device ON the device
/// ("the analysis must stay on the medium the audio file comes from"), so that
/// the device can be used on another phone without analyzing again; Mixxx's
/// own database is only a cache.
///
/// One file per track in <device root>/MIXXX/ANLZ/<hash of the relative
/// path>.mxa, next to (never inside) the PIONEER folder, so the device stays
/// readable by rekordbox and the CDJs (they ignore unknown folders and only
/// list audio files). A file per track instead of a database: on FAT32 an
/// interrupted write damages one track at most, and every write is atomic
/// (temporary file + rename).
///
/// Content: BPM/beatgrid, key, cues/loops/hotcues, waveform and waveform
/// summary, plus the size and modification time of the audio file: a sidecar
/// that does not match the file any more is ignored.
///
/// All functions must be called from the main thread (they use the main
/// database connection through AnalysisDao).
namespace mixxx::deviceanalysis {

/// Analyze all the tracks of a USB drive in the background when it is
/// opened (default on)
inline ConfigKey preanalysisConfigKey() {
    return ConfigKey(QStringLiteral("[Library]"), QStringLiteral("DevicePreanalysis"));
}

/// Store the analyses of a drive's tracks on the drive itself (default on)
inline ConfigKey storeOnDeviceConfigKey() {
    return ConfigKey(QStringLiteral("[Library]"), QStringLiteral("DeviceAnalysisStore"));
}

/// The root of the removable device holding the file: the directory that
/// contains PIONEER/ (or MIXXX/ANLZ, MIXXX/STEMS), else the root of the
/// removable volume (/storage/XXXX-XXXX, /media/<user>/<label>). Empty for
/// the internal storage of the phone and other files.
QString deviceRootForFile(const QString& location);

/// Imports the analysis stored on the device into the track and into
/// Mixxx's analysis cache. Returns true when a valid sidecar was applied.
/// Does nothing when the cache already has the waveform of this track.
bool importIfAvailable(const TrackPointer& pTrack, AnalysisDao& analysisDao);

/// "size|mtime" of the track's sidecar on the drive, empty if there is none.
/// Lets the caller skip the costly comparison (writeExport compresses the
/// waveforms) for sidecars it already verified or wrote.
QString sidecarStamp(const TrackPointer& pTrack);

/// Reads every sidecar of the drive once (worker thread) so the later imports
/// on the GUI thread find them in the OS file cache instead of the slow drive
/// pStop: set to give up (a deck plays, the drive is gone)
void prefetchSidecars(const QString& root, std::shared_ptr<std::atomic<bool>> pStop);

/// True when the track is on a device and has a waveform in Mixxx's analysis
/// cache, so it is worth comparing with (and storing on) the device. Cheap:
/// the comparison, which needs the compressed sidecar, is done by
/// writeExport() outside the GUI thread.
bool needsExport(const TrackPointer& pTrack, AnalysisDao& analysisDao);

enum class ExportResult {
    Written,
    Unchanged,
    NotOnDevice,
    NothingToExport,
    ReadOnly,
    // Less than kMinFreeBytes would be left on the drive: nothing more is stored
    NoRoom,
    Failed,
};

/// Free space kept on a drive that analyses are stored on (09/12/2026: the
/// store filled a 98% full stick down to 20 KiB; the user's own tools and the
/// updates of the stick need room, and a full FAT drive is the first to fail)
constexpr qint64 kMinFreeBytes = 48LL * 1024 * 1024;

/// State of an analysis file of a drive, for the cleanup of the files left
/// by tracks that are gone or changed. Any thread (reads only its header).
enum class SidecarState {
    Valid,        // describes its track (or a format of a newer version)
    TrackMissing, // the track is not on the drive any more
    TrackChanged, // the track is there but its size or time changed: ignored
    Damaged,      // not readable
};
SidecarState sidecarState(const QString& root, const QString& sidecarFile);

/// Writes (atomically) the analysis of the track to its device.
ExportResult exportAnalysis(const TrackPointer& pTrack, AnalysisDao& analysisDao);

/// The two halves of exportAnalysis(), so that the slow part (comparing with
/// the file on the drive and writing it) can run outside the GUI thread.
/// A waveform of the sidecar, still uncompressed (compressing it is the slow
/// part: it happens in writeExport())
struct SidecarBlob {
    QString name;
    QString version;
    QString description;
    // The analysis file of Mixxx's cache: writeExport() reads and
    // decompresses it, off the GUI thread
    QString path;
    int checksum = 0;
};
struct ExportJob {
    ExportResult result = ExportResult::NothingToExport; // final unless hasData is set
    QString root;
    QString relPath;
    QString path;
    bool hasData = false;
    QJsonObject header;
    QList<SidecarBlob> blobs;
};
/// GUI thread (library database): gathers what goes into the sidecar
ExportJob prepareExport(const TrackPointer& pTrack, AnalysisDao& analysisDao);
/// Any thread: compares with the file on the drive and writes it
ExportResult writeExport(const ExportJob& job);

} // namespace mixxx::deviceanalysis
