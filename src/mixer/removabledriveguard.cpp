#include "mixer/removabledriveguard.h"

#ifdef __ANDROID__

#include <unistd.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QtDebug>
#include <utility>

#include "control/controlobject.h"
#include "library/analysis/analysisfeature.h"
#include "library/library.h"
#include "library/rekordbox/rekordboxfeature.h"
#include "mixer/basetrackplayer.h"
#include "mixer/playermanager.h"
#include "moc_removabledriveguard.cpp"
#include "track/track.h"
#include "util/androidsignals.h"
#include "util/logging.h"

namespace {

// The drive needs a few seconds to be unmounted by vold and mounted again
// after the hub re-enumerates: do not touch it before (an open file during
// vold's next look would get the process killed).
constexpr int kRestoreFirstTickMillis = 6000;
constexpr int kRestoreTickMillis = 1000;
// Give up reloading after this many ticks (about two minutes)
constexpr int kMaxRestoreTicks = 120;
// A deck that was playing when its drive went away plays again by itself when
// the drive is back, as long as it was away no longer than this: a hub that
// drops for a few seconds must not leave the set in silence (09/12/2026). After
// a longer absence the track is only reloaded, paused
constexpr qint64 kMaxAutoResumeMillis = 90 * 1000;
// Lines of the log are written out at once for this long after a signal of
// vold: the process can be killed any moment
constexpr int kFlushEveryLineMillis = 120 * 1000;

/// The id of the removable drive the path is on ("4AC1-4E1A" for
/// /storage/4AC1-4E1A/...), or "" for the internal storage and other paths
QString removableDriveId(const QString& path) {
    const QByteArray utf8 = path.toUtf8();
    size_t length = 0;
    const char* id = mixxx::androidsignals::removableVolumeId(utf8.constData(), &length);
    return id ? QString::fromUtf8(id, static_cast<qsizetype>(length)) : QString();
}

QList<QString> allPlayerGroups() {
    QList<QString> groups;
    for (unsigned int i = 0; i < PlayerManager::numDecks(); ++i) {
        groups.append(PlayerManager::groupForDeck(static_cast<int>(i)));
    }
    for (unsigned int i = 0; i < PlayerManager::numSamplers(); ++i) {
        groups.append(PlayerManager::groupForSampler(static_cast<int>(i)));
    }
    for (unsigned int i = 0; i < PlayerManager::numPreviewDecks(); ++i) {
        groups.append(PlayerManager::groupForPreviewDeck(static_cast<int>(i)));
    }
    return groups;
}

/// A file of the process on a removable drive: how it is open (descriptor or
/// mapping, for the log) and its path
struct OpenFile {
    QString how;
    QString path;
};

QList<OpenFile> scanOpenRemovableFiles() {
    QList<OpenFile> files;
    const QDir fdDir(QStringLiteral("/proc/self/fd"));
    const QStringList fds = fdDir.entryList(QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot);
    for (const QString& fd : fds) {
        char target[512];
        const QByteArray linkPath = fdDir.filePath(fd).toLocal8Bit();
        const ssize_t length = readlink(linkPath.constData(), target, sizeof(target) - 1);
        if (length <= 0) {
            continue;
        }
        target[length] = '\0';
        const QString path = QString::fromUtf8(target);
        if (!removableDriveId(path).isEmpty()) {
            files.append({QStringLiteral("fd ") + fd, path});
        }
    }
    QFile maps(QStringLiteral("/proc/self/maps"));
    if (maps.open(QIODevice::ReadOnly)) {
        const QList<QByteArray> lines = maps.readAll().split('\n');
        for (const QByteArray& line : lines) {
            const int slash = line.indexOf('/');
            if (slash < 0) {
                continue;
            }
            const QString path = QString::fromUtf8(line.mid(slash));
            if (!removableDriveId(path).isEmpty()) {
                // "7f1234000000-7f1238000000 r--s": address range, rights
                const QList<QByteArray> fields = line.left(slash).simplified().split(' ');
                files.append({QStringLiteral("map ") +
                                      QString::fromLatin1(fields.value(0)) + QLatin1Char(' ') +
                                      QString::fromLatin1(fields.value(1)),
                        path});
            }
        }
    }
    return files;
}

} // namespace

RemovableDriveGuard::RemovableDriveGuard(std::shared_ptr<PlayerManager> pPlayerManager,
        std::shared_ptr<Library> pLibrary,
        QObject* pParent)
        : QObject(pParent),
          m_pPlayerManager(std::move(pPlayerManager)),
          m_pLibrary(std::move(pLibrary)),
          m_restoreTicks(0) {
    mixxx::androidsignals::logPreviousExits();

    const int fd = mixxx::androidsignals::sigintPipeReadFd();
    if (fd >= 0) {
        m_pSigintNotifier = std::make_unique<QSocketNotifier>(fd, QSocketNotifier::Read);
        connect(m_pSigintNotifier.get(),
                &QSocketNotifier::activated,
                this,
                &RemovableDriveGuard::slotSignal);
    } else {
        qWarning() << "RemovableDriveGuard: no signal pipe, removed drives are not handled";
    }
    m_restoreTimer.setSingleShot(true);
    connect(&m_restoreTimer, &QTimer::timeout, this, &RemovableDriveGuard::slotRestoreTick);
}

RemovableDriveGuard::~RemovableDriveGuard() = default;

// static
QStringList RemovableDriveGuard::openRemovableFiles() {
    QStringList paths;
    for (const OpenFile& file : scanOpenRemovableFiles()) {
        if (!paths.contains(file.path)) {
            paths.append(file.path);
        }
    }
    return paths;
}

// static
QStringList RemovableDriveGuard::describeOpenRemovableFiles() {
    QStringList lines;
    for (const OpenFile& file : scanOpenRemovableFiles()) {
        lines.append(file.how + QLatin1Char(' ') + file.path);
    }
    return lines;
}

void RemovableDriveGuard::slotSignal() {
    // Empty the pipe: several signals can arrive before this runs
    char buffer[64];
    bool sigint = false;
    bool sigterm = false;
    ssize_t count;
    while ((count = read(mixxx::androidsignals::sigintPipeReadFd(), buffer, sizeof(buffer))) > 0) {
        for (ssize_t i = 0; i < count; ++i) {
            sigint = sigint || buffer[i] == 'i';
            sigterm = sigterm || buffer[i] == 't';
        }
    }
    if (sigint || sigterm) {
        // The process can be killed any moment from now on: no line stays in
        // the buffer of the log file
        mixxx::Logging::flushEveryLineFor(kFlushEveryLineMillis);
    }
    // Lines of signals.log: the signals, the files open on the drives, what
    // the forced release cut off
    const QStringList lines = mixxx::androidsignals::takeNewLogLines();
    for (const QString& line : lines) {
        qWarning().noquote() << "Signal:" << line;
    }
    mixxx::Logging::flushLogFile();
    if (sigterm && m_restoreTimer.isActive()) {
        // vold has still something to look at after the SIGTERM (its SIGKILL
        // comes about 3 s later): do not open anything of the drive yet
        m_restoreTimer.start(kRestoreFirstTickMillis);
    }
    if (sigint) {
        releaseRemovableDrives();
    }
}

void RemovableDriveGuard::releaseRemovableDrives() {
    const QStringList openFiles = openRemovableFiles();
    QSet<QString> driveIds;
    for (const QString& path : openFiles) {
        driveIds.insert(removableDriveId(path));
    }
    qWarning() << "Removable drive going away (SIGINT from vold): releasing its files."
               << "Open now:" << describeOpenRemovableFiles();
    // Nothing found (already closed in between): release every removable
    // drive, vold has seen a file of ours on one of them
    const bool allDrives = driveIds.isEmpty();

    for (const QString& group : allPlayerGroups()) {
        BaseTrackPlayer* pPlayer = m_pPlayerManager->getPlayer(group);
        if (!pPlayer) {
            continue;
        }
        const TrackPointer pTrack = pPlayer->getLoadedTrack();
        if (!pTrack) {
            continue;
        }
        const QString location = pTrack->getLocation();
        const QString driveId = removableDriveId(location);
        if (driveId.isEmpty() || (!allDrives && !driveIds.contains(driveId))) {
            continue;
        }
        EjectedPlayer ejected;
        ejected.group = group;
        ejected.location = location;
        ejected.position = ControlObject::get(ConfigKey(group, QStringLiteral("playposition")));
        ejected.playing = ControlObject::toBool(ConfigKey(group, QStringLiteral("play")));
        ejected.rateRatio = ControlObject::get(ConfigKey(group, QStringLiteral("rate_ratio")));
        if (ejected.rateRatio <= 0.0) {
            ejected.rateRatio = 1.0;
        }
        ejected.sinceEjected.start();
        // Eject is refused while playing
        ControlObject::set(ConfigKey(group, QStringLiteral("play")), 0.0);
        pPlayer->slotEjectTrack(1.0);
        qWarning() << "Removable drive going away: ejected" << group << location
                   << "at" << ejected.position << (ejected.playing ? "(was playing)" : "");
        // A newer removal of the same player replaces the older one
        for (int i = m_ejected.size() - 1; i >= 0; --i) {
            if (m_ejected[i].group == group) {
                m_ejected.removeAt(i);
            }
        }
        m_ejected.append(ejected);
    }

    RekordboxFeature* pRekordbox = RekordboxFeature::instance();
    if (pRekordbox) {
        pRekordbox->stopDeviceWork(QStringLiteral("drive going away"));
    }
    if (m_pLibrary && m_pLibrary->analysisFeature()) {
        // The batch analysis can be reading a file of the drive (its
        // pre-analysis); it is queued again when the drive is found again
        m_pLibrary->analysisFeature()->stopAnalysis();
    }

    // The reader threads close the files asynchronously: report what is left.
    // What is still open 1 s and 2 s after the SIGINT is cut off by the thread
    // of util/androidsignals (the files are replaced by /dev/null, the
    // mappings by zeros): the later checks show what that did not catch
    QTimer::singleShot(250, this, [this]() { logStillOpen(250); });
    QTimer::singleShot(1500, this, [this]() { logStillOpen(1500); });
    QTimer::singleShot(2600, this, [this]() { logStillOpen(2600); });

    if (!m_ejected.isEmpty()) {
        m_restoreTicks = 0;
        m_restoreTimer.start(kRestoreFirstTickMillis);
    }
}

void RemovableDriveGuard::logStillOpen(int afterMillis) {
    const QStringList openFiles = describeOpenRemovableFiles();
    if (openFiles.isEmpty()) {
        qWarning() << "Removable drive going away: no file open on it after" << afterMillis << "ms";
    } else {
        qWarning() << "Removable drive going away: still open after" << afterMillis
                   << "ms:" << openFiles;
    }
}

void RemovableDriveGuard::slotRestoreTick() {
    ++m_restoreTicks;
    for (int i = m_ejected.size() - 1; i >= 0; --i) {
        const EjectedPlayer ejected = m_ejected[i];
        BaseTrackPlayer* pPlayer = m_pPlayerManager->getPlayer(ejected.group);
        if (!pPlayer || pPlayer->getLoadedTrack()) {
            // Something else was loaded meanwhile: leave it
            m_ejected.removeAt(i);
            continue;
        }
        QFile file(ejected.location);
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        char byte;
        const bool readable = file.read(&byte, 1) == 1;
        file.close();
        if (!readable) {
            continue;
        }
        m_ejected.removeAt(i);
        const bool resume = ejected.playing && ejected.sinceEjected.elapsed() <= kMaxAutoResumeMillis;
        qInfo() << "Removable drive is back: reloading" << ejected.group << ejected.location
                << "at" << ejected.position
                << (resume ? "(playing again)" : (ejected.playing ? "(was playing, away too long: paused)" : "(paused)"));
        const QString group = ejected.group;
        const double position = ejected.position;
        const QString location = ejected.location;
        const double rateRatio = ejected.rateRatio;
        const QElapsedTimer sinceEjected = ejected.sinceEjected;
        auto pConnection = std::make_shared<QMetaObject::Connection>();
        auto pFailedConnection = std::make_shared<QMetaObject::Connection>();
        // The load may fail (the drive is not steady yet): the position must
        // not be applied to the next track loaded on this deck
        *pFailedConnection = connect(pPlayer,
                &BaseTrackPlayer::loadFailed,
                this,
                [this, ejected, pConnection, pFailedConnection]() {
                    QObject::disconnect(*pConnection);
                    QObject::disconnect(*pFailedConnection);
                    // Tried again at the next tick (as long as the ticks last)
                    qInfo() << "Removable drive is back but" << ejected.group << "did not load";
                    m_ejected.append(ejected);
                    if (!m_restoreTimer.isActive() && m_restoreTicks < kMaxRestoreTicks) {
                        m_restoreTimer.start(kRestoreTickMillis);
                    }
                });
        *pConnection = connect(pPlayer,
                &BaseTrackPlayer::newTrackLoaded,
                this,
                [group, position, location, resume, rateRatio, sinceEjected, pConnection, pFailedConnection](
                        TrackPointer pLoadedTrack) {
                    QObject::disconnect(*pConnection);
                    QObject::disconnect(*pFailedConnection);
                    if (!pLoadedTrack || pLoadedTrack->getLocation() != location) {
                        return;
                    }
                    // After the seek of the load itself (cue or intro)
                    QTimer::singleShot(100, [group, position, resume, rateRatio, sinceEjected]() {
                        double target = position;
                        bool play = resume;
                        if (resume) {
                            // Where the music would be by now, if it had not stopped
                            const double duration =
                                    ControlObject::get(ConfigKey(group, QStringLiteral("duration")));
                            if (duration > 0.0) {
                                target = position +
                                        sinceEjected.elapsed() / 1000.0 * rateRatio / duration;
                            }
                            if (target >= 0.999) {
                                // It would be over by now: leave it at the end
                                target = position;
                                play = false;
                            }
                        }
                        ControlObject::set(ConfigKey(group, QStringLiteral("playposition")), target);
                        if (play) {
                            ControlObject::set(ConfigKey(group, QStringLiteral("play")), 1.0);
                            qInfo() << "Removable drive is back:" << group << "plays again at" << target;
                        }
                    });
                });
        m_pPlayerManager->slotLoadLocationToPlayer(ejected.location, ejected.group, false);
    }
    if (!m_ejected.isEmpty()) {
        if (m_restoreTicks < kMaxRestoreTicks) {
            m_restoreTimer.start(kRestoreTickMillis);
        } else {
            qInfo() << "Removable drive did not come back: not reloading" << m_ejected.size()
                    << "players";
            m_ejected.clear();
        }
    }
}

#endif // __ANDROID__
