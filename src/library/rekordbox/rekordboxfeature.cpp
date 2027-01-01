#include "library/rekordbox/rekordboxfeature.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <QtConcurrentRun>

#include "util/threadpriority.h"

#include "library/library.h"
#include "control/controlobject.h"
#include "mixer/playerinfo.h"
#include "mixer/playermanager.h"

#include <mp3guessenc.h>
#include <rekordbox_anlz.h>
#include <rekordbox_pdb.h>

#include <QMap>
#include <QCryptographicHash>
#include <QScopeGuard>
#include <QMessageBox>
#include <QSet>
#include <QSettings>
#include <QStorageInfo>
#include <QString>
#include <QTextCodec>
#include <QtDebug>

#include "engine/engine.h"
#include "library/dao/trackschema.h"
#include "library/library.h"
#include "library/queryutil.h"
#include "library/rekordbox/deviceanalysisstore.h"
#include "library/rekordbox/rekordboxconstants.h"
#include "library/dao/analysisdao.h"
#include "library/trackavailability.h"
#include "library/trackcollection.h"
#include "library/trackcollectionmanager.h"
#include "util/androidstorage.h"
#include "library/treeitem.h"
#include "sources/soundsourceproxy.h"
#include "moc_rekordboxfeature.cpp"
#include "track/beats.h"
#include "track/cue.h"
#include "track/keyfactory.h"
#include "track/keyutils.h"
#include "track/track.h"
#include "track/trackmetadata.h"
#include "util/fileaccess.h"
#include "util/color/color.h"
#include "util/defs.h"
#include "util/db/dbconnectionpooled.h"
#include "util/db/dbconnectionpooler.h"
#include "util/sandbox.h"
#include "waveform/waveform.h"
#include "widget/wlibrary.h"
#include "widget/wlibrarytextbrowser.h"

#define IS_RECORDBOX_DEVICE "::isRecordboxDevice::"
#define IS_NOT_RECORDBOX_DEVICE "::isNotRecordboxDevice::"

namespace {

const QString kRekordboxLibraryTable = QStringLiteral("rekordbox_library");
const QString kRekordboxPlaylistsTable = QStringLiteral("rekordbox_playlists");
const QString kRekordboxPlaylistTracksTable = QStringLiteral("rekordbox_playlist_tracks");

const QString kPdbPath = QStringLiteral("PIONEER/rekordbox/export.pdb");
const QString kPLaylistPathDelimiter = QStringLiteral("-->");

enum class IDForColor : uint8_t {
    Pink = 1,
    Red,
    Orange,
    Yellow,
    Green,
    Aqua,
    Blue,
    Purple
};

constexpr mixxx::RgbColor kColorForIDPink(0xF870F8);
constexpr mixxx::RgbColor kColorForIDRed(0xF870900);
constexpr mixxx::RgbColor kColorForIDOrange(0xF8A030);
constexpr mixxx::RgbColor kColorForIDYellow(0xF8E331);
constexpr mixxx::RgbColor kColorForIDGreen(0x1EE000);
constexpr mixxx::RgbColor kColorForIDAqua(0x16C0F8);
constexpr mixxx::RgbColor kColorForIDBlue(0x0150F8);
constexpr mixxx::RgbColor kColorForIDPurple(0x9808F8);
constexpr mixxx::RgbColor kColorForIDNoColor(0x0);
// kColorForIDRed above has 7 digits (RgbColor masks it to 0x870900, a very
// dark red): for cue markers on the dark waveform use this one
constexpr mixxx::RgbColor kCueColorRed(0xF03C3C);
// Without a color of their own rekordbox shows hot cues green, hot loops
// amber and memory cues red
constexpr mixxx::RgbColor kDefaultHotCueColor(0x1EE000);
constexpr mixxx::RgbColor kDefaultHotLoopColor(0xF8A030);
constexpr mixxx::RgbColor kDefaultMemoryCueColor(0xF03C3C);

struct memory_cue_loop_t {
    mixxx::audio::FramePos startPosition;
    mixxx::audio::FramePos endPosition;
    QString comment;
    mixxx::RgbColor::optional_t color;
};

// An index of a working table. These tables are dropped at every start, by older
// versions too, and their indexes go with them. Without it the list is only slower.
void createTableIndex(QSqlDatabase& database, const QString& tableName, const QString& columns) {
    QString name = tableName + QChar('_') + columns;
    name.remove(QChar(' ')).replace(QChar(','), QChar('_'));
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS idx_%1 ON %2 (%3)")
                            .arg(name, tableName, columns))) {
        LOG_FAILED_QUERY(query);
    }
}

bool createLibraryTable(QSqlDatabase& database, const QString& tableName) {
    qDebug() << "Creating Rekordbox library table: " << tableName;

    QSqlQuery query(database);
    query.prepare(
            "CREATE TABLE IF NOT EXISTS " + tableName +
            " ("
            "    id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "    rb_id INTEGER,"
            "    artist TEXT,"
            "    title TEXT,"
            "    album TEXT,"
            "    year INTEGER,"
            "    genre TEXT,"
            "    tracknumber TEXT,"
            "    location TEXT UNIQUE,"
            "    comment TEXT,"
            "    duration INTEGER,"
            "    bitrate TEXT,"
            "    bpm FLOAT,"
            "    key TEXT,"
            "    rating INTEGER,"
            "    analyze_path TEXT,"
            "    device TEXT,"
            "    color INTEGER"
            ");");

    if (!query.exec()) {
        LOG_FAILED_QUERY(query);
        return false;
    }
    // Each entry of each playlist looks its track up
    createTableIndex(database, tableName, QStringLiteral("rb_id, device"));

    return true;
}

bool createPlaylistsTable(QSqlDatabase& database, const QString& tableName) {
    qDebug() << "Creating Rekordbox playlists table: " << tableName;

    QSqlQuery query(database);
    query.prepare(
            "CREATE TABLE IF NOT EXISTS " + tableName +
            " ("
            "    id INTEGER PRIMARY KEY,"
            "    name TEXT UNIQUE"
            ");");

    if (!query.exec()) {
        LOG_FAILED_QUERY(query);
        return false;
    }

    return true;
}

bool createPlaylistTracksTable(QSqlDatabase& database, const QString& tableName) {
    qDebug() << "Creating Rekordbox playlist tracks table: " << tableName;

    QSqlQuery query(database);
    query.prepare(
            "CREATE TABLE IF NOT EXISTS " + tableName +
            " ("
            "    id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "    playlist_id INTEGER REFERENCES rekordbox_playlists(id),"
            "    track_id INTEGER REFERENCES rekordbox_library(id),"
            "    position INTEGER"
            ");");

    if (!query.exec()) {
        LOG_FAILED_QUERY(query);
        return false;
    }
    createTableIndex(database, tableName, QStringLiteral("playlist_id"));
    // clearDeviceTables() looks up each track of a drive that went away
    createTableIndex(database, tableName, QStringLiteral("track_id"));

    return true;
}

bool dropTable(QSqlDatabase& database, const QString& tableName) {
    qDebug() << "Dropping Rekordbox table: " << tableName;

    QSqlQuery query(database);
    query.prepare("DROP TABLE IF EXISTS " + tableName);

    if (!query.exec()) {
        LOG_FAILED_QUERY(query);
        return false;
    }

    return true;
}

// This function is executed in a separate thread other than the main thread
// The returned list owns the pointers, but we can't use a unique_ptr because
// the result is passed by a const reference inside QFuture and than copied
// to the main thread requiring a copy-able object.
QList<TreeItem*> findRekordboxDevices() {
    QThread* thisThread = QThread::currentThread();
    thisThread->setPriority(QThread::LowPriority);

    QList<TreeItem*> foundDevices;

#if defined(__WINDOWS__)
    // Repopulate drive list
    QFileInfoList drives = QDir::drives();
    // show drive letters
    foreach (QFileInfo drive, drives) {
        // Using drive.filePath() instead of drive.canonicalPath() as it
        // freezes interface too much if there is a network share mounted
        // (drive letter assigned) but unavailable
        //
        // drive.canonicalPath() make a system call to the underlying filesystem
        // introducing delay if it is unreadable.
        // drive.filePath() doesn't make any access to the filesystem and consequently
        // shorten the delay

        QFileInfo rbDBFileInfo(drive.filePath() + kPdbPath);

        if (rbDBFileInfo.exists() && rbDBFileInfo.isFile()) {
            QString displayPath = drive.filePath();
            if (displayPath.endsWith("/")) {
                displayPath.chop(1);
            }
            QList<QString> data;
            data << drive.filePath();
            data << IS_RECORDBOX_DEVICE;
            auto* pFoundDevice = new TreeItem(
                    std::move(displayPath),
                    QVariant(data));
            foundDevices << pFoundDevice;
        }
    }
#elif defined(__LINUX__)
    // To get devices on Linux, we look for directories under /media and
    // /run/media/$USER.
    QFileInfoList devices;

    // Add folders under /media to devices.
    devices += QDir(QStringLiteral("/media")).entryInfoList(QDir::AllDirs | QDir::NoDotAndDotDot);

    // Add folders under /media/$USER to devices.
    QDir mediaUserDir(QStringLiteral("/media/") + QString::fromLocal8Bit(qgetenv("USER")));
    devices += mediaUserDir.entryInfoList(
            QDir::AllDirs | QDir::NoDotAndDotDot);

    // Add folders under /run/media/$USER to devices.
    QDir runMediaUserDir(QStringLiteral("/run/media/") + QString::fromLocal8Bit(qgetenv("USER")));
    devices += runMediaUserDir.entryInfoList(
            QDir::AllDirs | QDir::NoDotAndDotDot);

    foreach (QFileInfo device, devices) {
        QFileInfo rbDBFileInfo(device.filePath() + QStringLiteral("/") + kPdbPath);

        if (rbDBFileInfo.exists() && rbDBFileInfo.isFile()) {
            auto* pFoundDevice = new TreeItem(
                    device.fileName(),
                    QVariant(QList<QString>{device.filePath(), IS_RECORDBOX_DEVICE}));
            foundDevices << pFoundDevice;
        }
    }
#elif defined(__ANDROID__)
    // Android mounts removable volumes (USB OTG drives, SD cards) under
    // /storage/<UUID>. "emulated" and "self" are the internal storage.
    // /storage may not be listable by the app, so also ask for the mounted
    // volumes.
    QStringList devicePaths;
    const QFileInfoList storageDirs = QDir(QStringLiteral("/storage"))
                                              .entryInfoList(QDir::AllDirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& storageDir : storageDirs) {
        devicePaths.append(storageDir.absoluteFilePath());
    }
    const QList<QStorageInfo> volumes = QStorageInfo::mountedVolumes();
    for (const QStorageInfo& volume : volumes) {
        devicePaths.append(volume.rootPath());
    }
    devicePaths.removeDuplicates();

    // The places that may hold a rekordbox export. A removable volume or an
    // imported drive without one is listed as a plain drive (its audio files
    // are read by scanPlainDevice()); the folders of the internal storage only
    // count with an export.
    struct Candidate {
        QString label;
        QString path;
        QString plainLabel; // empty: only with a rekordbox export
    };
    QList<Candidate> candidates;
    for (const QString& devicePath : std::as_const(devicePaths)) {
        const QStringList parts = devicePath.split(QChar('/'), Qt::SkipEmptyParts);
        // Only /storage/<name>
        if (parts.size() != 2 || parts[0] != QStringLiteral("storage") ||
                parts[1] == QStringLiteral("emulated") ||
                parts[1] == QStringLiteral("self")) {
            continue;
        }
        candidates.append({parts[1], devicePath, QStringLiteral("USB ") + parts[1]});
    }
    // A Rekordbox drive can also be copied to the shared internal storage,
    // either to its root or to a folder in it. Android does not mount every
    // USB drive, e.g. the ones without a partition table.
    const QString internalStorage = QStringLiteral("/storage/emulated/0");
    candidates.append({QStringLiteral("Internal Storage"), internalStorage, QString()});
    const QFileInfoList internalDirs = QDir(internalStorage)
                                               .entryInfoList(QDir::AllDirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& internalDir : internalDirs) {
        candidates.append({internalDir.fileName(), internalDir.absoluteFilePath(), QString()});
    }
    // Drives imported without root by org.mixxx.UsbImporter, one folder per
    // volume label: with the rekordbox export, or only the audio files
    const QFileInfoList importedDirs =
            QDir(mixxx::androidstorage::rekordboxImportRoot())
                    .entryInfoList(QDir::AllDirs | QDir::NoDotAndDotDot);
    for (const QFileInfo& importedDir : importedDirs) {
        const QString label = importedDir.fileName() + QStringLiteral(" (USB)");
        candidates.append({label, importedDir.absoluteFilePath(), label});
    }

    int plainDevices = 0;
    for (const auto& candidate : std::as_const(candidates)) {
        QFileInfo rbDBFileInfo(candidate.path + QStringLiteral("/") + kPdbPath);
        if (rbDBFileInfo.exists() && rbDBFileInfo.isFile()) {
            qDebug() << "RekordboxFeature: found Rekordbox export in" << candidate.path;
            auto* pFoundDevice = new TreeItem(
                    candidate.label,
                    QVariant(QList<QString>{candidate.path, IS_RECORDBOX_DEVICE}));
            foundDevices << pFoundDevice;
        } else if (!candidate.plainLabel.isEmpty() &&
                QFileInfo(candidate.path).isDir() &&
                QDir(candidate.path).isReadable()) {
            // Loaded like a rekordbox drive: parseDeviceDB() sees that there
            // is no export and lists the audio files instead
            qDebug() << "RekordboxFeature: plain drive (no rekordbox export)" << candidate.path;
            auto* pFoundDevice = new TreeItem(
                    candidate.plainLabel,
                    QVariant(QList<QString>{candidate.path, IS_RECORDBOX_DEVICE}));
            foundDevices << pFoundDevice;
            plainDevices++;
        }
    }
    qDebug() << "RekordboxFeature: checked" << candidates.size()
             << "Android locations," << foundDevices.size() - plainDevices
             << "Rekordbox export(s) and" << plainDevices << "plain drive(s) found";
#else // __APPLE__
    QFileInfoList devices = QDir(QStringLiteral("/Volumes")).entryInfoList(QDir::AllDirs | QDir::NoDotAndDotDot);

    foreach (QFileInfo device, devices) {
        QFileInfo rbDBFileInfo(device.filePath() + QStringLiteral("/") + kPdbPath);

        if (rbDBFileInfo.exists() && rbDBFileInfo.isFile()) {
            QList<QString> data;
            data << device.filePath();
            data << IS_RECORDBOX_DEVICE;
            auto* pFoundDevice = new TreeItem(
                    device.fileName(),
                    QVariant(data));
            foundDevices << pFoundDevice;
        }
    }
#endif

    return foundDevices;
}

template<typename Base, typename T>
inline bool instanceof (const T* ptr) {
    return dynamic_cast<const Base*>(ptr) != nullptr;
}

QString fromUtf16LeString(const std::string& toConvert) {
    // Kaitai uses std::string as single container for all string encodings.
    return QTextCodec::codecForName("UTF-16LE")
            ->toUnicode(toConvert.data(), static_cast<int>(toConvert.length()));
}

QString fromUtf16BeString(const std::string& toConvert) {
    // Kaitai uses std::string as single container for all string encodings.
    int length = static_cast<int>(toConvert.length()) - 2; // strip off trailing nullbyte
    // An entry without a comment has an empty string here (length -2): a
    // negative length must never reach the codec
    if (length <= 0) {
        return QString();
    }
    return QTextCodec::codecForName("UTF-16BE")->toUnicode(toConvert.data(), length);
}

// Functions getText and parseDeviceDB are roughly based on the following Java file:
// https://github.com/Deep-Symmetry/crate-digger/commit/f09fa9fc097a2a428c43245ddd542ac1370c1adc
// getText is needed because the strings in the PDB file "have a variety of obscure representations".

QString getText(rekordbox_pdb_t::device_sql_string_t* deviceString) {
    QString text;

    if (instanceof <rekordbox_pdb_t::device_sql_short_ascii_t>(deviceString->body())) {
        rekordbox_pdb_t::device_sql_short_ascii_t* shortAsciiString =
                static_cast<rekordbox_pdb_t::device_sql_short_ascii_t*>(deviceString->body());
        text = QString::fromStdString(shortAsciiString->text());
    } else if (instanceof <rekordbox_pdb_t::device_sql_long_ascii_t>(deviceString->body())) {
        rekordbox_pdb_t::device_sql_long_ascii_t* longAsciiString =
                static_cast<rekordbox_pdb_t::device_sql_long_ascii_t*>(deviceString->body());
        text = QString::fromStdString(longAsciiString->text());
    } else if (instanceof <rekordbox_pdb_t::device_sql_long_utf16le_t>(deviceString->body())) {
        rekordbox_pdb_t::device_sql_long_utf16le_t* longUtf16leString =
                static_cast<rekordbox_pdb_t::device_sql_long_utf16le_t*>(deviceString->body());
        text = fromUtf16LeString(longUtf16leString->text());
    }

    // Some strings read from Rekordbox *.PDB files contain random null characters
    // which if not removed cause Mixxx to crash when attempting to read file paths
    return text.remove(QChar('\x0'));
}

// Removes every playlist of a drive (its "all tracks" playlist, named like the
// drive path, and the ones below it, named "<path>-->..."), with their tracks.
// The names are UNIQUE: a playlist left over from an earlier load of the same
// drive made the next INSERT fail and the whole tree stopped there, so most
// playlists of the drive were missing. clearDeviceTables() only reaches the
// playlists that have tracks (an empty one such as "CUE Analysis Playlist" stays).
void removeDevicePlaylists(QSqlDatabase& database, const QString& devicePath) {
    if (devicePath.isEmpty()) {
        return;
    }
    // Names starting with "<path>-->" are the range [prefix, upper): '?' follows '>'
    const QString prefix = devicePath + kPLaylistPathDelimiter;
    QString upper = prefix;
    upper.back() = QChar(upper.back().unicode() + 1);
    const QString where = " WHERE name=:path OR (name>=:prefix AND name<:upper)";

    QSqlQuery deleteTracks(database);
    deleteTracks.prepare("DELETE FROM " + kRekordboxPlaylistTracksTable +
            " WHERE playlist_id IN (SELECT id FROM " + kRekordboxPlaylistsTable + where + ")");
    deleteTracks.bindValue(":path", devicePath);
    deleteTracks.bindValue(":prefix", prefix);
    deleteTracks.bindValue(":upper", upper);
    if (!deleteTracks.exec()) {
        LOG_FAILED_QUERY(deleteTracks) << "devicePath:" << devicePath;
    }

    QSqlQuery deletePlaylists(database);
    deletePlaylists.prepare("DELETE FROM " + kRekordboxPlaylistsTable + where);
    deletePlaylists.bindValue(":path", devicePath);
    deletePlaylists.bindValue(":prefix", prefix);
    deletePlaylists.bindValue(":upper", upper);
    if (!deletePlaylists.exec()) {
        LOG_FAILED_QUERY(deletePlaylists) << "devicePath:" << devicePath;
    }
}

int createDevicePlaylist(QSqlDatabase& database, const QString& devicePath) {
    int playlistID = kInvalidPlaylistId;

    QSqlQuery queryInsertIntoDevicePlaylist(database);
    queryInsertIntoDevicePlaylist.prepare(
            "INSERT INTO " + kRekordboxPlaylistsTable +
            " (name) "
            "VALUES (:name)");

    queryInsertIntoDevicePlaylist.bindValue(":name", devicePath);

    if (!queryInsertIntoDevicePlaylist.exec()) {
        LOG_FAILED_QUERY(queryInsertIntoDevicePlaylist)
                << "devicePath: " << devicePath;
        return playlistID;
    }

    QSqlQuery idQuery(database);
    idQuery.prepare("select id from " + kRekordboxPlaylistsTable + " where name=:path");
    idQuery.bindValue(":path", devicePath);

    if (!idQuery.exec()) {
        LOG_FAILED_QUERY(idQuery)
                << "devicePath: " << devicePath;
        return playlistID;
    }

    while (idQuery.next()) {
        playlistID = idQuery.value(idQuery.record().indexOf("id")).toInt();
    }

    return playlistID;
}

mixxx::RgbColor colorFromID(int colorID) {
    switch (static_cast<IDForColor>(colorID)) {
    case IDForColor::Pink:
        return kColorForIDPink;
    case IDForColor::Red:
        return kColorForIDRed;
    case IDForColor::Orange:
        return kColorForIDOrange;
    case IDForColor::Yellow:
        return kColorForIDYellow;
    case IDForColor::Green:
        return kColorForIDGreen;
    case IDForColor::Aqua:
        return kColorForIDAqua;
    case IDForColor::Blue:
        return kColorForIDBlue;
    case IDForColor::Purple:
        return kColorForIDPurple;
    }
    return kColorForIDNoColor;
}

/// The color of a memory cue or loop (PCO2 color_id): none for 0 (and for ids
/// we do not know), so that a cue without a color is not drawn in black on
/// the dark waveform
mixxx::RgbColor::optional_t cueColorFromID(int colorID) {
    if (colorID < static_cast<int>(IDForColor::Pink) ||
            colorID > static_cast<int>(IDForColor::Purple)) {
        return mixxx::RgbColor::nullopt();
    }
    if (static_cast<IDForColor>(colorID) == IDForColor::Red) {
        return kCueColorRed;
    }
    return colorFromID(colorID);
}

/// The color of a hot cue (PCO2 color_red/green/blue). All zero, or fields
/// missing in a short entry, mean that no color was assigned.
mixxx::RgbColor::optional_t hotCueColorFromRgb(
        bool hasRgb, uint8_t red, uint8_t green, uint8_t blue) {
    if (!hasRgb || (red == 0 && green == 0 && blue == 0)) {
        return mixxx::RgbColor::nullopt();
    }
    return mixxx::RgbColor(qRgb(red, green, blue));
}

// Returns false when the track is not imported (its file is not on the drive)
bool insertTrack(
        QSqlDatabase& database,
        rekordbox_pdb_t::track_row_t* track,
        QSqlQuery& query,
        QSqlQuery& queryInsertIntoDevicePlaylistTracks,
        QMap<uint32_t, QString>& artistsMap,
        QMap<uint32_t, QString>& albumsMap,
        QMap<uint32_t, QString>& genresMap,
        QMap<uint32_t, QString>& keysMap,
        const QString& devicePath,
        const QString& device,
        const QSet<QString>& filesOnDrive,
        int audioFilesCount) {
    int rbID = static_cast<int>(track->id());
    QString title = getText(track->title());
    QString artist = artistsMap[track->artist_id()];
    QString album = albumsMap[track->album_id()];
    QString year = QString::number(track->year());
    QString genre = genresMap[track->genre_id()];
    QString location = devicePath + getText(track->file_path());
    // A file that is not on the drive (the export lists more than was copied, or
    // an imported copy was deleted) is not listed: it could not be loaded
    // (the listing of Contents/ already found most files: no stat for those)
    if (!filesOnDrive.contains(location) && !QFileInfo::exists(location)) {
        return false;
    }
    float bpm = static_cast<float>(track->tempo() / 100.0);
    int bitrate = static_cast<int>(track->bitrate());
    QString key = keysMap[track->key_id()];
    {
        // Show the key in the notation chosen in the preferences (e.g.
        // "4A (Fm)") like the rest of the library, instead of rekordbox's "Fm".
        const auto chromaticKey = KeyUtils::guessKeyFromText(key);
        const QString formatted = KeyUtils::keyToString(chromaticKey);
        if (!formatted.isEmpty()) {
            key = formatted;
        }
    }
    int playtime = static_cast<int>(track->duration());
    int rating = static_cast<int>(track->rating());
    QString comment = getText(track->comment());
    QString tracknumber = QString::number(track->track_number());
    QString anlzPath = devicePath + getText(track->analyze_path());

    query.bindValue(":rb_id", rbID);
    query.bindValue(":artist", artist);
    query.bindValue(":title", title);
    query.bindValue(":album", album);
    query.bindValue(":genre", genre);
    query.bindValue(":year", year);
    query.bindValue(":duration", playtime);
    query.bindValue(":location", location);
    query.bindValue(":rating", rating);
    query.bindValue(":comment", comment);
    query.bindValue(":tracknumber", tracknumber);
    query.bindValue(":key", key);
    query.bindValue(":bpm", bpm);
    query.bindValue(":bitrate", bitrate);
    query.bindValue(":analyze_path", anlzPath);
    query.bindValue(":device", device);
    query.bindValue(":color",
            mixxx::RgbColor::toQVariant(
                    colorFromID(static_cast<int>(track->color_id()))));

    int trackID = -1;
    if (query.exec()) {
        trackID = query.lastInsertId().toInt();
    } else {
        LOG_FAILED_QUERY(query);
        QSqlQuery finderQuery(database);
        finderQuery.prepare("select id from " + kRekordboxLibraryTable +
                " where rb_id=:rb_id and device=:device");
        finderQuery.bindValue(":rb_id", rbID);
        finderQuery.bindValue(":device", device);
        if (!finderQuery.exec()) {
            LOG_FAILED_QUERY(finderQuery)
                    << "rbID:" << rbID;
        }
        if (finderQuery.next()) {
            trackID = finderQuery.value(0).toInt();
        } else {
            // The insert failed (e.g. the same file listed twice): use the row of
            // that file so the track is not lost
            QSqlQuery byLocation(database);
            byLocation.prepare("select id from " + kRekordboxLibraryTable +
                    " where location=:location");
            byLocation.bindValue(":location", location);
            if (byLocation.exec() && byLocation.next()) {
                trackID = byLocation.value(0).toInt();
            }
        }
    }
    if (trackID < 0) {
        qWarning() << "Rekordbox: track" << rbID << location << "not imported";
        return false;
    }

    // Insert into device all tracks playlist
    queryInsertIntoDevicePlaylistTracks.bindValue(":track_id", trackID);
    queryInsertIntoDevicePlaylistTracks.bindValue(":position", audioFilesCount);

    if (!queryInsertIntoDevicePlaylistTracks.exec()) {
        LOG_FAILED_QUERY(queryInsertIntoDevicePlaylistTracks)
                << "trackID:" << trackID
                << "position:" << audioFilesCount;
    }
    return true;
}

void buildPlaylistTree(
        QSqlDatabase& database,
        TreeItem* parent,
        uint32_t parentID,
        QMap<uint32_t, QString>& playlistNameMap,
        QMap<uint32_t, bool>& playlistIsFolderMap,
        QMap<uint32_t, QMap<uint32_t, uint32_t>>& playlistTreeMap,
        QMap<uint32_t, QMap<uint32_t, uint32_t>>& playlistTrackMap,
        const QString& playlistPath,
        const QString& device);

// Folders of a plain drive that never hold the user's music: the system's
// (Windows, macOS, Android), rekordbox's and the analyses stored by Mixxx.
// Hidden ones (".Trashes", ".Spotlight-V100", ...) are not listed at all.
bool isSkippedPlainFolder(const QString& name) {
    static const QStringList kSkipped = {
            QStringLiteral("System Volume Information"),
            QStringLiteral("$RECYCLE.BIN"),
            QStringLiteral("RECYCLER"),
            QStringLiteral("FOUND.000"),
            QStringLiteral("LOST.DIR"),
            QStringLiteral("Android"),
            QStringLiteral("PIONEER"),
            QStringLiteral("MIXXX"),
    };
    return kSkipped.contains(name, Qt::CaseInsensitive);
}

struct PlainTrack {
    QString location;
    QString folder; // relative to the drive, "" for its root, "A/B" below
};

/// What the list shows of a file without rekordbox data
struct PlainRow {
    QString artist, title, album, year, genre, comment, trackNumber, key;
    double bpm = 0;
    int bitrate = 0;
    int duration = 0;
    int rating = 0;
    QVariant color;
};

// Lists the audio files below devicePath/startFolder ("" = the whole drive), in
// all its folders, the skipped ones above excepted. False: the drive is gone.
bool listAudioFiles(const QString& devicePath,
        const QString& startFolder,
        QList<PlainTrack>* pTracks,
        int* pDirsRead) {
    // Big drives: stop somewhere, the list must come
    constexpr int kMaxTracks = 30000;
    constexpr int kMaxDepth = 16;
    QList<std::pair<QString, int>> pending{{startFolder, 0}};
    int dirsRead = 0;
    while (!pending.isEmpty() && pTracks->size() < kMaxTracks) {
        const auto [folder, depth] = pending.takeLast();
        // Unplugged while reading: give up
        if ((++dirsRead % 50) == 0 && !QFileInfo::exists(devicePath)) {
            qWarning() << "Drive" << devicePath << "gone while reading it";
            return false;
        }
        const QDir dir(folder.isEmpty() ? devicePath : devicePath + QChar('/') + folder);
        const QFileInfoList entries = dir.entryInfoList(
                QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                QDir::Name | QDir::IgnoreCase | QDir::DirsLast);
        QStringList subfolders;
        for (const QFileInfo& entry : entries) {
            const QString name = entry.fileName();
            if (name.startsWith(QChar('.'))) {
                continue;
            }
            if (entry.isDir()) {
                if (depth < kMaxDepth && !isSkippedPlainFolder(name)) {
                    subfolders << (folder.isEmpty() ? name : folder + QChar('/') + name);
                }
            } else if (SoundSourceProxy::isFileNameSupported(name)) {
                pTracks->append({entry.absoluteFilePath(), folder});
            }
        }
        // Depth first, in name order
        for (auto it = subfolders.crbegin(); it != subfolders.crend(); ++it) {
            pending.append({*it, depth + 1});
        }
    }
    if (pDirsRead) {
        *pDirsRead = dirsRead;
    }
    // Unplugged in the last folders: the list is not complete
    return QFileInfo::exists(devicePath);
}

// The data of each file, from the Mixxx library when the track is already
// there, else from its tags. False: the drive is gone.
bool readPlainRows(QSqlDatabase& database,
        const QString& devicePath,
        const QList<PlainTrack>& tracks,
        QList<PlainRow>* pRows,
        int* pTagsRead) {
    QSqlQuery fromLibrary(database);
    fromLibrary.prepare(QStringLiteral(
            "SELECT library.artist, library.title, library.album, library.year,"
            " library.genre, library.comment, library.tracknumber, library.bpm,"
            " library.bitrate, library.duration, library.rating, library.key_id,"
            " library.color FROM library JOIN track_locations"
            " ON library.location=track_locations.id"
            " WHERE track_locations.location=:location AND library.mixxx_deleted=0"));
    pRows->reserve(tracks.size());
    for (const PlainTrack& track : std::as_const(tracks)) {
        if ((pRows->size() % 100) == 99 && !QFileInfo::exists(devicePath)) {
            qWarning() << "Drive" << devicePath << "gone while reading it";
            return false;
        }
        PlainRow row;
        fromLibrary.bindValue(":location", track.location);
        if (fromLibrary.exec() && fromLibrary.next()) {
            row.artist = fromLibrary.value(0).toString();
            row.title = fromLibrary.value(1).toString();
            row.album = fromLibrary.value(2).toString();
            row.year = fromLibrary.value(3).toString();
            row.genre = fromLibrary.value(4).toString();
            row.comment = fromLibrary.value(5).toString();
            row.trackNumber = fromLibrary.value(6).toString();
            row.bpm = fromLibrary.value(7).toDouble();
            row.bitrate = fromLibrary.value(8).toInt();
            row.duration = static_cast<int>(fromLibrary.value(9).toDouble());
            row.rating = fromLibrary.value(10).toInt();
            const int keyId = fromLibrary.value(11).toInt();
            if (keyId > 0) {
                row.key = KeyUtils::keyToString(KeyUtils::keyFromNumericValue(keyId));
            }
            row.color = fromLibrary.value(12);
        } else {
            mixxx::TrackMetadata metadata;
            SoundSourceProxy::importTrackMetadataAndCoverImageFromFile(
                    mixxx::FileAccess(mixxx::FileInfo(track.location)),
                    &metadata,
                    nullptr,
                    false);
            (*pTagsRead)++;
            const mixxx::TrackInfo& info = metadata.getTrackInfo();
            row.artist = info.getArtist();
            row.title = info.getTitle();
            row.album = metadata.getAlbumInfo().getTitle();
            row.year = info.getYear();
            row.genre = info.getGenre();
            row.comment = info.getComment();
            row.trackNumber = info.getTrackNumber();
            if (info.getBpm().isValid()) {
                row.bpm = info.getBpm().value();
            }
            row.key = KeyUtils::keyToString(KeyUtils::guessKeyFromText(info.getKeyText()));
            if (metadata.getStreamInfo().getBitrate().isValid()) {
                row.bitrate = static_cast<int>(metadata.getStreamInfo().getBitrate().value());
            }
            row.duration = static_cast<int>(metadata.getDurationSecondsRounded());
        }
        if (row.artist.isEmpty() && row.title.isEmpty()) {
            // Like the file browser: "Artist - Title.mp3"
            mixxx::TrackInfo fromName;
            const QFileInfo fileInfo(track.location);
            if (fromName.parseArtistTitleFromFileName(fileInfo.fileName(), true)) {
                row.artist = fromName.getArtist();
                row.title = fromName.getTitle();
            }
            if (row.title.isEmpty()) {
                row.title = fileInfo.completeBaseName();
            }
        }
        pRows->append(std::move(row));
    }
    fromLibrary.finish();

    return true;
}

void preparePlainTrackQueries(QSqlQuery& insertTrack, QSqlQuery& findByLocation) {
    insertTrack.prepare("INSERT INTO " + kRekordboxLibraryTable +
            " (rb_id, artist, title, album, year, genre, comment, tracknumber, bpm,"
            " bitrate, duration, location, rating, key, analyze_path, device, color)"
            " VALUES (:rb_id, :artist, :title, :album, :year, :genre, :comment,"
            " :tracknumber, :bpm, :bitrate, :duration, :location, :rating, :key,"
            " '', :device, :color)");
    findByLocation.prepare("SELECT id FROM " + kRekordboxLibraryTable +
            " WHERE location=:location");
}

// A file without rekordbox data (empty analyze_path: loaded like an ordinary
// track, see getTrack()). Returns its row id, -1 on failure.
int insertPlainTrack(QSqlQuery& insertTrack,
        QSqlQuery& findByLocation,
        const PlainRow& row,
        const QString& location,
        int rbId,
        const QString& device) {
    insertTrack.bindValue(":rb_id", rbId);
    insertTrack.bindValue(":artist", row.artist);
    insertTrack.bindValue(":title", row.title);
    insertTrack.bindValue(":album", row.album);
    insertTrack.bindValue(":year", row.year);
    insertTrack.bindValue(":genre", row.genre);
    insertTrack.bindValue(":comment", row.comment);
    insertTrack.bindValue(":tracknumber", row.trackNumber);
    insertTrack.bindValue(":bpm", row.bpm);
    insertTrack.bindValue(":bitrate", row.bitrate);
    insertTrack.bindValue(":duration", row.duration);
    insertTrack.bindValue(":location", location);
    insertTrack.bindValue(":rating", row.rating);
    insertTrack.bindValue(":key", row.key);
    insertTrack.bindValue(":device", device);
    insertTrack.bindValue(":color", row.color);
    if (insertTrack.exec()) {
        return insertTrack.lastInsertId().toInt();
    }
    // Already listed (an earlier load of the same drive): use that row
    findByLocation.bindValue(":location", location);
    if (findByLocation.exec() && findByLocation.next()) {
        return findByLocation.value(0).toInt();
    }
    qWarning() << "Drive: track" << location << "not listed";
    return -1;
}

// To compare a file of the drive with the paths of export.pdb: FAT and exFAT do
// not tell upper from lower case, and accents may be composed or not
QString pathKey(const QString& path) {
    return QDir::cleanPath(path)
            .normalized(QString::NormalizationForm_C)
            .toCaseFolded();
}

// USB cache: the fingerprint of a rekordbox drive. A drive that was prepared
// completely and whose fingerprint is the same the next time is not prepared
// again (see RekordboxFeature::startPreanalysis). Only cheap checks: a few
// stats and one listing of each folder, no file is read.

// Bump it to make every drive be prepared again (when what the preparation
// does changes)
constexpr int kDriveCacheVersion = 1;

// "size:modification time" of a file, "-" when it is not there
QString fileToken(const QString& path) {
    const QFileInfo info(path);
    if (!info.exists()) {
        return QStringLiteral("-");
    }
    return QStringLiteral("%1:%2").arg(info.size()).arg(info.lastModified().toSecsSinceEpoch());
}

// The volume: its mount point (on Android /storage/<serial number of the file
// system>), type, size and label
QString volumeToken(const QString& devicePath) {
    const QStorageInfo volume(devicePath);
    QString token = devicePath + QChar(',') + volume.rootPath() + QChar(',') +
            QString::fromLatin1(volume.fileSystemType()) + QChar(',') +
            QString::number(volume.bytesTotal()) + QChar(',') + volume.name();
    token.replace(QChar('|'), QChar('/'));
    return token;
}

// PIONEER/USBANLZ (the analysis files of the tracks, in folders): how many
// entries it has and the newest modification time of it and of them. A folder
// gets a new time when something is added to it or removed from it.
QString analysisFoldersToken(const QString& devicePath) {
    const QFileInfo root(devicePath + QStringLiteral("/PIONEER/USBANLZ"));
    if (!root.isDir()) {
        return QStringLiteral("-");
    }
    const QFileInfoList entries = QDir(root.filePath())
                                          .entryInfoList(QDir::AllEntries |
                                                          QDir::NoDotAndDotDot |
                                                          QDir::NoSymLinks,
                                                  QDir::NoSort);
    qint64 newest = root.lastModified().toSecsSinceEpoch();
    for (const QFileInfo& entry : entries) {
        newest = std::max(newest, entry.lastModified().toSecsSinceEpoch());
    }
    return QStringLiteral("%1:%2").arg(entries.size()).arg(newest);
}

// The audio files below Contents/: how many, their total size, the newest
// modification time (one stat each) and a hash of their names. Empty when the
// drive went away. A very big drive (a stat is ~1 ms on a USB stick) is only
// checked by names: the size and the time stay -1.
constexpr int kMaxStatted = 3000;
QString contentsToken(const QString& devicePath, const QList<PlainTrack>& tracks) {
    const bool withStat = tracks.size() <= kMaxStatted;
    QCryptographicHash names(QCryptographicHash::Sha1);
    const QDir root(devicePath);
    qint64 totalSize = withStat ? 0 : -1;
    qint64 newest = withStat ? 0 : -1;
    int checked = 0;
    for (const PlainTrack& track : tracks) {
        if ((++checked % 100) == 0 && !QFileInfo::exists(devicePath)) {
            return QString();
        }
        names.addData(root.relativeFilePath(track.location).toUtf8());
        names.addData(QByteArrayView("\n", 1));
        if (withStat) {
            const QFileInfo info(track.location);
            totalSize += info.size();
            newest = std::max(newest, info.lastModified().toSecsSinceEpoch());
        }
    }
    // Unplugged during the last files: their sizes are not true
    if (!QFileInfo::exists(devicePath)) {
        return QString();
    }
    return QStringLiteral("%1:%2:%3:%4")
            .arg(tracks.size())
            .arg(totalSize)
            .arg(newest)
            .arg(QString::fromLatin1(names.result().toHex().left(16)));
}

// The part of the fingerprint that does not need the list of the audio files.
// Read BEFORE the export is read: a drive changed in between then shows as
// changed the next time (the safe side).
QString driveFingerprintHead(const QString& devicePath) {
    const QString rekordbox = devicePath + QStringLiteral("/PIONEER/rekordbox/");
    const QStringList tokens = {
            QStringLiteral("v%1").arg(kDriveCacheVersion),
            // The timing table of the decoders and the grid measurements: when
            // they change, the tracks must be imported again
            QStringLiteral("grid=") + mixxx::rekordboxconstants::alignedPrefix,
            QStringLiteral("volume=") + volumeToken(devicePath),
            QStringLiteral("export.pdb=") + fileToken(rekordbox + QStringLiteral("export.pdb")),
            QStringLiteral("exportExt.pdb=") + fileToken(rekordbox + QStringLiteral("exportExt.pdb")),
            QStringLiteral("exportLibrary.db=") +
                    fileToken(rekordbox + QStringLiteral("exportLibrary.db")),
            QStringLiteral("USBANLZ=") + analysisFoldersToken(devicePath)};
    return tokens.join(QChar('|'));
}

// What the loading thread found out about each drive it read completely, for
// the preparation that follows (GUI thread). Empty/missing: no cache for it.
QMutex s_fingerprintMutex;
QHash<QString, QString> s_loadFingerprints;

void setLoadFingerprint(const QString& devicePath, const QString& fingerprint) {
    QMutexLocker locker(&s_fingerprintMutex);
    if (fingerprint.isEmpty()) {
        s_loadFingerprints.remove(devicePath);
    } else {
        s_loadFingerprints.insert(devicePath, fingerprint);
    }
}

QString loadFingerprint(const QString& devicePath) {
    QMutexLocker locker(&s_fingerprintMutex);
    return s_loadFingerprints.value(devicePath);
}

// Where the fingerprint of a completely prepared drive is kept
ConfigKey driveCacheKey(const QString& devicePlaylist) {
    return ConfigKey(QStringLiteral("[RekordboxDrive]"),
            QString::fromLatin1(QCryptographicHash::hash(
                    devicePlaylist.toUtf8(), QCryptographicHash::Md5)
                                        .toHex()));
}

// The life of the cache of a drive (10/12/2026, user): when it was last used and where the drive is
// (kept apart from the fingerprint, which is removed while a preparation goes on): "seconds since the
// epoch|path of the drive"
ConfigKey driveUsedKey(const QString& devicePlaylist) {
    return ConfigKey(QStringLiteral("[RekordboxDriveUsed]"), driveCacheKey(devicePlaylist).item);
}

// A drive that nobody used for two months loses its cache
constexpr qint64 kDriveCacheMaxAgeSecs = 60LL * 24 * 3600;
// Below this much free space in the storage of the app the caches of the drives that are not
// plugged in go, the least recently used first
constexpr qint64 kDriveCacheMinFreeBytes = 3LL * 1024 * 1024 * 1024;

// "volume=/storage/6CB9-F667,..." of a stored fingerprint: the path of the drive
QString drivePathOfFingerprint(const QString& fingerprint) {
    const QStringList tokens = fingerprint.split(QChar('|'));
    for (const QString& token : tokens) {
        if (token.startsWith(QStringLiteral("volume="))) {
            return token.mid(7).section(QChar(','), 0, 0);
        }
    }
    return QString();
}

// The drive was written to (rekordbox export or volume changed), not only changed by what the app does
// itself (cache version, grid table, storing on the drive) or by a file copied into it
bool driveRewritten(const QString& stored, const QString& current) {
    if (stored.isEmpty()) {
        return false;
    }
    static const QStringList kContent = {QStringLiteral("volume"),
            QStringLiteral("export.pdb"),
            QStringLiteral("exportExt.pdb"),
            QStringLiteral("exportLibrary.db")};
    QMap<QString, QString> before;
    for (const QString& token : stored.split(QChar('|'))) {
        before.insert(token.section(QChar('='), 0, 0), token);
    }
    for (const QString& token : current.split(QChar('|'))) {
        const QString name = token.section(QChar('='), 0, 0);
        if (kContent.contains(name) && before.contains(name) && before.value(name) != token) {
            return true;
        }
    }
    return false;
}

// FAT keeps local times and the system turns them into UTC with its time zone: after
// a change to summer time or a journey every time of an unchanged drive is moved by
// the same amount. True when that is the only difference; a drive that was written to
// has a new time in one place only, or a new size.
bool onlyTimeZoneChanged(const QString& stored, const QString& current) {
    // Where the time is in the value of each token ("size:time", "count:size:time:names")
    static const QHash<QString, int> kTimeField = {{QStringLiteral("export.pdb"), 1},
            {QStringLiteral("exportExt.pdb"), 1},
            {QStringLiteral("exportLibrary.db"), 1},
            {QStringLiteral("USBANLZ"), 1},
            {QStringLiteral("Contents"), 2}};
    constexpr qint64 kMaxShiftSecs = 26 * 3600;
    constexpr qint64 kShiftStepSecs = 15 * 60;
    const QStringList before = stored.split(QChar('|'));
    const QStringList now = current.split(QChar('|'));
    if (before.size() != now.size()) {
        return false;
    }
    qint64 shift = 0;
    int shifted = 0;
    for (int i = 0; i < now.size(); ++i) {
        const int field = kTimeField.value(now.at(i).section(QChar('='), 0, 0), -1);
        if (field < 0) {
            if (before.at(i) != now.at(i)) {
                return false;
            }
            continue;
        }
        QStringList a = before.at(i).split(QChar(':'));
        QStringList b = now.at(i).split(QChar(':'));
        if (a.size() != b.size()) {
            return false;
        }
        if (b.size() > field) {
            const qint64 timeBefore = a.at(field).toLongLong();
            const qint64 timeNow = b.at(field).toLongLong();
            // 0 or less: no time (no audio files, or too many to look at each)
            if (timeBefore > 0 && timeNow > 0) {
                const qint64 delta = timeNow - timeBefore;
                if (delta == 0 || (shifted > 0 && delta != shift)) {
                    return false;
                }
                shift = delta;
                ++shifted;
                a[field].clear();
                b[field].clear();
            }
        }
        if (a != b) {
            return false;
        }
    }
    // One time alone could be a file written again
    return shifted >= 2 && shift % kShiftStepSecs == 0 && std::abs(shift) <= kMaxShiftSecs;
}

// What differs between two fingerprints, for the log
QString fingerprintDifference(const QString& stored, const QString& current) {
    if (stored.isEmpty()) {
        return QStringLiteral(
                "no complete preparation is recorded for this drive (new drive, or the "
                "last one did not finish)");
    }
    QMap<QString, QString> before;
    const QStringList storedTokens = stored.split(QChar('|'));
    for (const QString& token : storedTokens) {
        before.insert(token.section(QChar('='), 0, 0), token);
    }
    QStringList changed;
    const QStringList currentTokens = current.split(QChar('|'));
    for (const QString& token : currentTokens) {
        const QString name = token.section(QChar('='), 0, 0);
        if (before.value(name) != token) {
            changed << name;
        }
        before.remove(name);
    }
    changed << before.keys();
    return changed.join(QStringLiteral(", ")) +
            QStringLiteral(" changed since its last complete preparation");
}

// Worker thread. Audio files copied by hand into Contents/ of a rekordbox drive
// are not in export.pdb: they are added at the end of the "All" list of the
// drive (no playlist), like the files of a plain drive. export.pdb is never
// written.
void appendHandCopiedTracks(QSqlDatabase& database,
        const QString& devicePath,
        const QString& device,
        int allPlaylistId,
        int position,
        const QSet<QString>& exportedPaths,
        QList<PlainTrack> tracks) {
    if (allPlaylistId == kInvalidPlaylistId) {
        return;
    }
    QElapsedTimer timer;
    timer.start();
    tracks.removeIf([&exportedPaths](const PlainTrack& track) {
        return exportedPaths.contains(pathKey(track.location));
    });
    QList<PlainRow> rows;
    int tagsRead = 0;
    if (!tracks.isEmpty() &&
            !readPlainRows(database, devicePath, tracks, &rows, &tagsRead)) {
        return;
    }
    if (!tracks.isEmpty()) {
        ScopedTransaction transaction(database);
        QSqlQuery insertTrack(database);
        QSqlQuery findByLocation(database);
        preparePlainTrackQueries(insertTrack, findByLocation);
        QSqlQuery insertPlaylistTrack(database);
        insertPlaylistTrack.prepare("INSERT INTO " + kRekordboxPlaylistTracksTable +
                " (playlist_id, track_id, position)"
                " VALUES (:playlist_id, :track_id, :position)");
        insertPlaylistTrack.bindValue(":playlist_id", allPlaylistId);
        for (int i = 0; i < tracks.size(); ++i) {
            // Negative ids: never those of the export, which its playlists use
            const int trackId = insertPlainTrack(insertTrack,
                    findByLocation,
                    rows.at(i),
                    tracks.at(i).location,
                    -1 - i,
                    device);
            if (trackId < 0) {
                continue;
            }
            insertPlaylistTrack.bindValue(":track_id", trackId);
            insertPlaylistTrack.bindValue(":position", position++);
            if (!insertPlaylistTrack.exec()) {
                LOG_FAILED_QUERY(insertPlaylistTrack);
            }
        }
        transaction.commit();
    }
    qInfo() << "Rekordbox device" << device << ":" << tracks.size()
            << "file(s) in Contents/ that are not in export.pdb," << timer.elapsed()
            << "ms";
}

// Worker thread. The genres of a drive (17/12/2026, user: filter the tracks by
// genre too): an entry "Genres" after the lists of the drive with one child per
// genre and its number of tracks, each a list of the drive's tracks of that genre
// (the tag of the file, or the genre of the rekordbox export) in the order of the
// drive; "Genres" itself lists every track that has a genre. Built again with the
// other lists at every load and removed with them (names "<drive>-->::genres::...").
void appendGenreEntries(QSqlDatabase& database,
        TreeItem* deviceItem,
        const QString& devicePath,
        int devicePlaylistId) {
    if (!deviceItem || devicePlaylistId == kInvalidPlaylistId) {
        return;
    }
    QSqlQuery query(database);
    query.prepare("SELECT l.id, l.genre FROM " + kRekordboxLibraryTable + " l JOIN " +
            kRekordboxPlaylistTracksTable +
            " pt ON pt.track_id=l.id"
            " WHERE pt.playlist_id=:playlist AND TRIM(IFNULL(l.genre, ''))<>''"
            " ORDER BY pt.position");
    query.bindValue(":playlist", devicePlaylistId);
    if (!query.exec()) {
        LOG_FAILED_QUERY(query) << "devicePath:" << devicePath;
        return;
    }
    // Grouped without regard to case, sorted by name; the first spelling is shown
    struct Genre {
        QString name;
        QList<int> trackIds;
        QSet<int> seen;
    };
    QMap<QString, Genre> genres;
    QList<int> allTrackIds;
    QSet<int> allSeen;
    while (query.next()) {
        const int trackId = query.value(0).toInt();
        const QString name = query.value(1).toString().trimmed();
        Genre& genre = genres[name.toLower()];
        if (genre.name.isEmpty()) {
            genre.name = name;
        }
        if (!genre.seen.contains(trackId)) {
            genre.seen.insert(trackId);
            genre.trackIds.append(trackId);
        }
        if (!allSeen.contains(trackId)) {
            allSeen.insert(trackId);
            allTrackIds.append(trackId);
        }
    }
    if (genres.isEmpty()) {
        return;
    }
    ScopedTransaction transaction(database);
    QSqlQuery insert(database);
    insert.prepare("INSERT INTO " + kRekordboxPlaylistTracksTable +
            " (playlist_id, track_id, position) VALUES (:playlist_id, :track_id, :position)");
    const auto fill = [&insert](int playlistId, const QList<int>& trackIds) {
        int position = 0;
        for (const int trackId : trackIds) {
            insert.bindValue(":playlist_id", playlistId);
            insert.bindValue(":track_id", trackId);
            insert.bindValue(":position", position++);
            if (!insert.exec()) {
                LOG_FAILED_QUERY(insert);
            }
        }
    };
    // Not "<drive>-->Genres": that may be a playlist of the export
    const QString parentName =
            devicePath + kPLaylistPathDelimiter + QStringLiteral("::genres::");
    const int allPlaylistId = createDevicePlaylist(database, parentName);
    if (allPlaylistId == kInvalidPlaylistId) {
        return;
    }
    fill(allPlaylistId, allTrackIds);
    TreeItem* pGenresItem = deviceItem->appendChild(QObject::tr("Genres"),
            QVariant(QList<QString>{parentName, IS_NOT_RECORDBOX_DEVICE}));
    for (const Genre& genre : std::as_const(genres)) {
        const QString name = parentName + kPLaylistPathDelimiter + genre.name;
        const int playlistId = createDevicePlaylist(database, name);
        if (playlistId == kInvalidPlaylistId) {
            continue;
        }
        fill(playlistId, genre.trackIds);
        pGenresItem->appendChild(
                QStringLiteral("%1 (%2)").arg(genre.name).arg(genre.trackIds.size()),
                QVariant(QList<QString>{name, IS_NOT_RECORDBOX_DEVICE}));
    }
    transaction.commit();
    qInfo() << "Drive" << devicePath << ":" << genres.size() << "genre(s) listed for"
            << allTrackIds.size() << "track(s)";
}

// Worker thread. Lists every audio file of a drive without rekordbox export
// (all folders, the skipped ones above excepted), with its tags. A track that
// is already in the Mixxx library (prepared or played before) takes the data
// of the library instead, with its BPM and key, without reading the file.
// The tracks are listed in one playlist for the drive (named like its path)
// and one per folder holding audio files (with those of its subfolders), whose
// items are appended below deviceItem.
QString scanPlainDevice(QSqlDatabase& database,
        TreeItem* deviceItem,
        const QString& device,
        const QString& devicePath) {
    QElapsedTimer timer;
    timer.start();
    QList<PlainTrack> tracks;
    QList<PlainRow> rows;
    int dirsRead = 0;
    QString fingerprint;
    if (!listAudioFiles(devicePath, QString(), &tracks, &dirsRead)) {
        return QString();
    }
    qInfo() << "Plain drive" << device << ":" << tracks.size() << "audio file(s) in"
            << dirsRead << "folder(s)," << timer.elapsed() << "ms";
    // USB cache for a drive without rekordbox export too. Read before the tags: a file
    // changed in between then shows as changed the next time. Without an export only
    // the files themselves tell a change, so a drive too big to look at each has none.
    // Nor has one whose export could not be read: it must be imported once it can.
    if (tracks.size() <= kMaxStatted &&
            !QFileInfo::exists(devicePath + QStringLiteral("/") + kPdbPath)) {
        const QString head = driveFingerprintHead(devicePath);
        const QString contents = contentsToken(devicePath, tracks);
        if (contents.isEmpty()) {
            return QString();
        }
        fingerprint = head + QStringLiteral("|Contents=") + contents;
    }
    // The data of each file, read before writing anything: the database stays
    // free for the interface while the files are read
    int tagsRead = 0;
    if (!readPlainRows(database, devicePath, tracks, &rows, &tagsRead)) {
        return QString();
    }

    ScopedTransaction transaction(database);
    removeDevicePlaylists(database, devicePath);

    const int devicePlaylistId = createDevicePlaylist(database, devicePath);
    QSqlQuery insertPlaylistTrack(database);
    insertPlaylistTrack.prepare("INSERT INTO " + kRekordboxPlaylistTracksTable +
            " (playlist_id, track_id, position) VALUES (:playlist_id, :track_id, :position)");
    QSqlQuery insertTrack(database);
    QSqlQuery findByLocation(database);
    preparePlainTrackQueries(insertTrack, findByLocation);

    // Folder ("A/B") -> playlist id and its next position; the sidebar items
    QHash<QString, std::pair<int, int>> folderPlaylists;
    QHash<QString, TreeItem*> folderItems;
    const auto playlistForFolder = [&](const QString& folder) -> std::pair<int, int>& {
        auto it = folderPlaylists.find(folder);
        if (it != folderPlaylists.end()) {
            return *it;
        }
        const int slash = folder.lastIndexOf(QChar('/'));
        TreeItem* parentItem = slash < 0
                ? deviceItem
                : folderItems.value(folder.left(slash), deviceItem);
        const QString name = devicePath + kPLaylistPathDelimiter +
                QString(folder).replace(QChar('/'), kPLaylistPathDelimiter);
        folderItems.insert(folder,
                parentItem->appendChild(folder.mid(slash + 1),
                        QVariant(QList<QString>{name, IS_NOT_RECORDBOX_DEVICE})));
        return *folderPlaylists.insert(folder, {createDevicePlaylist(database, name), 0});
    };
    const auto addToPlaylist = [&](int playlistId, int trackId, int position) {
        if (playlistId == kInvalidPlaylistId) {
            return;
        }
        insertPlaylistTrack.bindValue(":playlist_id", playlistId);
        insertPlaylistTrack.bindValue(":track_id", trackId);
        insertPlaylistTrack.bindValue(":position", position);
        if (!insertPlaylistTrack.exec()) {
            LOG_FAILED_QUERY(insertPlaylistTrack);
        }
    };

    int count = 0;
    for (int i = 0; i < tracks.size(); ++i) {
        const PlainTrack& track = tracks.at(i);
        const int trackId = insertPlainTrack(
                insertTrack, findByLocation, rows.at(i), track.location, i, device);
        if (trackId < 0) {
            continue;
        }
        addToPlaylist(devicePlaylistId, trackId, count);
        // Its folder and the ones above it, the parents first (their items
        // must exist before the children are appended)
        QStringList chain;
        for (QString f = track.folder; !f.isEmpty();
                f = f.contains(QChar('/')) ? f.left(f.lastIndexOf(QChar('/'))) : QString()) {
            chain.prepend(f);
        }
        for (const QString& f : std::as_const(chain)) {
            auto& [playlistId, position] = playlistForFolder(f);
            addToPlaylist(playlistId, trackId, position++);
        }
        count++;
    }
    transaction.commit();
    qInfo() << "Plain drive" << device << ":" << count << "track(s) listed," << tagsRead
            << "read from the files," << folderPlaylists.size() << "folder(s),"
            << timer.elapsed() << "ms";
    appendGenreEntries(database, deviceItem, devicePath, devicePlaylistId);
    setLoadFingerprint(devicePath, fingerprint);
    return devicePath;
}

// Worker thread. The whole export in memory: the parser jumps around in it, and every
// jump of a file stream is another read of the drive. Throws when it cannot be read.
std::unique_ptr<std::istream> openExport(const QString& dbPath) {
    // A few MB for thousands of tracks; a damaged size is left to the file stream
    constexpr qint64 kMaxInMemory = 64LL * 1024 * 1024;
    QFile file(dbPath);
    if (file.size() > kMaxInMemory) {
        return std::make_unique<std::ifstream>(dbPath.toStdString(), std::ifstream::binary);
    }
    if (!file.open(QIODevice::ReadOnly)) {
        throw std::runtime_error("export.pdb cannot be opened");
    }
    const QByteArray content = file.readAll();
    if (content.isEmpty() || content.size() != file.size()) {
        throw std::runtime_error("export.pdb cannot be read to its end");
    }
    return std::make_unique<std::istringstream>(content.toStdString(), std::ios::binary);
}

// Runs on a worker thread: it gets the label and the path by value. It used to
// read them from the TreeItem, whose data the main thread replaces right after
// starting this thread (activateChild): a concurrent QVariant copy and
// destruction, which crashed with "Scudo ERROR: invalid chunk state".
// deviceItem is only used to append the playlist children (upstream design).
// useExport false: the drive is listed as if it had no rekordbox export.
QString readDevice(mixxx::DbConnectionPoolPtr dbConnectionPool,
        TreeItem* deviceItem,
        const QString& device,
        const QString& devicePath,
        bool useExport) {

    qDebug() << "parseDeviceDB device: " << device << " devicePath: " << devicePath;

    QElapsedTimer loadTimer;
    loadTimer.start();
    // Until this drive is read completely there is nothing for the USB cache
    setLoadFingerprint(devicePath, QString());

    QString dbPath = devicePath + QStringLiteral("/") + kPdbPath;
    const bool plainDevice = !useExport || !QFile(dbPath).exists();

    // The pooler limits the lifetime all thread-local connections,
    // that should be closed immediately before exiting this function.
    const mixxx::DbConnectionPooler dbConnectionPooler(dbConnectionPool);
    QSqlDatabase database = mixxx::DbConnectionPooled(dbConnectionPool);

    //Open the database connection in this thread.
    VERIFY_OR_DEBUG_ASSERT(database.isOpen()) {
        qDebug() << "Failed to open database for Rekordbox parser."
                 << database.lastError();
        return QString();
    }

    //Give thread a low priority
    QThread* thisThread = QThread::currentThread();
    thisThread->setPriority(QThread::LowPriority);

    if (plainDevice) {
        // No rekordbox export (a plain USB stick, or one imported without it):
        // list its audio files
        return scanPlainDevice(database, deviceItem, device, devicePath);
    }

    // Before the export is read (see driveFingerprintHead)
    const QString fingerprintHead = driveFingerprintHead(devicePath);
    const qint64 headMs = loadTimer.elapsed();

    // Listed before the transaction: the drive is slow, and the database stays free
    // for the interface meanwhile. The same list tells which tracks are there.
    QList<PlainTrack> contentFiles;
    if (!listAudioFiles(devicePath, QStringLiteral("Contents"), &contentFiles, nullptr)) {
        return QString();
    }
    const qint64 listedMs = loadTimer.elapsed();
    const QString contentsFingerprint = contentsToken(devicePath, contentFiles);
    const qint64 statMs = loadTimer.elapsed();
    QSet<QString> filesOnDrive;
    filesOnDrive.reserve(contentFiles.size());
    for (const PlainTrack& file : std::as_const(contentFiles)) {
        filesOnDrive.insert(file.location);
    }
    mixxx::FileInfo fileInfo(dbPath);
    if (!Sandbox::askForAccess(&fileInfo)) {
        return QString();
    }
    const std::unique_ptr<std::istream> pExport = openExport(dbPath);

    ScopedTransaction transaction(database);

    // Playlists left by an earlier load of this drive would make the inserts below fail
    removeDevicePlaylists(database, devicePath);

    QSqlQuery query(database);
    query.prepare("INSERT INTO " + kRekordboxLibraryTable +
            " (rb_id, artist, title, album, year,"
            "genre,comment,tracknumber,bpm, bitrate,duration, location,"
            "rating,key,analyze_path,device,color) VALUES (:rb_id, :artist, "
            ":title, :album, :year,:genre,"
            ":comment, :tracknumber,:bpm, :bitrate,:duration, :location,"
            ":rating,:key,:analyze_path,:device,:color)");

    int audioFilesCount = 0;

    // Create a playlist for all the tracks on a device
    int playlistID = createDevicePlaylist(database, devicePath);

    QSqlQuery queryInsertIntoDevicePlaylistTracks(database);
    queryInsertIntoDevicePlaylistTracks.prepare(
            "INSERT INTO " + kRekordboxPlaylistTracksTable +
            " (playlist_id, track_id, position) "
            "VALUES (:playlist_id, :track_id, :position)");

    queryInsertIntoDevicePlaylistTracks.bindValue(":playlist_id", playlistID);

    kaitai::kstream ks(pExport.get());

    rekordbox_pdb_t rekordboxDB = rekordbox_pdb_t(&ks);

    // There are other types of tables (eg. COLOR), these are the only ones we are
    // interested at the moment. Perhaps when/if
    // https://github.com/mixxxdj/mixxx/issues/6852
    // is completed, this can be revisited.
    // Attempt was made to also recover HISTORY
    // playlists (which are found on removable Rekordbox devices), however
    // they didn't appear to contain valid row_ref_t structures.
    constexpr int totalTables = 8;

    rekordbox_pdb_t::page_type_t tableOrder[totalTables] = {
            rekordbox_pdb_t::PAGE_TYPE_KEYS,
            rekordbox_pdb_t::PAGE_TYPE_GENRES,
            rekordbox_pdb_t::PAGE_TYPE_ARTISTS,
            rekordbox_pdb_t::PAGE_TYPE_ALBUMS,
            rekordbox_pdb_t::PAGE_TYPE_PLAYLIST_ENTRIES,
            rekordbox_pdb_t::PAGE_TYPE_TRACKS,
            rekordbox_pdb_t::PAGE_TYPE_PLAYLIST_TREE,
            rekordbox_pdb_t::PAGE_TYPE_HISTORY};

    QMap<uint32_t, QString> keysMap;
    QMap<uint32_t, QString> genresMap;
    QMap<uint32_t, QString> artistsMap;
    QMap<uint32_t, QString> albumsMap;
    QMap<uint32_t, QString> playlistNameMap;
    QMap<uint32_t, bool> playlistIsFolderMap;
    QMap<uint32_t, QMap<uint32_t, uint32_t>> playlistTreeMap;
    QMap<uint32_t, QMap<uint32_t, uint32_t>> playlistTrackMap;
    // pathKey() of every file the export lists
    QSet<QString> exportedPaths;

    bool folderOrPlaylistFound = false;

    // A damaged file can have a list of pages that goes round in circles
    const qint64 maxPages =
            QFileInfo(dbPath).size() / std::max<qint64>(1, rekordboxDB.len_page()) + 1;

    for (int tableOrderIndex = 0; tableOrderIndex < totalTables; tableOrderIndex++) {
        for (const auto& table : *rekordboxDB.tables()) {
            if (table->type() == tableOrder[tableOrderIndex]) {
                uint16_t lastIndex = table->last_page()->index();
                rekordbox_pdb_t::page_ref_t* currentRef = table->first_page();
                qint64 pagesRead = 0;

                while (true) {
                    if (++pagesRead > maxPages) {
                        throw std::runtime_error("endless list of pages");
                    }
                    rekordbox_pdb_t::page_t* page = currentRef->body();

                    // The rows are of the type of their page (static_cast below)
                    if (page->is_data_page() && page->type() == table->type()) {
                        for (const auto& rowgroup : *page->row_groups()) {
                            for (const auto& rowRef : *rowgroup->rows()) {
                                if (rowRef->present()) {
                                    switch (tableOrder[tableOrderIndex]) {
                                    case rekordbox_pdb_t::PAGE_TYPE_KEYS: {
                                        auto* key =
                                                static_cast<rekordbox_pdb_t::key_row_t*>(
                                                        rowRef->body());
                                        keysMap[key->id()] = getText(key->name());
                                    } break;
                                    case rekordbox_pdb_t::PAGE_TYPE_GENRES: {
                                        auto* genre =
                                                static_cast<rekordbox_pdb_t::genre_row_t*>(
                                                        rowRef->body());
                                        genresMap[genre->id()] = getText(genre->name());
                                    } break;
                                    case rekordbox_pdb_t::PAGE_TYPE_ARTISTS: {
                                        auto* artist =
                                                static_cast<rekordbox_pdb_t::artist_row_t*>(
                                                        rowRef->body());
                                        artistsMap[artist->id()] = getText(artist->name());
                                    } break;
                                    case rekordbox_pdb_t::PAGE_TYPE_ALBUMS: {
                                        auto* album =
                                                static_cast<rekordbox_pdb_t::album_row_t*>(
                                                        rowRef->body());
                                        albumsMap[album->id()] = getText(album->name());
                                    } break;
                                    case rekordbox_pdb_t::PAGE_TYPE_PLAYLIST_ENTRIES: {
                                        auto* playlistEntry =
                                                static_cast<rekordbox_pdb_t::playlist_entry_row_t*>(
                                                        rowRef->body());
                                        playlistTrackMap
                                                [playlistEntry->playlist_id()]
                                                [playlistEntry->entry_index()] =
                                                        playlistEntry
                                                                ->track_id();
                                    } break;
                                    case rekordbox_pdb_t::PAGE_TYPE_TRACKS: {
                                        auto* track =
                                                static_cast<rekordbox_pdb_t::track_row_t*>(
                                                        rowRef->body());
                                        exportedPaths.insert(pathKey(devicePath +
                                                getText(track->file_path())));
                                        if (insertTrack(database,
                                                    track,
                                                    query,
                                                    queryInsertIntoDevicePlaylistTracks,
                                                    artistsMap,
                                                    albumsMap,
                                                    genresMap,
                                                    keysMap,
                                                    devicePath,
                                                    device,
                                                    filesOnDrive,
                                                    audioFilesCount)) {
                                            audioFilesCount++;
                                        }
                                    } break;
                                    case rekordbox_pdb_t::PAGE_TYPE_PLAYLIST_TREE: {
                                        auto* playlistTree =
                                                static_cast<rekordbox_pdb_t::playlist_tree_row_t*>(
                                                        rowRef->body());

                                        playlistNameMap[playlistTree->id()] =
                                                getText(playlistTree->name());
                                        playlistIsFolderMap[playlistTree
                                                                    ->id()] =
                                                playlistTree->is_folder();
                                        playlistTreeMap
                                                [playlistTree->parent_id()]
                                                [playlistTree->sort_order()] =
                                                        playlistTree->id();

                                        folderOrPlaylistFound = true;
                                    } break;
                                    default:
                                        // we currently don't handle any other
                                        // data, even though there is more.
                                        break;
                                    }
                                }
                            }
                        }
                    }

                    if (currentRef->index() == lastIndex) {
                        break;
                    } else {
                        currentRef = page->next_page();
                    }
                }
            }
        }
    }

    if (audioFilesCount > 0 || folderOrPlaylistFound) {
        // If we have found anything, recursively build playlist/folder TreeItem children
        // for the original device TreeItem
        buildPlaylistTree(database,
                deviceItem,
                0,
                playlistNameMap,
                playlistIsFolderMap,
                playlistTreeMap,
                playlistTrackMap,
                devicePath,
                device);
    }

    qDebug() << "Found: " << audioFilesCount << " audio files in Rekordbox device " << device;

    transaction.commit();
    const qint64 importedMs = loadTimer.elapsed();

    appendHandCopiedTracks(database,
            devicePath,
            device,
            playlistID,
            audioFilesCount,
            exportedPaths,
            std::move(contentFiles));
    // Only a drive read completely gets a fingerprint
    if (!contentsFingerprint.isEmpty()) {
        setLoadFingerprint(devicePath,
                fingerprintHead + QStringLiteral("|Contents=") + contentsFingerprint);
    }
    // After the tracks copied by hand: they are in the drive's list too
    appendGenreEntries(database, deviceItem, devicePath, playlistID);
    qInfo() << "Rekordbox device" << device << ": loaded in" << loadTimer.elapsed()
            << "ms (fingerprint of the folders" << headMs << "ms, listing of Contents/"
            << listedMs - headMs << "ms, stat of its files" << statMs - listedMs
            << "ms, export read and imported" << importedMs - statMs << "ms," << audioFilesCount << "track(s))";

    return devicePath;
}

QString parseDeviceDB(mixxx::DbConnectionPoolPtr dbConnectionPool,
        TreeItem* deviceItem,
        const QString& device,
        const QString& devicePath) {
    try {
        return readDevice(dbConnectionPool, deviceItem, device, devicePath, true);
    } catch (const std::exception& e) {
        // The parser throws on a damaged or cut off export.pdb (a drive pulled out while
        // it was written)
        qWarning() << "The rekordbox export of" << devicePath << "cannot be read:" << e.what();
    } catch (...) {
        // Android: libMNN.so carries its own C++ runtime, so the exceptions of the
        // standard library (a read past the end of the file) are not a std::exception here
        qWarning() << "The rekordbox export of" << devicePath << "cannot be read";
    }
    if (!QFileInfo::exists(devicePath + QStringLiteral("/") + kPdbPath)) {
        // Unplugged while it was read
        return QString();
    }
    qWarning() << "Listing the audio files of" << devicePath << "instead";
    return readDevice(dbConnectionPool, deviceItem, device, devicePath, false);
}

void buildPlaylistTree(
        QSqlDatabase& database,
        TreeItem* parent,
        uint32_t parentID,
        QMap<uint32_t, QString>& playlistNameMap,
        QMap<uint32_t, bool>& playlistIsFolderMap,
        QMap<uint32_t, QMap<uint32_t, uint32_t>>& playlistTreeMap,
        QMap<uint32_t, QMap<uint32_t, uint32_t>>& playlistTrackMap,
        const QString& playlistPath,
        const QString& device) {
    // Only the entries that exist, not every index up to the last one: in a damaged
    // export an index can be any 32-bit number. take(): a folder inside itself ends here.
    const QMap<uint32_t, uint32_t> children = playlistTreeMap.take(parentID);
    for (const uint32_t childID : children) {
        if (childID == 0) {
            continue;
        }
        QString playlistItemName = playlistNameMap[childID];

        QString currentPath = playlistPath + kPLaylistPathDelimiter + playlistItemName;

        TreeItem* child = parent->appendChild(playlistItemName,
                QVariant(QList<QString>{currentPath, IS_NOT_RECORDBOX_DEVICE}));

        // Create a playlist for this child
        QSqlQuery queryInsertIntoPlaylist(database);
        queryInsertIntoPlaylist.prepare(
                "INSERT INTO " + kRekordboxPlaylistsTable +
                " (name) "
                "VALUES (:name)");

        queryInsertIntoPlaylist.bindValue(":name", currentPath);

        if (!queryInsertIntoPlaylist.exec()) {
            LOG_FAILED_QUERY(queryInsertIntoPlaylist)
                    << "currentPath" << currentPath;
            // Do not give up the whole tree for one playlist: the ones after it
            // would be missing (this was the case with a leftover "CUE Analysis Playlist")
            continue;
        }

        QSqlQuery idQuery(database);
        idQuery.prepare("select id from " + kRekordboxPlaylistsTable + " where name=:path");
        idQuery.bindValue(":path", currentPath);

        if (!idQuery.exec()) {
            LOG_FAILED_QUERY(idQuery)
                    << "currentPath" << currentPath;
            continue;
        }

        int playlistID = kInvalidPlaylistId;
        while (idQuery.next()) {
            playlistID = idQuery.value(idQuery.record().indexOf("id")).toInt();
        }

        QSqlQuery queryInsertIntoPlaylistTracks(database);
        queryInsertIntoPlaylistTracks.prepare(
                "INSERT INTO " + kRekordboxPlaylistTracksTable +
                " (playlist_id, track_id, position) "
                "VALUES (:playlist_id, :track_id, :position)");

        if (playlistTrackMap.contains(childID)) {
            // Add playlist tracks for children
            const QMap<uint32_t, uint32_t> tracks = playlistTrackMap.value(childID);
            QSqlQuery finderQuery(database);
            finderQuery.prepare("select id from " + kRekordboxLibraryTable +
                    " where rb_id=:rb_id and device=:device");
            for (auto it = tracks.constBegin(); it != tracks.constEnd(); ++it) {
                const uint32_t trackIndex = it.key();
                const uint32_t rbTrackID = it.value();
                if (trackIndex == 0) {
                    continue;
                }

                int trackID = -1;
                finderQuery.bindValue(":rb_id", rbTrackID);
                finderQuery.bindValue(":device", device);

                if (!finderQuery.exec()) {
                    LOG_FAILED_QUERY(finderQuery)
                            << "rbTrackID:" << rbTrackID
                            << "device:" << device;
                    return;
                }

                if (finderQuery.next()) {
                    trackID = finderQuery.value(finderQuery.record().indexOf("id")).toInt();
                }
                if (trackID < 0) {
                    continue;
                }

                queryInsertIntoPlaylistTracks.bindValue(":playlist_id", playlistID);
                queryInsertIntoPlaylistTracks.bindValue(":track_id", trackID);
                queryInsertIntoPlaylistTracks.bindValue(":position", static_cast<int>(trackIndex));

                if (!queryInsertIntoPlaylistTracks.exec()) {
                    LOG_FAILED_QUERY(queryInsertIntoPlaylistTracks)
                            << "playlistID:" << playlistID
                            << "trackID:" << trackID
                            << "trackIndex:" << trackIndex;

                    return;
                }
            }
        }

        if (playlistIsFolderMap[childID]) {
            // If this child is a folder (playlists are only leaf nodes), build playlist tree for it
            buildPlaylistTree(database,
                    child,
                    childID,
                    playlistNameMap,
                    playlistIsFolderMap,
                    playlistTreeMap,
                    playlistTrackMap,
                    currentPath,
                    device);
        }
    }
}

void clearDeviceTables(QSqlDatabase& database, TreeItem* child) {
    ScopedTransaction transaction(database);

    int trackID = -1;
    int playlistID = kInvalidPlaylistId;
    QSqlQuery tracksQuery(database);
    tracksQuery.prepare("select id from " + kRekordboxLibraryTable + " where device=:device");
    tracksQuery.bindValue(":device", child->getLabel());

    QSqlQuery deletePlaylistsQuery(database);
    deletePlaylistsQuery.prepare("delete from " + kRekordboxPlaylistsTable + " where id=:id");

    QSqlQuery deletePlaylistTracksQuery(database);
    deletePlaylistTracksQuery.prepare("delete from " +
            kRekordboxPlaylistTracksTable + " where playlist_id=:playlist_id");

    if (!tracksQuery.exec()) {
        LOG_FAILED_QUERY(tracksQuery)
                << "device:" << child->getLabel();
    }

    while (tracksQuery.next()) {
        trackID = tracksQuery.value(tracksQuery.record().indexOf("id")).toInt();

        QSqlQuery playlistTracksQuery(database);
        playlistTracksQuery.prepare("select playlist_id from " +
                kRekordboxPlaylistTracksTable + " where track_id=:track_id");
        playlistTracksQuery.bindValue(":track_id", trackID);

        if (!playlistTracksQuery.exec()) {
            LOG_FAILED_QUERY(playlistTracksQuery)
                    << "trackID:" << trackID;
        }

        while (playlistTracksQuery.next()) {
            playlistID = playlistTracksQuery
                                 .value(playlistTracksQuery.record().indexOf(
                                         "playlist_id"))
                                 .toInt();

            deletePlaylistsQuery.bindValue(":id", playlistID);

            if (!deletePlaylistsQuery.exec()) {
                LOG_FAILED_QUERY(deletePlaylistsQuery)
                        << "playlistID:" << playlistID;
            }

            deletePlaylistTracksQuery.bindValue(":playlist_id", playlistID);

            if (!deletePlaylistTracksQuery.exec()) {
                LOG_FAILED_QUERY(deletePlaylistTracksQuery)
                        << "playlistID:" << playlistID;
            }
        }
    }

    QSqlQuery deleteTracksQuery(database);
    deleteTracksQuery.prepare("delete from " + kRekordboxLibraryTable + " where device=:device");
    deleteTracksQuery.bindValue(":device", child->getLabel());

    if (!deleteTracksQuery.exec()) {
        LOG_FAILED_QUERY(deleteTracksQuery)
                << "device:" << child->getLabel();
    }

    transaction.commit();
}

void setHotCue(TrackPointer track,
        mixxx::audio::FramePos startPosition,
        mixxx::audio::FramePos endPosition,
        int id,
        const QString& label,
        mixxx::RgbColor::optional_t color) {
    // A damaged entry (hot cue number 0 or far too big) must not reach
    // createAndAddCue(), which returns no cue for it
    if (id < mixxx::kFirstHotCueIndex || id >= kMaxNumberOfHotcues) {
        qWarning() << "Rekordbox: ignoring hot cue with invalid number" << (id + 1);
        return;
    }
    CuePointer pCue;
    const QList<CuePointer> cuePoints = track->getCuePoints();
    for (const CuePointer& trackCue : cuePoints) {
        if (trackCue->getHotCue() == id) {
            pCue = trackCue;
            break;
        }
    }

    mixxx::CueType type = mixxx::CueType::HotCue;
    if (endPosition.isValid()) {
        type = mixxx::CueType::Loop;
    }

    // No color of its own: green for a cue, amber for a loop (as rekordbox
    // draws them), not the one Mixxx gives a new cue. Also applied to a cue
    // already in the library, which an earlier import may have left black.
    const mixxx::RgbColor finalColor = color.value_or(
            endPosition.isValid() ? kDefaultHotLoopColor : kDefaultHotCueColor);
    if (pCue) {
        pCue->setStartAndEndPosition(startPosition, endPosition);
    } else {
        pCue = track->createAndAddCue(
                type,
                id,
                startPosition,
                endPosition,
                finalColor);
    }
    if (!pCue) {
        return;
    }
    pCue->setLabel(label);
    pCue->setColor(finalColor);
}

struct ConstantTempoGrid {
    double firstBeatMs;  // on the first downbeat, in rekordbox time
    double beatLengthMs; // exact, not rounded like the exported tempo
};

/// rekordbox stores every beat in whole milliseconds and its tempo in
/// hundredths of a BPM. Read one by one, a constant 122.98 BPM grid has
/// intervals alternating between 487 and 488 ms, so Beats::fromBeatPositions()
/// starts a new marker on almost every beat and the BPM display and SYNC
/// follow that rounding noise. Using the exported tempo instead is no better:
/// it is rounded too (up to 0.08 BPM off on real exports), which drifts by
/// tens of ms over a track.
///
/// Fit a line through all the beats instead. If no beat is further from it
/// than the millisecond rounding allows, the grid is constant and the fitted
/// slope is its true beat length. Real tempo changes and hand-edited grids
/// fail the test and keep their beat map.
std::optional<ConstantTempoGrid> fitConstantTempoGrid(
        const std::vector<std::unique_ptr<rekordbox_anlz_t::beat_grid_beat_t>>&
                gridBeats) {
    // Rounding to whole ms leaves at most 0.5 ms; allow a little more for
    // the sample-accurate positions rekordbox rounds from.
    constexpr double kToleranceMs = 1.0;
    constexpr std::size_t kMinBeats = 16;
    const std::size_t n = gridBeats.size();
    if (n < kMinBeats) {
        return std::nullopt;
    }
    // Least squares of time against beat index, centred for precision
    const double meanIndex = (n - 1) / 2.0;
    double meanTime = 0;
    for (const auto& beat : gridBeats) {
        meanTime += beat->time();
    }
    meanTime /= n;
    double sxy = 0;
    double sxx = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const double dx = i - meanIndex;
        sxy += dx * (gridBeats[i]->time() - meanTime);
        sxx += dx * dx;
    }
    const double beatLengthMs = sxy / sxx;
    // 20..400 BPM
    if (!(beatLengthMs > 150 && beatLengthMs < 3000)) {
        return std::nullopt;
    }
    const double zeroMs = meanTime - meanIndex * beatLengthMs;
    std::optional<std::size_t> firstDownbeat;
    for (std::size_t i = 0; i < n; ++i) {
        const double fitted = zeroMs + i * beatLengthMs;
        if (std::fabs(gridBeats[i]->time() - fitted) > kToleranceMs) {
            return std::nullopt;
        }
        if (!firstDownbeat && gridBeats[i]->beat_number() == 1) {
            firstDownbeat = i;
        }
    }
    // Mixxx counts bars from the grid anchor: put it on a rekordbox downbeat
    // so the bar markers match the CDJ.
    return ConstantTempoGrid{zeroMs + firstDownbeat.value_or(0) * beatLengthMs,
            beatLengthMs};
}

void readAnalyzeImpl(TrackPointer track,
        mixxx::audio::SampleRate sampleRate,
        double timingOffset,
        const QString& beatsSubversion,
        bool ignoreCues,
        const QString& anlzPath) {
    if (!QFile(anlzPath).exists()) {
        return;
    }

    qDebug() << "Rekordbox ANLZ path:" << anlzPath << " for: " << track->getTitle();

    std::ifstream ifs(anlzPath.toStdString(), std::ifstream::binary);
    kaitai::kstream ks(&ifs);

    rekordbox_anlz_t anlz = rekordbox_anlz_t(&ks);

    const double sampleRateKhz = sampleRate / 1000.0;

    QList<memory_cue_loop_t> memoryCuesAndLoops;
    int lastHotCueIndex = 0;

    for (const auto& section : *anlz.sections()) {
        switch (section->fourcc()) {
        case rekordbox_anlz_t::SECTION_TAGS_BEAT_GRID: {
            if (!ignoreCues) {
                break;
            }

            auto* beatGridTag =
                    static_cast<rekordbox_anlz_t::beat_grid_tag_t*>(
                            section->body());

            const auto& gridBeats = *beatGridTag->beats();
            QVector<mixxx::audio::FramePos> beats;

            for (const auto& beat : gridBeats) {
                double time = static_cast<double>(beat->time()) - timingOffset;
                // Ensure no offset times are less than 1
                if (time < 1) {
                    time = 1;
                }
                beats << mixxx::audio::FramePos(sampleRateKhz * static_cast<double>(time));
            }
            if (beats.size() < 2) {
                break;
            }

            mixxx::BeatsPointer pBeats;
            const auto constantGrid = fitConstantTempoGrid(gridBeats);
            if (constantGrid) {
                double firstBeatMs = constantGrid->firstBeatMs - timingOffset;
                // Whole bars, so the anchor stays on a downbeat
                while (firstBeatMs < 1) {
                    firstBeatMs += 4 * constantGrid->beatLengthMs;
                }
                pBeats = mixxx::Beats::fromConstTempo(sampleRate,
                        mixxx::audio::FramePos(sampleRateKhz * firstBeatMs),
                        mixxx::Bpm(60000.0 / constantGrid->beatLengthMs),
                        beatsSubversion);
            } else {
                pBeats = mixxx::Beats::fromBeatPositions(
                        sampleRate,
                        beats,
                        beatsSubversion);
            }
            const bool set = track->trySetBeats(pBeats);
            qDebug() << "Rekordbox beat grid:" << beats.size()
                     << (constantGrid ? "beats, constant tempo, first at"
                                      : "beats, beat map, first at")
                     << (beats.isEmpty() ? 0.0 : beats.first().value() / sampleRateKhz)
                     << "ms, timing offset" << timingOffset << "ms, changed:" << set
                     << "for:" << track->getTitle();
        } break;
        case rekordbox_anlz_t::SECTION_TAGS_CUES: {
            if (ignoreCues) {
                break;
            }

            auto* cuesTag =
                    static_cast<rekordbox_anlz_t::cue_tag_t*>(
                            section->body());

            for (const auto& cueEntry : *cuesTag->cues()) {
                double time = static_cast<double>(cueEntry->time()) - timingOffset;
                // Ensure no offset times are less than 1
                if (time < 1) {
                    time = 1;
                }
                const auto position = mixxx::audio::FramePos(
                        sampleRateKhz * static_cast<double>(time));

                switch (cuesTag->type()) {
                case rekordbox_anlz_t::CUE_LIST_TYPE_MEMORY_CUES: {
                    switch (cueEntry->type()) {
                    case rekordbox_anlz_t::CUE_ENTRY_TYPE_MEMORY_CUE: {
                        memory_cue_loop_t memoryCue;
                        memoryCue.startPosition = position;
                        memoryCue.endPosition = mixxx::audio::kInvalidFramePos;
                        memoryCue.color = mixxx::RgbColor::nullopt();
                        memoryCuesAndLoops << memoryCue;
                    } break;
                    case rekordbox_anlz_t::CUE_ENTRY_TYPE_LOOP: {
                        double endTime = static_cast<double>(cueEntry->loop_time()) - timingOffset;
                        // Ensure no offset times are less than 1
                        if (endTime < 1) {
                            endTime = 1;
                        }

                        memory_cue_loop_t loop;
                        loop.startPosition = position;
                        loop.endPosition = mixxx::audio::FramePos(
                                sampleRateKhz * static_cast<double>(endTime));
                        loop.color = mixxx::RgbColor::nullopt();
                        memoryCuesAndLoops << loop;
                    } break;
                    }
                } break;
                case rekordbox_anlz_t::CUE_LIST_TYPE_HOT_CUES: {
                    int hotCueIndex = static_cast<int>(cueEntry->hot_cue() - 1);
                    if (hotCueIndex > lastHotCueIndex) {
                        lastHotCueIndex = hotCueIndex;
                    }
                    setHotCue(
                            track,
                            position,
                            mixxx::audio::kInvalidFramePos,
                            hotCueIndex,
                            QString(),
                            mixxx::RgbColor::nullopt());
                } break;
                }
            }
        } break;
        case rekordbox_anlz_t::SECTION_TAGS_CUES_2: {
            if (ignoreCues) {
                break;
            }

            auto* cuesExtendedTag =
                    static_cast<rekordbox_anlz_t::cue_extended_tag_t*>(
                            section->body());

            for (const auto& cueExtendedEntry : *cuesExtendedTag->cues()) {
                double time = static_cast<double>(cueExtendedEntry->time()) - timingOffset;
                // Ensure no offset times are less than 1
                if (time < 1) {
                    time = 1;
                }
                const auto position = mixxx::audio::FramePos(
                        sampleRateKhz * static_cast<double>(time));

                switch (cuesExtendedTag->type()) {
                case rekordbox_anlz_t::CUE_LIST_TYPE_MEMORY_CUES: {
                    switch (cueExtendedEntry->type()) {
                    case rekordbox_anlz_t::CUE_ENTRY_TYPE_MEMORY_CUE: {
                        memory_cue_loop_t memoryCue;
                        memoryCue.startPosition = position;
                        memoryCue.endPosition = mixxx::audio::kInvalidFramePos;
                        memoryCue.comment = fromUtf16BeString(cueExtendedEntry->comment());
                        memoryCue.color = cueColorFromID(static_cast<int>(
                                cueExtendedEntry->color_id()));
                        memoryCuesAndLoops << memoryCue;
                    } break;
                    case rekordbox_anlz_t::CUE_ENTRY_TYPE_LOOP: {
                        double endTime =
                                static_cast<double>(
                                        cueExtendedEntry->loop_time()) -
                                timingOffset;
                        // Ensure no offset times are less than 1
                        if (endTime < 1) {
                            endTime = 1;
                        }

                        memory_cue_loop_t loop;
                        loop.startPosition = position;
                        loop.endPosition = mixxx::audio::FramePos(
                                sampleRateKhz * static_cast<double>(endTime));
                        loop.comment = fromUtf16BeString(cueExtendedEntry->comment());
                        loop.color = cueColorFromID(static_cast<int>(cueExtendedEntry->color_id()));
                        memoryCuesAndLoops << loop;
                    } break;
                    }
                } break;
                case rekordbox_anlz_t::CUE_LIST_TYPE_HOT_CUES: {
                    int hotCueIndex = static_cast<int>(cueExtendedEntry->hot_cue() - 1);
                    if (hotCueIndex > lastHotCueIndex) {
                        lastHotCueIndex = hotCueIndex;
                    }
                    // The color fields are missing in short entries (their
                    // getters would return garbage) and all zero when the
                    // cue has no color of its own: then the default one
                    const bool hasRgb = !cueExtendedEntry->_is_null_color_red() &&
                            !cueExtendedEntry->_is_null_color_green() &&
                            !cueExtendedEntry->_is_null_color_blue();
                    setHotCue(track,
                            position,
                            mixxx::audio::kInvalidFramePos,
                            hotCueIndex,
                            fromUtf16BeString(cueExtendedEntry->comment()),
                            hotCueColorFromRgb(hasRgb,
                                    hasRgb ? cueExtendedEntry->color_red() : 0,
                                    hasRgb ? cueExtendedEntry->color_green() : 0,
                                    hasRgb ? cueExtendedEntry->color_blue() : 0));
                } break;
                }
            }
        } break;
        default:
            break;
        }
    }

    if (memoryCuesAndLoops.size() > 0) {
        std::sort(memoryCuesAndLoops.begin(),
                memoryCuesAndLoops.end(),
                [](const memory_cue_loop_t& a, const memory_cue_loop_t& b)
                        -> bool { return a.startPosition < b.startPosition; });

        bool mainCueFound = false;

        // Add memory cues and loops
        for (int memoryCueOrLoopIndex = 0;
                memoryCueOrLoopIndex < memoryCuesAndLoops.size();
                memoryCueOrLoopIndex++) {
            memory_cue_loop_t memoryCueOrLoop = memoryCuesAndLoops[memoryCueOrLoopIndex];

            if (!mainCueFound && !memoryCueOrLoop.endPosition.isValid()) {
                // Set first chronological memory cue as Mixxx MainCue
                track->setMainCuePosition(memoryCueOrLoop.startPosition);
                CuePointer pMainCue = track->findCueByType(mixxx::CueType::MainCue);
                if (pMainCue) {
                    pMainCue->setLabel(memoryCueOrLoop.comment);
                    // Dereferencing an empty color (a memory cue of a PCOB tag
                    // or without a color) is undefined behavior
                    if (memoryCueOrLoop.color) {
                        pMainCue->setColor(*memoryCueOrLoop.color);
                    }
                }
                mainCueFound = true;
            } else {
                // Mixxx v2.4 will feature multiple loops, so these saved here will be usable
                // For 2.3, Mixxx treats them as hotcues and the first one will be loaded as the single loop Mixxx supports
                lastHotCueIndex++;
                setHotCue(
                        track,
                        memoryCueOrLoop.startPosition,
                        memoryCueOrLoop.endPosition,
                        lastHotCueIndex,
                        memoryCueOrLoop.comment,
                        memoryCueOrLoop.color
                                ? memoryCueOrLoop.color
                                : mixxx::RgbColor::optional(
                                          memoryCueOrLoop.endPosition.isValid()
                                                  ? kDefaultHotLoopColor
                                                  : kDefaultMemoryCueColor));
            }
        }
    }
}

// A read error (drive unplugged, corrupt file) must never abort the app: the
// Kaitai parser throws std::ios_base::failure / kaitai exceptions
void readAnalyze(TrackPointer track,
        mixxx::audio::SampleRate sampleRate,
        double timingOffset,
        const QString& beatsSubversion,
        bool ignoreCues,
        const QString& anlzPath) {
    try {
        readAnalyzeImpl(track, sampleRate, timingOffset, beatsSubversion, ignoreCues, anlzPath);
    } catch (const std::exception& e) {
        qWarning() << "Rekordbox: cannot read the analysis file" << anlzPath << ":" << e.what();
    } catch (...) {
        qWarning() << "Rekordbox: cannot read the analysis file" << anlzPath;
    }
}

} // anonymous namespace

namespace {

// An analysis file is a few hundred KB; anything bigger is not one
constexpr qint64 kMaxAnlzFileSize = 8 * 1024 * 1024;

bool readAnlzFile(const QString& path, std::string* pData) {
    QFile file(path);
    if (!file.exists() || file.size() <= 0 || file.size() > kMaxAnlzFileSize ||
            !file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray bytes = file.readAll();
    if (bytes.isEmpty()) {
        return false;
    }
    pData->assign(bytes.constData(), static_cast<size_t>(bytes.size()));
    return true;
}

/// Kind and verse number of a phrase from its id, which depends on the mood
/// of the track. False for an id rekordbox does not define.
bool phraseKind(rekordbox_anlz_t::track_mood_t mood,
        int id,
        RekordboxPhrase::Kind* pKind,
        int* pNumber) {
    *pNumber = 0;
    switch (mood) {
    case rekordbox_anlz_t::TRACK_MOOD_HIGH:
        switch (id) {
        case rekordbox_anlz_t::MOOD_HIGH_PHRASE_INTRO:
            *pKind = RekordboxPhrase::Kind::Intro;
            return true;
        case rekordbox_anlz_t::MOOD_HIGH_PHRASE_UP:
            *pKind = RekordboxPhrase::Kind::Up;
            return true;
        case rekordbox_anlz_t::MOOD_HIGH_PHRASE_DOWN:
            *pKind = RekordboxPhrase::Kind::Down;
            return true;
        case rekordbox_anlz_t::MOOD_HIGH_PHRASE_CHORUS:
            *pKind = RekordboxPhrase::Kind::Chorus;
            return true;
        case rekordbox_anlz_t::MOOD_HIGH_PHRASE_OUTRO:
            *pKind = RekordboxPhrase::Kind::Outro;
            return true;
        default:
            return false;
        }
    case rekordbox_anlz_t::TRACK_MOOD_LOW:
        switch (id) {
        case rekordbox_anlz_t::MOOD_LOW_PHRASE_INTRO:
            *pKind = RekordboxPhrase::Kind::Intro;
            return true;
        // "1b" and "1c" are only shown as "Verse 1" by rekordbox
        case rekordbox_anlz_t::MOOD_LOW_PHRASE_VERSE_1:
        case rekordbox_anlz_t::MOOD_LOW_PHRASE_VERSE_1B:
        case rekordbox_anlz_t::MOOD_LOW_PHRASE_VERSE_1C:
            *pKind = RekordboxPhrase::Kind::Verse;
            *pNumber = 1;
            return true;
        case rekordbox_anlz_t::MOOD_LOW_PHRASE_VERSE_2:
        case rekordbox_anlz_t::MOOD_LOW_PHRASE_VERSE_2B:
        case rekordbox_anlz_t::MOOD_LOW_PHRASE_VERSE_2C:
            *pKind = RekordboxPhrase::Kind::Verse;
            *pNumber = 2;
            return true;
        case rekordbox_anlz_t::MOOD_LOW_PHRASE_BRIDGE:
            *pKind = RekordboxPhrase::Kind::Bridge;
            return true;
        case rekordbox_anlz_t::MOOD_LOW_PHRASE_CHORUS:
            *pKind = RekordboxPhrase::Kind::Chorus;
            return true;
        case rekordbox_anlz_t::MOOD_LOW_PHRASE_OUTRO:
            *pKind = RekordboxPhrase::Kind::Outro;
            return true;
        default:
            return false;
        }
    default:
        // Mid, and a mood we do not know (rekordbox_anlz.ksy reads it as mid)
        switch (id) {
        case rekordbox_anlz_t::MOOD_MID_PHRASE_INTRO:
            *pKind = RekordboxPhrase::Kind::Intro;
            return true;
        case rekordbox_anlz_t::MOOD_MID_PHRASE_VERSE_1:
        case rekordbox_anlz_t::MOOD_MID_PHRASE_VERSE_2:
        case rekordbox_anlz_t::MOOD_MID_PHRASE_VERSE_3:
        case rekordbox_anlz_t::MOOD_MID_PHRASE_VERSE_4:
        case rekordbox_anlz_t::MOOD_MID_PHRASE_VERSE_5:
        case rekordbox_anlz_t::MOOD_MID_PHRASE_VERSE_6:
            *pKind = RekordboxPhrase::Kind::Verse;
            *pNumber = id - rekordbox_anlz_t::MOOD_MID_PHRASE_VERSE_1 + 1;
            return true;
        case rekordbox_anlz_t::MOOD_MID_PHRASE_BRIDGE:
            *pKind = RekordboxPhrase::Kind::Bridge;
            return true;
        case rekordbox_anlz_t::MOOD_MID_PHRASE_CHORUS:
            *pKind = RekordboxPhrase::Kind::Chorus;
            return true;
        case rekordbox_anlz_t::MOOD_MID_PHRASE_OUTRO:
            *pKind = RekordboxPhrase::Kind::Outro;
            return true;
        default:
            return false;
        }
    }
}

/// The beat grid of the .DAT file as the time in ms of each beat
std::vector<double> readBeatTimesMs(const QString& datPath) {
    std::vector<double> times;
    std::string data;
    if (!readAnlzFile(datPath, &data)) {
        return times;
    }
    kaitai::kstream ks(data);
    rekordbox_anlz_t anlz(&ks);
    for (const auto& section : *anlz.sections()) {
        if (section->fourcc() != rekordbox_anlz_t::SECTION_TAGS_BEAT_GRID) {
            continue;
        }
        auto* pBeatGrid = static_cast<rekordbox_anlz_t::beat_grid_tag_t*>(section->body());
        times.reserve(pBeatGrid->beats()->size());
        for (const auto& beat : *pBeatGrid->beats()) {
            times.push_back(static_cast<double>(beat->time()));
        }
        break;
    }
    return times;
}

/// Time in ms of beat number `beat` (the first beat of the grid is beat 1);
/// past the end of the grid the grid is continued at its average tempo
double beatTimeMs(const std::vector<double>& times, int beat) {
    const int index = std::max(beat - 1, 0);
    const int count = static_cast<int>(times.size());
    if (index < count) {
        return times[index];
    }
    const double interval = count > 1 ? (times.back() - times.front()) / (count - 1) : 0.0;
    return times.back() + (index - (count - 1)) * interval;
}

QList<RekordboxPhrase> readRekordboxPhrasesImpl(const QString& anlzPath) {
    QList<RekordboxPhrase> phrases;
    if (anlzPath.size() < 4) {
        return phrases;
    }
    // The phrases (PSSI) are in the .EXT file next to the .DAT one
    QString extPath = anlzPath.left(anlzPath.size() - 3) + QStringLiteral("EXT");
    if (!QFile::exists(extPath)) {
        extPath = anlzPath.left(anlzPath.size() - 3) + QStringLiteral("ext");
    }
    std::string extData;
    if (!readAnlzFile(extPath, &extData)) {
        return phrases;
    }
    kaitai::kstream ks(extData);
    rekordbox_anlz_t anlz(&ks);
    for (const auto& section : *anlz.sections()) {
        if (section->fourcc() != rekordbox_anlz_t::SECTION_TAGS_SONG_STRUCTURE) {
            continue;
        }
        auto* pTag = static_cast<rekordbox_anlz_t::song_structure_tag_t*>(section->body());
        auto* pBody = pTag->body();
        if (!pBody) {
            break;
        }
        const std::vector<double> beatTimes = readBeatTimesMs(anlzPath);
        if (beatTimes.empty()) {
            // No grid to turn beat numbers into time
            break;
        }
        const auto& entries = *pBody->entries();
        const rekordbox_anlz_t::track_mood_t mood = pBody->mood();
        for (size_t i = 0; i < entries.size(); ++i) {
            const auto& pEntry = entries[i];
            int id = 0;
            // The kind is a phrase_high/mid/low object chosen by the mood
            switch (mood) {
            case rekordbox_anlz_t::TRACK_MOOD_HIGH:
                id = static_cast<int>(static_cast<rekordbox_anlz_t::phrase_high_t*>(pEntry->kind())->id());
                break;
            case rekordbox_anlz_t::TRACK_MOOD_LOW:
                id = static_cast<int>(static_cast<rekordbox_anlz_t::phrase_low_t*>(pEntry->kind())->id());
                break;
            default:
                id = static_cast<int>(static_cast<rekordbox_anlz_t::phrase_mid_t*>(pEntry->kind())->id());
                break;
            }
            RekordboxPhrase phrase;
            if (!phraseKind(mood, id, &phrase.kind, &phrase.number)) {
                continue;
            }
            phrase.mood = static_cast<int>(mood);
            phrase.startSec = beatTimeMs(beatTimes, pEntry->beat()) / 1000.0;
            const int endBeat = i + 1 < entries.size() ? entries[i + 1]->beat() : pBody->end_beat();
            phrase.endSec = endBeat > pEntry->beat() ? beatTimeMs(beatTimes, endBeat) / 1000.0 : 0.0;
            phrases.append(phrase);
        }
        break;
    }
    return phrases;
}

} // anonymous namespace

QList<RekordboxPhrase> readRekordboxPhrases(const QString& anlzPath) {
    // The parser throws on a damaged or truncated file (and a drive that was
    // pulled out mid-read looks like one): nothing may escape a worker thread
    try {
        return readRekordboxPhrasesImpl(anlzPath);
    } catch (const std::exception& e) {
        qWarning() << "Rekordbox: cannot read the phrases of" << anlzPath << ":" << e.what();
    } catch (...) {
        qWarning() << "Rekordbox: cannot read the phrases of" << anlzPath;
    }
    return {};
}

QString RekordboxFeature::analyzePathForLocation(const QString& location) const {
    if (location.isEmpty()) {
        return QString();
    }
    QSqlQuery query(m_pTrackCollection->database());
    query.prepare("SELECT analyze_path FROM " + kRekordboxLibraryTable +
            " WHERE location=:location");
    query.bindValue(":location", location);
    if (!query.exec()) {
        LOG_FAILED_QUERY(query) << "location:" << location;
        return QString();
    }
    if (query.next()) {
        return query.value(0).toString();
    }
    return QString();
}

RekordboxPlaylistModel::RekordboxPlaylistModel(QObject* parent,
        TrackCollectionManager* trackCollectionManager,
        QSharedPointer<BaseTrackCache> trackSource)
        : BaseExternalPlaylistModel(parent,
                  trackCollectionManager,
                  "mixxx.db.model.rekordbox.playlistmodel",
                  kRekordboxPlaylistsTable,
                  kRekordboxPlaylistTracksTable,
                  trackSource) {
}

void RekordboxPlaylistModel::initSortColumnMapping() {
    // Add a bijective mapping between the SortColumnIds and column indices
    for (int i = 0; i < static_cast<int>(TrackModel::SortColumnId::IdMax); ++i) {
        m_columnIndexBySortColumnId[i] = -1;
    }

    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Artist)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_ARTIST);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Title)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_TITLE);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Album)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_ALBUM);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::AlbumArtist)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_ALBUMARTIST);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Year)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_YEAR);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Genre)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_GENRE);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Composer)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_COMPOSER);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Grouping)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_GROUPING);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::TrackNumber)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_TRACKNUMBER);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::FileType)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_FILETYPE);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::NativeLocation)] =
            fieldIndex(ColumnCache::COLUMN_TRACKLOCATIONSTABLE_LOCATION);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Comment)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_COMMENT);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Duration)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_DURATION);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::BitRate)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_BITRATE);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Bpm)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_BPM);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::ReplayGain)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_REPLAYGAIN);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::DateTimeAdded)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_DATETIMEADDED);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::TimesPlayed)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_TIMESPLAYED);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::LastPlayedAt)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_LAST_PLAYED_AT);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Rating)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_RATING);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Key)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_KEY);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Preview)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_PREVIEW);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Color)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_COLOR);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::CoverArt)] =
            fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_COVERART);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::Position)] =
            fieldIndex(ColumnCache::COLUMN_PLAYLISTTRACKSTABLE_POSITION);
    m_columnIndexBySortColumnId[static_cast<int>(
            TrackModel::SortColumnId::PlaylistDateTimeAdded)] =
            fieldIndex(ColumnCache::COLUMN_PLAYLISTTRACKSTABLE_DATETIMEADDED);

    m_sortColumnIdByColumnIndex.clear();
    for (int i = static_cast<int>(TrackModel::SortColumnId::IdMin);
            i < static_cast<int>(TrackModel::SortColumnId::IdMax);
            ++i) {
        TrackModel::SortColumnId sortColumn = static_cast<TrackModel::SortColumnId>(i);
        m_sortColumnIdByColumnIndex.insert(
                m_columnIndexBySortColumnId[static_cast<int>(sortColumn)],
                sortColumn);
    }
}

QString RekordboxPlaylistModel::preparedStamp(const QModelIndex& index) const {
    const QString location = getFieldVariant(
            index, ColumnCache::COLUMN_TRACKLOCATIONSTABLE_LOCATION)
                                     .toString();
    const QFileInfo audio(location);
    if (location.isEmpty() || !audio.exists()) {
        return QString();
    }
    const QString anlzPath =
            getFieldVariant(index, ColumnCache::COLUMN_REKORDBOX_ANALYZE_PATH).toString();
    const auto part = [](const QString& path) {
        const QFileInfo info(path);
        return info.exists()
                ? QStringLiteral("%1:%2").arg(info.size()).arg(info.lastModified().toSecsSinceEpoch())
                : QStringLiteral("-");
    };
    // Also the timing table (beatsSubversion changes with it) and the key and the
    // color of the export, which are set on the track when it is imported
    return QStringLiteral("v1|%1|%2|%3|%4|%5|%6|%7")
            .arg(mixxx::rekordboxconstants::beatsSubversion,
                    part(location),
                    part(anlzPath),
                    part(anlzPath.left(anlzPath.length() - 3) + QStringLiteral("EXT")),
                    getFieldVariant(index, ColumnCache::COLUMN_LIBRARYTABLE_KEY).toString(),
                    getFieldVariant(index, ColumnCache::COLUMN_LIBRARYTABLE_COLOR).toString(),
                    QString::number(audio.size()));
}

TrackPointer RekordboxPlaylistModel::getTrack(const QModelIndex& index) const {
    qDebug() << "RekordboxTrackModel::getTrack";

    if (getFieldVariant(index, ColumnCache::COLUMN_REKORDBOX_ANALYZE_PATH)
                    .toString()
                    .isEmpty()) {
        // A file of a drive without rekordbox export: an ordinary track,
        // with the data of its tags (the base class would overwrite them with
        // the columns of the list) and analyzed like any other
        const QString location = getTrackLocation(index);
        if (location.isEmpty()) {
            return TrackPointer();
        }
        return m_pTrackCollectionManager->getOrAddTrack(TrackRef::fromFilePath(location));
    }

    TrackPointer track = BaseExternalPlaylistModel::getTrack(index);
    QString location = getFieldVariant(
            index, ColumnCache::COLUMN_TRACKLOCATIONSTABLE_LOCATION)
                               .toString();

    if (!QFile(location).exists()) {
        return track;
    }

    // The following code accounts for timing offsets required to
    // correctly align timing information (cue points, loops, beatgrids)
    // exported from Rekordbox. This is caused by different MP3
    // decoders treating MP3s encoded in a variety of different cases
    // differently. The mp3guessenc library is used to determine which
    // case the MP3 is classified in. See the following PR for more
    // detailed information:
    // https://github.com/mixxxdj/mixxx/pull/2119

    int timingOffset = 0;

    if (location.endsWith(".mp3", Qt::CaseInsensitive)) {
        int timingShiftCase = mp3guessenc_timing_shift_case(location.toStdString().c_str());

        qDebug() << "Timing shift case:" << timingShiftCase << "for MP3 file:" << location;

        switch (timingShiftCase) {
#ifdef __COREAUDIO__
        case EXIT_CODE_CASE_A:
            timingOffset = 12;
            break;
        case EXIT_CODE_CASE_B:
            timingOffset = 13;
            break;
        case EXIT_CODE_CASE_C:
            timingOffset = 26;
            break;
        case EXIT_CODE_CASE_D:
            timingOffset = 50;
            break;
#elif defined(__MAD__)
        // Measured on Android (2026-11-16, 125 tracks of a rekordbox USB
        // drive, onsets folded around every beat as in AnalyzerGridAlign;
        // median of the ideal offset per case): A 5 ms (8 tracks), B 3 ms
        // (109), D 29 ms (8). B and D are the upstream values + ~3 ms (likely
        // the bias of the onset measure), upstream A (26 ms) put the kicks
        // ~22 ms after the lines -> A 4 ms. A former -22 ms for cases A-C
        // (based on the gapless FFmpeg timing) was wrong.
        // AnalyzerGridAlign then measures each track and moves its grid:
        // when changing this table, change the version in
        // rekordboxconstants.h.
        case EXIT_CODE_CASE_A:
            timingOffset = 4;
            break;
        case EXIT_CODE_CASE_D:
            timingOffset = 26;
            break;
#elif defined(__FFMPEG__)
        case EXIT_CODE_CASE_D:
            timingOffset = 26;
            break;
#endif
        }
    }

#ifdef __COREAUDIO__
    if (location.toLower().endsWith(".m4a")) {
        timingOffset = 48;
    }
#endif

    mixxx::audio::SampleRate sampleRate = track->getSampleRate();

    QString anlzPath =
            getFieldVariant(index, ColumnCache::COLUMN_REKORDBOX_ANALYZE_PATH)
                    .toString();
    QString anlzPathExt = anlzPath.left(anlzPath.length() - 3) + "EXT";

    // The grid measured against the audio by AnalyzerGridAlign is kept: the
    // shift it found is in the sub-version and moves the cues too, as the
    // rekordbox cues were placed on the rekordbox grid
    QString beatsSubversion = mixxx::rekordboxconstants::beatsSubversion;
    double alignmentShiftMs = 0.0;
    if (const auto pCurrentBeats = track->getBeats()) {
        const QString currentSubversion = pCurrentBeats->getSubVersion();
        if (mixxx::rekordboxconstants::isMeasured(currentSubversion)) {
            beatsSubversion = currentSubversion;
            alignmentShiftMs = mixxx::rekordboxconstants::alignmentShiftMs(currentSubversion);
        }
    }
    const double totalOffset = timingOffset - alignmentShiftMs;

    if (QFile(anlzPathExt).exists()) {
        // Beatgrids appear to be only correct in legacy ANLZ file
        readAnalyze(track, sampleRate, totalOffset, beatsSubversion, true, anlzPath);
        readAnalyze(track, sampleRate, totalOffset, beatsSubversion, false, anlzPathExt);
    } else {
        readAnalyze(track, sampleRate, totalOffset, beatsSubversion, false, anlzPath);
    }

    // Assume that the key of the file the has been analyzed in Recordbox is correct
    // and prevent the AnalyzerKey from re-analyzing.
    // Form 5.4.3 Key format depends on the preferences option:
    // Classic: Abm,B,Ebm,F#,Bbm,Db,Fm,Ab,…,F#m,A,Dbm,E
    // Alphanumeric (Camelot): 1A,1B,2A,2B,3A,3B,4A,4B,…,11A,11B,12A,12B
    // Not reckognized: 1m, 01A
    // Earlier versions allow any format
    // Decision: We normalize the KeyText here to not write garbage to the
    // file metadata and it is unlikely to loose extra info.
    track->setKeys(KeyFactory::makeBasicKeysNormalized(
            getFieldVariant(index, ColumnCache::COLUMN_LIBRARYTABLE_KEY).toString(),
            mixxx::track::io::key::USER));

    track->setColor(mixxx::RgbColor::fromQVariant(
            getFieldVariant(index, ColumnCache::COLUMN_LIBRARYTABLE_COLOR)));

    return track;
}

bool RekordboxPlaylistModel::isColumnHiddenByDefault(int column) {
    if (column == fieldIndex(ColumnCache::COLUMN_LIBRARYTABLE_BITRATE)) {
        return true;
    }
    return BaseSqlTableModel::isColumnHiddenByDefault(column);
}

bool RekordboxPlaylistModel::isColumnInternal(int column) {
    return column == fieldIndex(ColumnCache::COLUMN_REKORDBOX_ANALYZE_PATH) ||
            BaseExternalPlaylistModel::isColumnInternal(column);
}

RekordboxFeature::RekordboxFeature(
        Library* pLibrary,
        UserSettingsPointer pConfig)
        : BaseExternalLibraryFeature(pLibrary, pConfig, QStringLiteral("rekordbox")),
          m_pSidebarModel(make_parented<TreeItemModel>(this)) {
    s_pInstance = this;
    QString tableName = kRekordboxLibraryTable;
    QString idColumn = LIBRARYTABLE_ID;
    QStringList columns = {
            LIBRARYTABLE_ID,
            LIBRARYTABLE_ARTIST,
            LIBRARYTABLE_TITLE,
            LIBRARYTABLE_ALBUM,
            LIBRARYTABLE_YEAR,
            LIBRARYTABLE_GENRE,
            LIBRARYTABLE_TRACKNUMBER,
            TRACKLOCATIONSTABLE_LOCATION,
            LIBRARYTABLE_COMMENT,
            LIBRARYTABLE_RATING,
            LIBRARYTABLE_DURATION,
            LIBRARYTABLE_BITRATE,
            LIBRARYTABLE_BPM,
            LIBRARYTABLE_KEY,
            LIBRARYTABLE_COLOR,
            REKORDBOX_ANALYZE_PATH};

    const QStringList searchColumns = {
            LIBRARYTABLE_ARTIST,
            LIBRARYTABLE_TITLE,
            LIBRARYTABLE_ALBUM,
            LIBRARYTABLE_GENRE,
            LIBRARYTABLE_TRACKNUMBER,
            TRACKLOCATIONSTABLE_LOCATION,
            LIBRARYTABLE_COMMENT};

    m_trackSource = QSharedPointer<BaseTrackCache>::create(
            m_pTrackCollection,
            tableName,
            std::move(idColumn),
            std::move(columns),
            std::move(searchColumns),
            false);
    m_pRekordboxPlaylistModel = make_parented<RekordboxPlaylistModel>(
            this, pLibrary->trackCollectionManager(), m_trackSource);
    m_pPreanalysisModel = make_parented<RekordboxPlaylistModel>(
            this, pLibrary->trackCollectionManager(), m_trackSource);
    m_preanalysisTimer.setSingleShot(true);
    connect(&m_preanalysisTimer,
            &QTimer::timeout,
            this,
            &RekordboxFeature::preanalyzeNextBatch);
    m_stampTimer.setSingleShot(true);
    connect(&m_stampTimer, &QTimer::timeout, this, &RekordboxFeature::stampPreparedTracks);
    m_exportPool.setMaxThreadCount(1);
    m_exportTimer.setSingleShot(true);
    connect(&m_exportTimer,
            &QTimer::timeout,
            this,
            &RekordboxFeature::exportNextAnalyses);
    connect(pLibrary,
            &Library::onTrackAnalyzerProgress,
            this,
            &RekordboxFeature::onTrackAnalyzerProgress);
    connect(pLibrary->trackCollectionManager()->internalCollection(),
            &TrackCollection::tracksChanged,
            this,
            &RekordboxFeature::onTracksChanged);

    m_title = tr("Rekordbox");

    QSqlDatabase database = m_pTrackCollection->database();
    ScopedTransaction transaction(database);
    // Drop any leftover temporary Rekordbox database tables if they exist
    dropTable(database, kRekordboxPlaylistTracksTable);
    dropTable(database, kRekordboxPlaylistsTable);
    dropTable(database, kRekordboxLibraryTable);

    // Create new temporary Rekordbox database tables
    createLibraryTable(database, kRekordboxLibraryTable);
    createPlaylistsTable(database, kRekordboxPlaylistsTable);
    createPlaylistTracksTable(database, kRekordboxPlaylistTracksTable);
    transaction.commit();

    connect(&m_devicesFutureWatcher,
            &QFutureWatcher<QList<TreeItem*>>::finished,
            this,
            &RekordboxFeature::onRekordboxDevicesFound);
    connect(&m_tracksFutureWatcher,
            &QFutureWatcher<QString>::finished,
            this,
            &RekordboxFeature::onTracksFound);
    // initialize the model
    m_pSidebarModel->setRootItem(TreeItem::newRoot(this));
#ifdef __ANDROID__
    // A drive that appears is read and analyzed right away, without opening
    // the Rekordbox entry: first scan shortly after start, then every 5 s
    connect(&m_autoScanTimer, &QTimer::timeout, this, &RekordboxFeature::autoScanDevices);
    m_autoScanTimer.start(5000);
    // The start screen covers this: no need to wait for the interface to settle
    QTimer::singleShot(400, this, &RekordboxFeature::autoScanDevices);
#endif
}

void RekordboxFeature::autoScanDevices() {
    // A volume (USB stick, SD card) that came or went, rekordbox or not: the
    // tracks on it are there or not (the library lists leave out the missing ones)
    m_volumesVerified = false;
    {
        QStringList volumes;
        for (const QStorageInfo& volume : QStorageInfo::mountedVolumes()) {
            if (volume.isValid() && volume.isReady()) {
                volumes << volume.rootPath();
            }
        }
        volumes.sort();
        if (m_volumes != volumes) {
            const bool first = m_volumes.isEmpty();
            m_volumes = volumes;
            if (!first) {
                if (auto* pAvailability = TrackAvailability::instance()) {
                    pAvailability->verify();
                    m_volumesVerified = true;
                }
            }
        }
    }
    if (m_devicesFuture.isRunning() || m_tracksFuture.isRunning()) {
        return;
    }
    m_autoScan = true;
    m_devicesFuture = QtConcurrent::run(findRekordboxDevices);
    m_devicesFutureWatcher.setFuture(m_devicesFuture);
}

void RekordboxFeature::loadDevice(
        TreeItem* item, const QString& label, const QString& path) {
    m_loadTimer.start();
    m_tracksFuture = QtConcurrent::run(parseDeviceDB,
            static_cast<Library*>(parent())->dbConnectionPool(),
            item,
            label,
            path);
    m_tracksFutureWatcher.setFuture(m_tracksFuture);
    setBusyText(tr("Loading USB drive…"));
}

RekordboxFeature::~RekordboxFeature() {
    if (s_pInstance == this) {
        s_pInstance = nullptr;
    }
    m_devicesFuture.waitForFinished();
    m_tracksFuture.waitForFinished();

    // Drop temporary Rekordbox database tables on shutdown
    QSqlDatabase database = m_pTrackCollection->database();
    ScopedTransaction transaction(database);
    dropTable(database, kRekordboxPlaylistTracksTable);
    dropTable(database, kRekordboxPlaylistsTable);
    dropTable(database, kRekordboxLibraryTable);
    transaction.commit();
}

void RekordboxFeature::bindLibraryWidget(WLibrary* pLibraryWidget,
        KeyboardEventFilter* keyboard) {
    Q_UNUSED(keyboard);
    parented_ptr<WLibraryTextBrowser> pEdit = make_parented<WLibraryTextBrowser>(pLibraryWidget);
    pEdit->setHtml(formatRootViewHtml());
    pEdit->setOpenLinks(false);
    connect(pEdit, &WLibraryTextBrowser::anchorClicked, this, &RekordboxFeature::htmlLinkClicked);
    pLibraryWidget->registerView("REKORDBOXHOME", pEdit);
}

void RekordboxFeature::htmlLinkClicked(const QUrl& link) {
    if (QString(link.path()) == "refresh") {
        activate();
    } else {
        qDebug() << "Unknown link clicked" << link;
    }
}

std::unique_ptr<BaseSqlTableModel>
RekordboxFeature::createPlaylistModelForPlaylist(const QVariant& data) {
    VERIFY_OR_DEBUG_ASSERT(data.canConvert<QVariantList>()) {
        return {};
    }
    QVariantList playlists = data.toList();
    VERIFY_OR_DEBUG_ASSERT(playlists.size() > 0) {
        return {};
    }
    auto pModel = std::make_unique<RekordboxPlaylistModel>(
            this, m_pLibrary->trackCollectionManager(), m_trackSource);
    pModel->setPlaylist(playlists.at(0).toString());
    return pModel;
}

QVariant RekordboxFeature::title() {
    return m_title;
}

bool RekordboxFeature::isSupported() {
    return true;
}

TreeItemModel* RekordboxFeature::sidebarModel() const {
    return m_pSidebarModel;
}

QString RekordboxFeature::formatRootViewHtml() const {
    QString title = tr("Rekordbox");
    QString summary = tr(
            "Reads databases exported for Pioneer CDJ / XDJ players using "
            "the Rekordbox Export mode.<br/>"
            "Rekordbox can only export to USB or SD devices with a FAT or "
            "HFS file system.<br/>"
            "Mixxx can read a database from any device that contains the "
            "database folders (<tt>PIONEER</tt> and <tt>Contents</tt>).<br/>"
            "Not supported are Rekordbox databases that have been moved to "
            "an external device via<br/>"
            "<i>Preferences > Advanced > Database management</i>.<br/>"
            "<br/>"
            "The following data is read:");

    QStringList items;

    items
            << tr("Folders")
            << tr("Playlists")
            << tr("Beatgrids")
            << tr("Hot cues")
            << tr("Memory cues")
            << tr("Loops (only the first loop is currently usable in Mixxx)");

    QString html;
    QString refreshLink = tr("Check for attached Rekordbox USB / SD devices (refresh)");
    html.append(QString("<h2>%1</h2>").arg(title));
    html.append(QString("<p>%1</p>").arg(summary));
    html.append(QString("<ul>"));
    for (const auto& item : std::as_const(items)) {
        html.append(QString("<li>%1</li>").arg(item));
    }
    html.append(QString("</ul>"));

    //Colorize links in lighter blue, instead of QT default dark blue.
    //Links are still different from regular text, but readable on dark/light backgrounds.
    //https://github.com/mixxxdj/mixxx/issues/9103
    html.append(QString("<a style=\"color:#0496FF;\" href=\"refresh\">%1</a>")
                        .arg(refreshLink));
    return html;
}

void RekordboxFeature::refreshLibraryModels() {
}

void RekordboxFeature::activate() {
    qDebug() << "RekordboxFeature::activate()";

    if (m_devicesFuture.isRunning() || m_tracksFuture.isRunning()) {
        // A drive is being read (its thread adds the playlists to the tree) or looked
        // for: a new search now could take that drive out of the tree under it. The
        // automatic search goes on by itself afterwards
        emit enableCoverArtDisplay(true);
        emit switchToView("REKORDBOXHOME");
        emit disableSearch();
        return;
    }

    // Let a worker thread do the XML parsing
    m_devicesFuture = QtConcurrent::run(findRekordboxDevices);
    m_devicesFutureWatcher.setFuture(m_devicesFuture);
    m_title = tr("(loading) Rekordbox");
    //calls a slot in the sidebar model such that 'Rekordbox (isLoading)' is displayed.
    emit featureIsLoading(this, true);

    emit enableCoverArtDisplay(true);
    emit switchToView("REKORDBOXHOME");
    emit disableSearch();
}

void RekordboxFeature::activateChild(const QModelIndex& index) {
    if (!index.isValid()) {
        return;
    }

    //access underlying TreeItem object
    TreeItem* item = static_cast<TreeItem*>(index.internalPointer());
    if (!(item && item->getData().isValid())) {
        return;
    }

    // TreeItem list data holds 2 values in a QList and have different meanings.
    // If the 2nd QList element IS_RECORDBOX_DEVICE, the 1st element is the
    // filesystem device path, and the parseDeviceDB concurrent thread to parse
    // the Rekcordbox database is initiated. If the 2nd element is
    // IS_NOT_RECORDBOX_DEVICE, the 1st element is the playlist path and it is
    // activated.
    QList<QVariant> data = item->getData().toList();
    QString playlist = data[0].toString();
    bool doParseDeviceDB = data[1].toString() == IS_RECORDBOX_DEVICE;

    qDebug() << "RekordboxFeature::activateChild " << item->getLabel()
             << " playlist: " << playlist << " doParseDeviceDB: " << doParseDeviceDB;

    if (doParseDeviceDB) {
        qDebug() << "Parse Rekordbox Device DB: " << playlist;

        if (m_devicesFuture.isRunning() || m_tracksFuture.isRunning()) {
            // One drive at a time; this one is still to be read (its data stay as they
            // are): the automatic search reads it next, or another tap
            qInfo() << "Another drive is being read, not now:" << playlist;
            return;
        }

        // Let a worker thread do the XML parsing
        m_backgroundLoad = false;
        loadDevice(item, item->getLabel(), playlist);

        // This device is now a playlist element, future activations should treat is
        // as such
        data[1] = QVariant(IS_NOT_RECORDBOX_DEVICE);
        item->setData(QVariant(data));
    } else {
        qDebug() << "Activate Rekordbox Playlist: " << playlist;
        m_pRekordboxPlaylistModel->setPlaylist(playlist);
        emit showTrackModel(m_pRekordboxPlaylistModel);
    }
}

void RekordboxFeature::onRekordboxDevicesFound() {
    // The start is over only when this slot has finished (it can start a load)
    m_startupHold = true;
    bool devicesChanged = false;
    const auto finishScan = qScopeGuard([this, &devicesChanged]() {
        m_scansDone++;
        m_startupHold = false;
        const bool verified = std::exchange(m_volumesVerified, false);
        if (devicesChanged && !verified) {
            // A drive came or went: its tracks are there or not (one stat for each track
            // of the library: not twice when autoScanDevices() has just asked for it)
            if (auto* pAvailability = TrackAvailability::instance()) {
                pAvailability->verify();
            }
        }
        updateStartupBusy();
    });
    const QList<TreeItem*> result = m_devicesFuture.result();
    auto foundDevices = std::vector<std::unique_ptr<TreeItem>>(result.cbegin(), result.cend());

    clearLastRightClickedIndex();

    TreeItem* root = m_pSidebarModel->getRootItem();
    QSqlDatabase database = m_pTrackCollection->database();

    if (foundDevices.size() == 0) {
        // No Rekordbox devices found
        ScopedTransaction transaction(database);

        dropTable(database, kRekordboxPlaylistTracksTable);
        dropTable(database, kRekordboxPlaylistsTable);
        dropTable(database, kRekordboxLibraryTable);

        // Create new temporary Rekordbox database tables
        createLibraryTable(database, kRekordboxLibraryTable);
        createPlaylistsTable(database, kRekordboxPlaylistsTable);
        createPlaylistTracksTable(database, kRekordboxPlaylistTracksTable);

        transaction.commit();

        if (root->childRows() > 0) {
            // Devices have since been unmounted
            devicesChanged = true;
            m_pSidebarModel->removeRows(0, root->childRows());
        }
    } else {
        // Drives imported with "Import USB drive" (label "... (USB)") live in
        // their own group node, separate from the drives plugged in.
        const QString importedGroupLabel = tr("Imported USB");
        const auto isImportedLabel = [](const QString& label) {
            return label.endsWith(QStringLiteral(" (USB)"));
        };
        const auto findGroupRow = [&]() {
            for (int i = 0; i < root->childRows(); i++) {
                if (!root->child(i)->getData().isValid()) {
                    return i;
                }
            }
            return -1;
        };
        const auto labelFound = [&](const QString& label) {
            for (const auto& pDeviceFound : foundDevices) {
                if (pDeviceFound->getLabel() == label) {
                    return true;
                }
            }
            return false;
        };
        const auto labelShown = [&](const QString& label) {
            for (int i = 0; i < root->childRows(); i++) {
                TreeItem* child = root->child(i);
                if (child->getLabel() == label && child->getData().isValid()) {
                    return true;
                }
                if (!child->getData().isValid()) {
                    for (int j = 0; j < child->childRows(); j++) {
                        if (child->child(j)->getLabel() == label) {
                            return true;
                        }
                    }
                }
            }
            return false;
        };

        // Drives that were unmounted since: remove them
        for (int deviceIndex = root->childRows() - 1; deviceIndex >= 0; deviceIndex--) {
            TreeItem* child = root->child(deviceIndex);
            if (!child->getData().isValid()) {
                const QModelIndex groupIndex = m_pSidebarModel->index(deviceIndex, 0);
                for (int j = child->childRows() - 1; j >= 0; j--) {
                    TreeItem* imported = child->child(j);
                    if (!labelFound(imported->getLabel())) {
                        devicesChanged = true;
                        clearDeviceTables(database, imported);
                        m_pSidebarModel->removeRows(j, 1, groupIndex);
                    }
                }
                if (child->childRows() == 0) {
                    m_pSidebarModel->removeRows(deviceIndex, 1);
                }
            } else if (!labelFound(child->getLabel())) {
                devicesChanged = true;
                clearDeviceTables(database, child);
                m_pSidebarModel->removeRows(deviceIndex, 1);
            }
        }

        std::vector<std::unique_ptr<TreeItem>> childrenToAdd;
        std::vector<std::unique_ptr<TreeItem>> importedToAdd;

        for (auto&& pDeviceFound : foundDevices) {
            if (labelShown(pDeviceFound->getLabel())) {
                // Already in the TreeModel, don't add or parse it again
                continue;
            }
            if (isImportedLabel(pDeviceFound->getLabel())) {
                importedToAdd.push_back(std::move(pDeviceFound));
            } else {
                childrenToAdd.push_back(std::move(pDeviceFound));
            }
        }

        if (!childrenToAdd.empty()) {
            devicesChanged = true;
            m_pSidebarModel->insertTreeItemRows(std::move(childrenToAdd), 0);
        }
        if (!importedToAdd.empty()) {
            devicesChanged = true;
            int groupRow = findGroupRow();
            if (groupRow < 0) {
                std::vector<std::unique_ptr<TreeItem>> group;
                group.push_back(std::make_unique<TreeItem>(importedGroupLabel, QVariant()));
                m_pSidebarModel->insertTreeItemRows(std::move(group), root->childRows());
                groupRow = findGroupRow();
            }
            if (groupRow >= 0) {
                m_pSidebarModel->insertTreeItemRows(std::move(importedToAdd),
                        0,
                        m_pSidebarModel->index(groupRow, 0));
            }
        }
    }

    // calls a slot in the sidebarmodel such that 'isLoading' is removed from the feature title.
    m_title = tr("Rekordbox");
    emit featureLoadingFinished(this);

    // Background scan: start reading any drive not loaded yet
    if (m_autoScan) {
        m_autoScan = false;
        QList<TreeItem*> allDevices;
        for (int i = 0; i < root->childRows(); i++) {
            TreeItem* top = root->child(i);
            if (top->getData().isValid()) {
                allDevices << top;
            } else {
                for (int j = 0; j < top->childRows(); j++) {
                    allDevices << top->child(j);
                }
            }
        }
        for (TreeItem* child : std::as_const(allDevices)) {
            if (m_tracksFuture.isRunning()) {
                break;
            }
            const QList<QVariant> data = child->getData().toList();
            if (data.size() < 2 || data[1].toString() != IS_RECORDBOX_DEVICE) {
                continue;
            }
            qInfo() << "Rekordbox drive found:" << child->getLabel()
                    << "- loading and analyzing in background";
            QList<QVariant> updated = data;
            updated[1] = QVariant(IS_NOT_RECORDBOX_DEVICE);
            child->setData(QVariant(updated));
            m_backgroundLoad = true;
            loadDevice(child, child->getLabel(), data[0].toString());
        }
    }
}

void RekordboxFeature::setBusyText(const QString& text) {
    if (text == m_busyText) {
        return;
    }
    m_busyText = text;
    emit busyTextChanged(text);
    updateStartupBusy();
}

bool RekordboxFeature::hasUnloadedDevice() const {
    TreeItem* root = m_pSidebarModel->getRootItem();
    if (root == nullptr) {
        return false;
    }
    const auto isPending = [](TreeItem* item) {
        const QList<QVariant> data = item->getData().toList();
        return data.size() >= 2 && data[1].toString() == IS_RECORDBOX_DEVICE;
    };
    for (int i = 0; i < root->childRows(); i++) {
        TreeItem* top = root->child(i);
        if (top->getData().isValid()) {
            if (isPending(top)) {
                return true;
            }
        } else {
            for (int j = 0; j < top->childRows(); j++) {
                if (isPending(top->child(j))) {
                    return true;
                }
            }
        }
    }
    return false;
}

void RekordboxFeature::updateStartupBusy() {
    if (!m_startupBusy || m_startupHold) {
        return;
    }
    const bool pending = m_scansDone == 0 || m_devicesFuture.isRunning() ||
            m_tracksFuture.isRunning() || !m_busyText.isEmpty() ||
            m_preanalysisTimer.isActive() || hasUnloadedDevice();
    if (!pending) {
        m_startupBusy = false;
        qInfo() << "Rekordbox: the drives found at the start are ready";
        emit startupBusyChanged(false);
    }
}

void RekordboxFeature::onTracksFound() {
    qDebug() << "onTracksFound";
    // The drive is read; what follows (the models, the preparation) belongs to the start
    m_startupHold = true;
    const auto finishLoad = qScopeGuard([this]() {
        m_startupHold = false;
        updateStartupBusy();
        // Another drive is waiting: do not wait for the next timer tick
        if (hasUnloadedDevice()) {
            QTimer::singleShot(200, this, &RekordboxFeature::autoScanDevices);
        }
    });
    m_pSidebarModel->triggerRepaint();

    QString devicePlaylist;
    try {
        devicePlaylist = m_tracksFuture.result();
    } catch (const std::exception& e) {
        qWarning() << "Failed to load Rekordbox database:" << e.what();
        m_backgroundLoad = false;
        setBusyText(QString());
        return;
    } catch (...) {
        qWarning() << "Failed to load Rekordbox database";
        m_backgroundLoad = false;
        setBusyText(QString());
        return;
    }
    setBusyText(QString());
    if (devicePlaylist.isEmpty()) {
        // Not read (e.g. the drive was unplugged while it was read)
        m_backgroundLoad = false;
        return;
    }

    const qint64 listMs = m_loadTimer.elapsed();
    qDebug() << "Show Rekordbox Device Playlist: " << devicePlaylist;

    m_pRekordboxPlaylistModel->setPlaylist(devicePlaylist);
    if (!m_backgroundLoad) {
        emit showTrackModel(m_pRekordboxPlaylistModel);
    }
    m_backgroundLoad = false;

    // Pre-analyze all the tracks of this device, every time it is read: the same drive
    // can come back with other tracks, and an unchanged one is only compared
    // A drive just read: a write error on a drive plugged before (pulled out,
    // full) says nothing about this one
    m_exportDisabled = false;
    m_exportReadOnlyLogged = false;
    QString state = QStringLiteral("not prepared (switched off)");
    if (m_pConfig->getValue(mixxx::deviceanalysis::preanalysisConfigKey(), true)) {
        if (m_preanalysisTimer.isActive() && devicePlaylist != m_preanalysisPlaylist) {
            // Another drive is being prepared: this one waits for its turn
            if (!m_preanalysisPending.contains(devicePlaylist)) {
                m_preanalysisPending.append(devicePlaylist);
            }
            state = QStringLiteral("waiting for another drive");
        } else {
            state = startPreanalysis(devicePlaylist);
        }
    }
    int tracks = 0;
    QSqlQuery count(m_pTrackCollection->database());
    count.prepare("SELECT COUNT(*) FROM " + kRekordboxPlaylistTracksTable + " pt JOIN " +
            kRekordboxPlaylistsTable + " p ON p.id=pt.playlist_id WHERE p.name=:path");
    count.bindValue(":path", devicePlaylist);
    if (count.exec() && count.next()) {
        tracks = count.value(0).toInt();
    }
    qInfo().noquote() << "USB load:" << devicePlaylist << "-" << state << "-" << tracks
                      << "track(s) - list read in" << listMs << "ms, done in"
                      << m_loadTimer.elapsed() << "ms";
}

namespace {
// A deck that plays reads its drive, whatever its fader says
// (PlayerInfo::getCurrentPlayingDeck() leaves out a deck that is not heard)
bool anyDeckPlaying() {
    const int decks = static_cast<int>(PlayerManager::numDecks());
    for (int i = 1; i <= decks; ++i) {
        if (ControlObject::get(ConfigKey(PlayerManager::groupForDeck(i - 1),
                    QStringLiteral("play"))) > 0) {
            return true;
        }
    }
    return false;
}
} // namespace

void RekordboxFeature::touchDriveUsed(const QString& devicePath) {
    m_pConfig->setValue(driveUsedKey(devicePath),
            QString(QString::number(QDateTime::currentSecsSinceEpoch()) + QChar('|') + devicePath));
}

// Deletes what the app keeps of a drive: the record of its complete preparation, the progress of the
// preparation and the analyses (waveforms) of its tracks in the library. The tracks stay in the
// library (cues, grids and stars made by the user are in them); what goes is made again from the drive
// (its analysis files) or by analyzing, the next time the drive is prepared. Returns the number of
// tracks whose analyses went.
int RekordboxFeature::purgeDriveCache(const QString& devicePath, const QString& why) {
    QString like = devicePath + QChar('/');
    like.replace(QChar('\\'), QStringLiteral("\\\\"));
    like.replace(QChar('%'), QStringLiteral("\\%"));
    like.replace(QChar('_'), QStringLiteral("\\_"));
    like += QChar('%');
    QList<TrackId> trackIds;
    int records = 0;
    QSqlQuery query(m_pTrackCollection->database());
    query.prepare(
            "SELECT library.id, tl.location FROM library JOIN track_locations tl ON "
            "tl.id=library.location WHERE tl.location LIKE :prefix ESCAPE '\\'");
    query.bindValue(":prefix", like);
    if (query.exec()) {
        while (query.next()) {
            trackIds.append(TrackId(query.value(0)));
            const ConfigKey preparedKey(QStringLiteral("[RekordboxPrepared]"),
                    QString::fromLatin1(QCryptographicHash::hash(
                            query.value(1).toString().toUtf8(), QCryptographicHash::Md5)
                                                .toHex()));
            if (m_pConfig->exists(preparedKey)) {
                m_pConfig->remove(preparedKey);
                ++records;
            }
        }
    } else {
        LOG_FAILED_QUERY(query);
    }
    if (!trackIds.isEmpty()) {
        m_pLibrary->trackCollectionManager()->internalCollection()->getAnalysisDAO().deleteAnalyses(
                trackIds);
    }
    m_pConfig->remove(driveCacheKey(devicePath));
    m_pConfig->remove(driveUsedKey(devicePath));
    // Android kills the app without saving the settings
    m_pConfig->save();
    qInfo() << "USB cache: deleted for" << devicePath << "-" << why << "-" << trackIds.size()
            << "track(s) lost their analyses," << records << "preparation record(s)";
    return trackIds.size();
}

// Once per run, before the first drive is prepared: the caches of the drives that are not plugged in
// and are older than two months go; then, if the storage of the app is short of space, the least
// recently used of the others, until there is room (or none is left).
void RekordboxFeature::sweepDriveCaches() {
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    // The drives that have a record from before this rule: their time starts now
    for (const ConfigKey& key : m_pConfig->getKeysWithGroup(QStringLiteral("[RekordboxDrive]"))) {
        const ConfigKey usedKey(QStringLiteral("[RekordboxDriveUsed]"), key.item);
        const QString path = drivePathOfFingerprint(m_pConfig->getValueString(key));
        if (!path.isEmpty() && !m_pConfig->exists(usedKey)) {
            m_pConfig->setValue(usedKey, QString(QString::number(now) + QChar('|') + path));
        }
    }
    struct Entry {
        QString path;
        qint64 used;
    };
    QList<Entry> absent;
    for (const ConfigKey& key : m_pConfig->getKeysWithGroup(QStringLiteral("[RekordboxDriveUsed]"))) {
        const QString value = m_pConfig->getValueString(key);
        const qint64 used = value.section(QChar('|'), 0, 0).toLongLong();
        const QString path = value.section(QChar('|'), 1);
        if (path.isEmpty() || used <= 0) {
            m_pConfig->remove(key);
            continue;
        }
        if (QFileInfo::exists(path)) {
            continue; // plugged in: in use
        }
        absent.append({path, used});
    }
    std::sort(absent.begin(), absent.end(), [](const Entry& a, const Entry& b) {
        return a.used < b.used;
    });
    for (int i = 0; i < absent.size();) {
        const qint64 days = (now - absent.at(i).used) / 86400;
        if (now - absent.at(i).used > kDriveCacheMaxAgeSecs) {
            purgeDriveCache(absent.at(i).path,
                    QStringLiteral("not used for %1 days (more than two months)").arg(days));
            absent.removeAt(i);
        } else {
            ++i;
        }
    }
    QStorageInfo storage(m_pConfig->getSettingsPath());
    while (storage.isValid() && storage.bytesAvailable() < kDriveCacheMinFreeBytes) {
        if (absent.isEmpty()) {
            qInfo() << "USB cache: only" << storage.bytesAvailable() / (1024 * 1024)
                    << "MB free in the storage of the app and no cache of a drive that is not "
                       "plugged in to delete";
            break;
        }
        const Entry oldest = absent.takeFirst();
        purgeDriveCache(oldest.path,
                QStringLiteral("only %1 MB free in the storage of the app (least recently used)")
                        .arg(storage.bytesAvailable() / (1024 * 1024)));
        storage.refresh();
    }
    m_pConfig->save();
}

// Returns what the drive is for the USB cache (for the log): reused, changed, new
QString RekordboxFeature::startPreanalysis(const QString& devicePlaylist) {
    // The same drive read again: its rows are new ones, a pass over the old ones ends
    m_preanalysisTimer.stop();
    QString state = QStringLiteral("new");
    m_preanalysisPlaylist = devicePlaylist;
    if (!m_driveCachesSwept) {
        m_driveCachesSwept = true;
        sweepDriveCaches();
    }
    touchDriveUsed(devicePlaylist);
    // A drive whose earlier preparation did not finish has no valid record
    m_driveRecords.removeIf([&devicePlaylist](const DriveRecord& record) {
        return record.devicePlaylist == devicePlaylist;
    });
    // USB cache: the same drive, unchanged since it was prepared completely:
    // its tracks were imported (grids, cues, key, color), analyzed and stored
    // on the drive then, and the library keeps all of it, so the pass over the
    // tracks (reads each audio file and analysis file: 17-43 s for 157 tracks)
    // and the prefetch of the analyses (read all the sidecars) are not needed.
    // Not cached: the lists of the drive (rebuilt from export.pdb at every
    // load, so they never show a track that is not in the export) and what is
    // done when a track is loaded (it is read from the drive again then).
    // The fingerprint is empty for a drive not read completely and for a big drive
    // without rekordbox export: those are prepared as ever.
    QString fingerprint = loadFingerprint(devicePlaylist);
    if (!fingerprint.isEmpty()) {
        // Storing the analyses on the drive switched on later: they are to be written
        fingerprint += QStringLiteral("|store=") +
                (m_pConfig->getValue(mixxx::deviceanalysis::storeOnDeviceConfigKey(), true)
                                ? QStringLiteral("1")
                                : QStringLiteral("0"));
        const ConfigKey cacheKey = driveCacheKey(devicePlaylist);
        QString stored = m_pConfig->getValueString(cacheKey);
        if (stored != fingerprint && onlyTimeZoneChanged(stored, fingerprint)) {
            qInfo() << "USB cache: only the time zone changed for" << devicePlaylist;
            stored = fingerprint;
            m_pConfig->setValue(cacheKey, stored);
            m_pConfig->save();
        }
        if (!stored.isEmpty()) {
            state = QStringLiteral("changed");
        }
        QString reason;
        if (stored != fingerprint) {
            reason = fingerprintDifference(stored, fingerprint);
        } else if (!driveFullyPrepared(devicePlaylist)) {
            // Same drive, but the library lost what was imported from it
            reason = QStringLiteral(
                    "the library does not hold all the tracks of the drive with their analyses");
        }
        if (reason.isEmpty()) {
            qInfo() << "USB cache: reused for" << devicePlaylist
                    << "- unchanged since its last complete preparation, the tracks and the"
                       " analyses are not read again";
            // Another drive may be waiting
            startNextPreanalysis();
            return QStringLiteral("reused");
        }
        qInfo() << "USB cache: changed because" << reason << "- preparing" << devicePlaylist;
        // The same drive written to again (export or volume changed): what the app kept of the old
        // content is deleted, not reused (10/12/2026, user)
        if (stored != fingerprint && driveRewritten(stored, fingerprint)) {
            purgeDriveCache(devicePlaylist, QStringLiteral("the drive was rewritten (%1)").arg(reason));
            touchDriveUsed(devicePlaylist);
        }
        // The preparation that starts now is not complete until it ends: no
        // fingerprint meanwhile, also in the file (Android kills the app without
        // saving the settings)
        if (!stored.isEmpty()) {
            m_pConfig->remove(cacheKey);
            m_pConfig->save();
        }
        m_driveRecords.append({devicePlaylist, fingerprint, false, false});
    } else {
        qInfo() << "USB cache: not used for" << devicePlaylist
                << "(too many files without a rekordbox export, or not read completely)";
    }
    m_prepTimer.start();
    m_prepWorkMs = 0;
    m_prepGetTrackMs = 0;
    m_prepSidecarMs = 0;
    m_prepImported = 0;
    m_prepUnchanged = 0;
    m_prepNeedsExport = false;
    m_importStamps.clear();
    m_readyLocations.clear();
    {
        // What the library already holds as prepared: the grid measured against the audio and the
        // waveform. A stamp alone is not enough: loading a track from the drive imports it again.
        QSqlQuery ready(m_pTrackCollection->database());
        ready.prepare(
                "SELECT tl.location FROM library JOIN track_locations tl ON tl.id=library.location"
                " WHERE library.mixxx_deleted=0 AND (library.beats_sub_version LIKE :aligned"
                " OR library.beats_sub_version=:unsure) AND EXISTS (SELECT 1 FROM track_analysis"
                " WHERE track_analysis.track_id=library.id AND track_analysis.type=:type)");
        ready.bindValue(":aligned", QString(mixxx::rekordboxconstants::alignedPrefix + QChar('%')));
        ready.bindValue(":unsure", mixxx::rekordboxconstants::unsureSubversion);
        ready.bindValue(":type", AnalysisDao::TYPE_WAVEFORM);
        if (ready.exec()) {
            while (ready.next()) {
                m_readyLocations.insert(ready.value(0).toString());
            }
        } else {
            LOG_FAILED_QUERY(ready);
        }
    }
    m_pPreanalysisModel->setPlaylist(devicePlaylist);
    m_pPreanalysisModel->select();
    m_preanalysisRow = 0;
    m_preanalysisTracks.clear();
    qInfo() << "Rekordbox pre-analysis:" << m_pPreanalysisModel->rowCount()
            << "track(s) on" << devicePlaylist;
    // Warm the file cache with the drive's analyses in a worker thread, as
    // long as no deck needs the drive
    if (m_pPrefetchStop) {
        m_pPrefetchStop->store(true);
    }
    m_pPrefetchStop = std::make_shared<std::atomic<bool>>(anyDeckPlaying());
    (void)QtConcurrent::run(
            mixxx::deviceanalysis::prefetchSidecars, devicePlaylist, m_pPrefetchStop);
    // Let the UI settle first
    m_preanalysisTimer.start(1500);
    setBusyText(tr("Preparing USB drive…"));
    return state;
}

void RekordboxFeature::startNextPreanalysis() {
    while (!m_preanalysisPending.isEmpty() && !m_preanalysisTimer.isActive()) {
        const QString devicePlaylist = m_preanalysisPending.takeFirst();
        if (devicePlaylist != m_preanalysisPlaylist && QDir(devicePlaylist).exists()) {
            startPreanalysis(devicePlaylist);
        }
    }
}

void RekordboxFeature::queueExport(TrackId trackId) {
    if (trackId.isValid() && !m_exportQueued.contains(trackId)) {
        m_exportQueued.insert(trackId);
        m_exportQueue.append(trackId);
    }
}

void RekordboxFeature::preanalyzeNextBatch() {
    // No exception may leave a timer slot
    try {
        preanalyzeNextBatchImpl();
    } catch (const std::exception& e) {
        qWarning() << "Rekordbox pre-analysis failed:" << e.what();
        abortDeviceWork(QStringLiteral("error"));
    } catch (...) {
        qWarning() << "Rekordbox pre-analysis failed";
        abortDeviceWork(QStringLiteral("error"));
    }
}

bool RekordboxFeature::deviceStillThere() const {
    if (m_preanalysisPlaylist.isEmpty()) {
        return true;
    }
    const QDir root(m_preanalysisPlaylist);
    // A drive without rekordbox export has no PIONEER folder: an unmounted
    // drive leaves no folder or an empty one
    return root.exists() &&
            (QFileInfo(root.filePath(QStringLiteral("PIONEER"))).isDir() ||
                    !root.isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot));
}

void RekordboxFeature::abortDeviceWork(const QString& why) {
    m_preanalysisTimer.stop();
    m_exportTimer.stop();
    m_exportQueue.clear();
    m_preanalysisTracks.clear();
    m_exportQueued.clear();
    m_preanalysisPlaylist.clear();
    // A preparation that was cut is not recorded (the drive is prepared again)
    m_driveRecords.clear();
    if (m_pPrefetchStop) {
        m_pPrefetchStop->store(true);
    }
    setBusyText(QString());
    qInfo() << "Rekordbox: device work stopped (" << why << ")";
    // Another drive may still be there
    startNextPreanalysis();
}

void RekordboxFeature::preanalyzeNextBatchImpl() {
    if (!deviceStillThere()) {
        abortDeviceWork(QStringLiteral("device removed"));
        return;
    }
    // Reading the files competes with the decks for the storage: wait
    if (anyDeckPlaying()) {
        if (m_pPrefetchStop) {
            m_pPrefetchStop->store(true);
        }
        setBusyText(QString());
        m_preanalysisTimer.start(5000);
        return;
    }
    // Importing reads each file's tags and analysis sidecar from the drive on
    // the GUI thread: work for a few milliseconds at a time, then let the
    // interface draw (4 tracks per turn made it stutter for a minute)
    QElapsedTimer budget;
    budget.start();
    // While the start screen covers the interface there is nothing to keep smooth:
    // work in long slices (the drive is ready in seconds instead of half a minute)
    const bool startup = m_startupBusy;
    const qint64 kBudgetMs = startup ? 40 : 5;
    const int rowCount = m_pPreanalysisModel->rowCount();
    for (int i = 0; m_preanalysisRow < rowCount && (i == 0 || budget.elapsed() < kBudgetMs);
            ++i, ++m_preanalysisRow) {
        const QModelIndex index = m_pPreanalysisModel->index(m_preanalysisRow, 0);
        // A track prepared before, whose files and export data did not change, is
        // not read from the drive again: reading its tags and the two analysis
        // files takes ~0.2 s per track from a USB stick (half a minute for 150
        // tracks) and gives the same result
        const QString preparedStamp = m_pPreanalysisModel->preparedStamp(index);
        const ConfigKey preparedKey(QStringLiteral("[RekordboxPrepared]"),
                QString::fromLatin1(QCryptographicHash::hash(
                        m_pPreanalysisModel->getTrackLocation(index).toUtf8(),
                        QCryptographicHash::Md5)
                                            .toHex()));
        const QString trackLocation = m_pPreanalysisModel->getTrackLocation(index);
        if (!preparedStamp.isEmpty() && m_pConfig->getValueString(preparedKey) == preparedStamp &&
                m_readyLocations.contains(trackLocation)) {
            m_prepUnchanged++;
            continue;
        }
        m_prepImported++;
        QElapsedTimer stepTimer;
        stepTimer.start();
        TrackPointer pTrack = m_pPreanalysisModel->getTrack(index);
        m_prepGetTrackMs += stepTimer.elapsed();
        if (pTrack && pTrack->getId().isValid()) {
            AnalysisDao& analysisDao = m_pLibrary->trackCollectionManager()
                                               ->internalCollection()
                                               ->getAnalysisDAO();
            // Analysis already on the device: no need to analyze again
            stepTimer.start();
            mixxx::deviceanalysis::importIfAvailable(pTrack, analysisDao);
            m_prepSidecarMs += stepTimer.elapsed();
            // Analysis made here but not on the device yet
            // The comparison with the sidecar (compressing the waveforms) is
            // slow even in the export worker: skip it for a sidecar already
            // verified (same size and time as when it was checked)
            const ConfigKey stampKey(QStringLiteral("[DeviceAnalysis]"),
                    pTrack->getId().toString());
            const QString stamp = mixxx::deviceanalysis::sidecarStamp(pTrack);
            if (stamp.isEmpty() || m_pConfig->getValueString(stampKey) != stamp) {
                if (mixxx::deviceanalysis::needsExport(pTrack, analysisDao)) {
                    queueExport(pTrack->getId());
                    // This track is not stored on the drive yet (or not verified)
                    m_prepNeedsExport = true;
                } else if (!stamp.isEmpty()) {
                    m_pConfig->setValue(stampKey, stamp);
                }
            }
            m_preanalysisTracks.append(AnalyzerScheduledTrack(pTrack->getId()));
            // Prepared later, when its grid has been measured and nothing waits to be stored
            // on the drive (stampPreparedTracks): the next start then leaves it alone.
            if (!preparedStamp.isEmpty()) {
                m_importStamps.insert(trackLocation, preparedStamp);
            }
        }
    }
    m_prepWorkMs += budget.elapsed();
    if (m_preanalysisRow < rowCount) {
        setBusyText(tr("Preparing USB drive… %1/%2").arg(m_preanalysisRow).arg(rowCount));
        m_preanalysisTimer.start(startup ? 2 : 25);
        return;
    }
    setBusyText(QString());
    // Tracks already analyzed (waveform present) are skipped by the analyzer
    qInfo() << "Rekordbox pre-analysis: queuing" << m_preanalysisTracks.size()
            << "track(s)";
    qInfo() << "Rekordbox pre-analysis: pass over" << rowCount << "track(s) of"
            << m_preanalysisPlaylist << "took" << m_prepTimer.elapsed() << "ms ("
            << m_prepWorkMs << "ms of work in the GUI thread:" << m_prepImported
            << "track(s) imported," << m_prepUnchanged << "unchanged and skipped;"
            << "reading and importing the tracks" << m_prepGetTrackMs
            << "ms, analyses of the drive" << m_prepSidecarMs << "ms)";
    if (!m_preanalysisTracks.isEmpty()) {
        emit m_pLibrary->analyzeTracks(m_preanalysisTracks);
    }
    m_preanalysisTracks.clear();
    scheduleStamping();
    // Analyses made before that are not on the device yet
    if (!m_exportQueue.isEmpty() && !m_exportTimer.isActive()) {
        qInfo() << "Device analysis:" << m_exportQueue.size()
                << "track(s) to store on the device";
        m_exportTimer.start(3000);
    }
    // The pass is over: the drive is recorded as prepared as soon as nothing is
    // left to analyze or to store on it
    for (DriveRecord& record : m_driveRecords) {
        if (record.devicePlaylist == m_preanalysisPlaylist) {
            record.loopDone = true;
            record.needsExport = m_prepNeedsExport;
        }
    }
    recordPreparedDrives();
    startNextPreanalysis();
}

// A drive is prepared when every track of it that is there is in the library
// with its waveform and its grid is not waiting to be measured against the
// audio (the analyzers would still work on it). One query.
bool RekordboxFeature::driveFullyPrepared(const QString& devicePlaylist) {
    QSqlQuery query(m_pTrackCollection->database());
    query.prepare(
            "SELECT rl.location, library.id, library.beats_sub_version,"
            " (SELECT COUNT(*) FROM track_analysis WHERE"
            "  track_analysis.track_id=library.id AND track_analysis.type=:type)"
            " FROM " +
            kRekordboxPlaylistTracksTable +
            " pt JOIN " + kRekordboxPlaylistsTable +
            " p ON p.id=pt.playlist_id JOIN " + kRekordboxLibraryTable +
            " rl ON rl.id=pt.track_id"
            " LEFT JOIN track_locations tl ON tl.location=rl.location"
            " LEFT JOIN library ON library.location=tl.id AND library.mixxx_deleted=0"
            " WHERE p.name=:path");
    query.bindValue(":type", AnalysisDao::TYPE_WAVEFORM);
    query.bindValue(":path", devicePlaylist);
    if (!query.exec()) {
        LOG_FAILED_QUERY(query) << "devicePlaylist:" << devicePlaylist;
        return false;
    }
    int rows = 0;
    while (query.next()) {
        rows++;
        const bool ready = !query.value(1).isNull() && query.value(3).toInt() > 0 &&
                !mixxx::rekordboxconstants::needsAlignment(query.value(2).toString());
        // A track that is not on the drive (any more) cannot be prepared
        if (!ready && QFileInfo::exists(query.value(0).toString())) {
            return false;
        }
    }
    // An empty list is not a prepared drive (the export was not read)
    return rows > 0;
}

// Records the fingerprint of the drives whose preparation is complete: the
// pass over the tracks is over, everything is analyzed and (when it was needed)
// stored on the drive. Called when something of that may have just happened.
// exportImpossible: nothing can be stored on the drive (read-only, switched
// off): do not wait for it.
void RekordboxFeature::recordPreparedDrives(bool exportImpossible) {
    if (m_driveRecords.isEmpty()) {
        return;
    }
    // The check is a query over the whole drive: not after every analyzed
    // track, but not later than 5 s after the last one
    if (m_recordCheckTimer.isValid() && m_recordCheckTimer.elapsed() < 5000) {
        if (!m_recordCheckScheduled) {
            m_recordCheckScheduled = true;
            QTimer::singleShot(5000, this, [this, exportImpossible]() {
                m_recordCheckScheduled = false;
                recordPreparedDrives(exportImpossible);
            });
        }
        return;
    }
    m_recordCheckTimer.start();
    const bool exportIdle = exportImpossible ||
            (!m_exportDisabled && m_exportQueue.isEmpty() && !m_exportWrite.isValid());
    for (int i = m_driveRecords.size() - 1; i >= 0; --i) {
        const DriveRecord& record = m_driveRecords.at(i);
        if (!record.loopDone || (record.needsExport && !exportIdle)) {
            continue;
        }
        if (!QFileInfo::exists(record.devicePlaylist)) {
            // Gone meanwhile: nothing is recorded
            m_driveRecords.removeAt(i);
            continue;
        }
        // Not yet analyzed: wait, the end of the analysis calls this again
        if (!driveFullyPrepared(record.devicePlaylist)) {
            continue;
        }
        m_pConfig->setValue(driveCacheKey(record.devicePlaylist), record.fingerprint);
        // Android kills the app without saving the settings
        m_pConfig->save();
        qInfo() << "USB cache: recorded for" << record.devicePlaylist
                << "- complete preparation, the next time it is reused if unchanged";
        m_driveRecords.removeAt(i);
    }
}

// At most every 10 s while the work goes on (an analysed track or a finished export asks for it)
void RekordboxFeature::scheduleStamping() {
    if (m_importStamps.isEmpty() || m_stampTimer.isActive()) {
        return;
    }
    m_stampTimer.start(10000);
}

// Remembers, in the settings file, the tracks of this pass that are prepared now: in the library
// with the waveform, the grid measured against the audio (aligned or "unsure") and nothing left to
// store on the drive. One query over the tracks that came from a drive.
void RekordboxFeature::stampPreparedTracks() {
    if (m_importStamps.isEmpty()) {
        return;
    }
    QSqlQuery query(m_pTrackCollection->database());
    query.prepare(
            "SELECT tl.location, library.id, library.beats_sub_version,"
            " (SELECT COUNT(*) FROM track_analysis WHERE"
            "  track_analysis.track_id=library.id AND track_analysis.type=:type)"
            " FROM library JOIN track_locations tl ON tl.id=library.location"
            " WHERE library.mixxx_deleted=0 AND library.beats_sub_version LIKE :rekordbox");
    query.bindValue(":type", AnalysisDao::TYPE_WAVEFORM);
    query.bindValue(":rekordbox", QString(mixxx::rekordboxconstants::beatsSubversion + QChar('%')));
    if (!query.exec()) {
        LOG_FAILED_QUERY(query);
        return;
    }
    const TrackId writing = m_exportWriteTrack ? m_exportWriteTrack->getId() : TrackId();
    int stamped = 0;
    while (query.next()) {
        const auto it = m_importStamps.constFind(query.value(0).toString());
        if (it == m_importStamps.constEnd()) {
            continue;
        }
        const TrackId trackId(query.value(1));
        if (mixxx::rekordboxconstants::needsAlignment(query.value(2).toString()) ||
                query.value(3).toInt() <= 0 || m_exportQueued.contains(trackId) ||
                trackId == writing) {
            continue; // not prepared yet: asked again when something more is done
        }
        // (copies: the entry is removed below)
        const QString location = it.key();
        const QString stamp = it.value();
        const ConfigKey key(QStringLiteral("[RekordboxPrepared]"),
                QString::fromLatin1(QCryptographicHash::hash(
                        location.toUtf8(), QCryptographicHash::Md5)
                                            .toHex()));
        m_pConfig->setValue(key, stamp);
        m_importStamps.remove(location);
        ++stamped;
    }
    if (stamped > 0) {
        // Android kills the app without saving the settings
        m_pConfig->save();
        qInfo() << "USB cache:" << stamped << "track(s) prepared and remembered,"
                << m_importStamps.size() << "still to do";
    }
    if (!m_importStamps.isEmpty()) {
        scheduleStamping();
    }
}

void RekordboxFeature::onTrackAnalyzerProgress(TrackId trackId, AnalyzerProgress progress) {
    if (progress < kAnalyzerProgressDone || !trackId.isValid()) {
        return;
    }
    onTracksChanged(QSet<TrackId>{trackId});
    scheduleStamping();
}

void RekordboxFeature::onTracksChanged(const QSet<TrackId>& trackIds) {
    if (m_exportDisabled) {
        return;
    }
    for (const TrackId& trackId : trackIds) {
        queueExport(trackId);
    }
    if (!m_exportQueue.isEmpty() && !m_exportTimer.isActive()) {
        m_exportTimer.start(3000);
    }
}

void RekordboxFeature::exportNextAnalyses() {
    // No exception may leave a timer slot
    try {
        exportNextAnalysesImpl();
    } catch (const std::exception& e) {
        qWarning() << "Device analysis export failed:" << e.what();
        m_exportQueue.clear();
        m_exportQueued.clear();
    } catch (...) {
        qWarning() << "Device analysis export failed";
        m_exportQueue.clear();
        m_exportQueued.clear();
    }
}

void RekordboxFeature::exportNextAnalysesImpl() {
    if (m_exportDisabled) {
        m_exportQueue.clear();
        m_exportQueued.clear();
        return;
    }
    if (!deviceStillThere()) {
        abortDeviceWork(QStringLiteral("device removed"));
        return;
    }
    if (!m_pConfig->getValue(mixxx::deviceanalysis::storeOnDeviceConfigKey(), true)) {
        m_exportQueue.clear();
        m_exportQueued.clear();
        // Nothing to wait for: the analyses are not stored on the drives
        recordPreparedDrives(true);
        return;
    }
    // Never write to the device while a deck plays from it
    if (anyDeckPlaying()) {
        m_exportTimer.start(5000);
        return;
    }
    // The previous file is still being written (drive I/O off the GUI thread)
    if (m_exportWrite.isRunning()) {
        m_exportTimer.start(100);
        return;
    }
    if (m_exportWrite.isValid() && m_exportWrite.isFinished()) {
        const auto result = m_exportWrite.result();
        m_exportWrite = {};
        // The sidecar now matches the analysis: remember its size and time so
        // that the next start does not compare it again
        if (m_exportWriteTrack && m_exportWriteTrack->getId().isValid() &&
                (result == mixxx::deviceanalysis::ExportResult::Written ||
                        result == mixxx::deviceanalysis::ExportResult::Unchanged)) {
            const QString stamp = mixxx::deviceanalysis::sidecarStamp(m_exportWriteTrack);
            if (!stamp.isEmpty()) {
                m_pConfig->setValue(ConfigKey(QStringLiteral("[DeviceAnalysis]"),
                                            m_exportWriteTrack->getId().toString()),
                        stamp);
            }
        }
        m_exportWriteTrack.reset();
        scheduleStamping();
        if (result == mixxx::deviceanalysis::ExportResult::Failed) {
            qWarning() << "Device analysis: write error (drive unplugged or"
                          " damaged?), no more analyses stored on the device";
            m_exportDisabled = true;
            m_exportQueue.clear();
            m_exportQueued.clear();
            return;
        }
        if (result == mixxx::deviceanalysis::ExportResult::ReadOnly ||
                result == mixxx::deviceanalysis::ExportResult::NoRoom) {
            if (!m_exportReadOnlyLogged) {
                if (result == mixxx::deviceanalysis::ExportResult::NoRoom) {
                    qInfo() << "Device analysis: the device is nearly full (less than"
                            << mixxx::deviceanalysis::kMinFreeBytes / (1024 * 1024)
                            << "MB would be left), analyses stay in Mixxx's cache";
                } else {
                    qInfo() << "Device analysis: the device is read-only, analyses"
                               " stay in Mixxx's cache";
                }
                m_exportReadOnlyLogged = true;
            }
            m_exportQueue.clear();
            m_exportQueued.clear();
            // Nothing can be stored on a read-only drive: do not wait for it
            recordPreparedDrives(true);
            return;
        }
    }
    AnalysisDao& analysisDao =
            m_pLibrary->trackCollectionManager()->internalCollection()->getAnalysisDAO();
    // One track per tick: reading the analyses from the database (waveforms)
    // stays on the GUI thread, a batch of tracks blocked it for seconds (ANR)
    // and at most a few tracks that are not on a drive (a library scan or an
    // edit of many tracks queues them all: each one is a read of the database)
    for (int examined = 0; !m_exportQueue.isEmpty() && examined < 8; ++examined) {
        const TrackId trackId = m_exportQueue.takeFirst();
        m_exportQueued.remove(trackId);
        const TrackPointer pTrack =
                m_pLibrary->trackCollectionManager()->getTrackById(trackId);
        const QString root = pTrack
                ? mixxx::deviceanalysis::deviceRootForFile(pTrack->getLocation())
                : QString();
        if (root.isEmpty()) {
            continue;
        }
        {
            if (QStorageInfo(root).isReadOnly()) {
                if (!m_exportReadOnlyLogged) {
                    qInfo() << "Device analysis: the device is mounted read-only";
                    m_exportReadOnlyLogged = true;
                }
                m_exportQueue.clear();
                m_exportQueued.clear();
                recordPreparedDrives(true);
                return;
            }
        }
        mixxx::deviceanalysis::ExportJob job =
                mixxx::deviceanalysis::prepareExport(pTrack, analysisDao);
        if (!job.hasData) {
            continue;
        }
        m_exportWriteTrack = pTrack;
        m_exportWrite = QtConcurrent::run(&m_exportPool, [job = std::move(job)]() {
            // Compressing the waveforms must never slow down the interface
            mixxx::demoteCurrentThreadToBackground(
                    mixxx::kThreadNiceLowest, "DeviceAnalysisExport");
            return mixxx::deviceanalysis::writeExport(job);
        });
        break;
    }
    if (!m_exportQueue.isEmpty() || m_exportWrite.isValid()) {
        m_exportTimer.start(200);
    } else {
        // Everything is stored: a drive prepared completely can be recorded
        recordPreparedDrives();
    }
}
