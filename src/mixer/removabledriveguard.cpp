#include "mixer/removabledriveguard.h"

#ifdef __ANDROID__

#include <unistd.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QtDebug>

#include "control/controlobject.h"
#include "library/analysis/analysisfeature.h"
#include "library/library.h"
#include "library/rekordbox/rekordboxfeature.h"
#include "mixer/basetrackplayer.h"
#include "mixer/playermanager.h"
#include "moc_removabledriveguard.cpp"
#include "track/track.h"
#include "util/androidsignals.h"

namespace {

// The drive needs a few seconds to be unmounted by vold and mounted again
// after the hub re-enumerates: do not touch it before (an open file during
// vold's next look would get the process killed).
constexpr int kRestoreFirstTickMillis = 6000;
constexpr int kRestoreTickMillis = 1000;
// Give up reloading after this many ticks (about two minutes)
constexpr int kMaxRestoreTicks = 120;

/// The id of the removable drive the path is on ("4AC1-4E1A" for
/// /storage/4AC1-4E1A/...), or "" for the internal storage and other paths
QString removableDriveId(const QString& path) {
    const QStringList parts = path.split(QChar('/'), Qt::SkipEmptyParts);
    int idIndex = -1;
    if (parts.size() >= 2 && parts[0] == QLatin1String("storage")) {
        idIndex = 1;
    } else if (parts.size() >= 3 && parts[0] == QLatin1String("mnt") &&
            parts[1] == QLatin1String("media_rw")) {
        idIndex = 2;
    } else if (parts.size() >= 4 && parts[0] == QLatin1String("mnt") &&
            (parts[1] == QLatin1String("user") ||
                    parts[1] == QLatin1String("pass_through"))) {
        idIndex = 3;
    }
    if (idIndex < 0) {
        return QString();
    }
    const QString& id = parts[idIndex];
    if (id == QLatin1String("emulated") || id == QLatin1String("self") ||
            id == QLatin1String("primary")) {
        return QString();
    }
    return id;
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
                &RemovableDriveGuard::slotSigint);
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
            paths.append(path);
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
            if (!removableDriveId(path).isEmpty() && !paths.contains(path)) {
                paths.append(path);
            }
        }
    }
    return paths;
}

void RemovableDriveGuard::slotSigint() {
    // Empty the pipe: several signals can arrive before this runs
    char buffer[64];
    while (read(mixxx::androidsignals::sigintPipeReadFd(), buffer, sizeof(buffer)) > 0) {
    }
    const QStringList lines = mixxx::androidsignals::takeNewLogLines();
    for (const QString& line : lines) {
        qWarning().noquote() << "Signal:" << line;
    }
    releaseRemovableDrives();
}

void RemovableDriveGuard::releaseRemovableDrives() {
    const QStringList openFiles = openRemovableFiles();
    QSet<QString> driveIds;
    for (const QString& path : openFiles) {
        driveIds.insert(removableDriveId(path));
    }
    qWarning() << "Removable drive going away (SIGINT from vold): releasing its files."
               << "Open now:" << openFiles;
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

    // The reader threads close the files asynchronously: report what is left
    QTimer::singleShot(250, this, [this]() { logStillOpen(250); });
    QTimer::singleShot(1500, this, [this]() { logStillOpen(1500); });

    if (!m_ejected.isEmpty()) {
        m_restoreTicks = 0;
        m_restoreTimer.start(kRestoreFirstTickMillis);
    }
}

void RemovableDriveGuard::logStillOpen(int afterMillis) {
    const QStringList openFiles = openRemovableFiles();
    if (openFiles.isEmpty()) {
        qInfo() << "Removable drive going away: no file open on it after" << afterMillis << "ms";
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
        qInfo() << "Removable drive is back: reloading" << ejected.group << ejected.location
                << "at" << ejected.position << "(paused)";
        const QString group = ejected.group;
        const double position = ejected.position;
        auto pConnection = std::make_shared<QMetaObject::Connection>();
        *pConnection = connect(pPlayer,
                &BaseTrackPlayer::newTrackLoaded,
                this,
                [group, position, pConnection](TrackPointer pLoadedTrack) {
                    QObject::disconnect(*pConnection);
                    if (!pLoadedTrack) {
                        return;
                    }
                    // After the seek of the load itself (cue or intro)
                    QTimer::singleShot(100, [group, position]() {
                        ControlObject::set(ConfigKey(group, QStringLiteral("playposition")),
                                position);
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
