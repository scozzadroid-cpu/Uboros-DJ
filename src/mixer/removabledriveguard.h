#pragma once

#ifdef __ANDROID__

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

  private slots:
    void slotSigint();
    void slotRestoreTick();

  private:
    struct EjectedPlayer {
        QString group;
        QString location;
        double position;
        bool playing;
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
