#pragma once

#ifdef __ANDROID__

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QSet>
#include <QSocketNotifier>
#include <QString>
#include <QTimer>
#include <memory>

class PlayerManager;
class Library;

/// Keeps the app alive when a USB drive with open files goes away.
///
/// When the drive is unplugged (or the USB hub drops and re-enumerates),
/// vold sends SIGINT, then SIGTERM, then SIGKILL to every process that still
/// has files open on it (see util/androidsignals.h). On the SIGINT this
/// releases the files of the removable drives: the players (decks, samplers,
/// preview decks) that play from them are stopped and ejected, and the
/// background work on the drives (rekordbox pre-analysis and analysis export,
/// batch analysis) is stopped. When the file of an ejected player can be read
/// again (the drive is back), it is loaded again, paused, at the position it
/// had.
///
/// What stays open anyway (a leaked file, a thread blocked on the vanished
/// drive) is cut off by a thread of util/androidsignals before vold's
/// SIGKILL: the descriptors are replaced by /dev/null, the mappings by zeros.
/// This class logs what was open and what is left after that, and writes the
/// log out at once from the first signal on.
class RemovableDriveGuard : public QObject {
    Q_OBJECT
  public:
    RemovableDriveGuard(std::shared_ptr<PlayerManager> pPlayerManager,
            std::shared_ptr<Library> pLibrary,
            QObject* pParent = nullptr);
    ~RemovableDriveGuard() override;

    /// Paths of the files of this process that are open (fd) or mapped on a
    /// removable drive (/storage/<id>, not the internal storage)
    static QStringList openRemovableFiles();

    /// The same, one line per descriptor ("fd 57 /storage/...") or mapping
    /// ("map 7f12...-7f13... r--s /storage/..."), for the log
    static QStringList describeOpenRemovableFiles();

  private slots:
    void slotSignal();
    void slotRestoreTick();

  private:
    struct EjectedPlayer {
        QString group;
        QString location;
        double position;
        bool playing;
        // Playback speed (rate_ratio) and the time since the removal: a deck
        // that was playing goes on where the music would be by now
        double rateRatio = 1.0;
        QElapsedTimer sinceEjected;
    };

    void releaseRemovableDrives();
    void logStillOpen(int afterMillis);

    std::shared_ptr<PlayerManager> m_pPlayerManager;
    std::shared_ptr<Library> m_pLibrary;
    std::unique_ptr<QSocketNotifier> m_pSigintNotifier;
    QList<EjectedPlayer> m_ejected;
    QTimer m_restoreTimer;
    int m_restoreTicks;
};

#endif // __ANDROID__
