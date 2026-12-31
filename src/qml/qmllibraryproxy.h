#pragma once
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <Qt>
#include <memory>

#include "qml_owned_ptr.h"
#include "qmllibrarytracklistmodel.h"

class Library;

namespace mixxx {
namespace qml {

class QmlTrackProxy;

class QmlLibraryProxy : public QObject {
    Q_OBJECT
    Q_PROPERTY(mixxx::qml::QmlLibraryTrackListModel* model READ model CONSTANT)
    QML_NAMED_ELEMENT(Library)
    QML_SINGLETON

  public:
    explicit QmlLibraryProxy(QObject* parent = nullptr);

    static QmlLibraryProxy* create(QQmlEngine* pQmlEngine, QJSEngine* pJsEngine);
    static void registerLibrary(std::shared_ptr<Library> pLibrary) {
        s_pLibrary = std::move(pLibrary);
    }

    static Library* get() {
        return s_pLibrary.get();
    }

    QmlLibraryTrackListModel* model() const;
    Q_INVOKABLE void analyze(const mixxx::qml::QmlTrackProxy* track) const;
    /// Android: copy the Rekordbox export of the connected USB drives to the
    /// internal storage (no root needed). Returns false where unsupported.
    Q_INVOKABLE bool importUsbDrives() const;
    /// Queues the analysis (BPM, key, beat grid...) of the library tracks
    /// that have no BPM yet. Returns the number of queued tracks.
    Q_INVOKABLE int analyzeTracksWithoutBpm() const;

    /// True when the file (a file:// URL or a path) is on a removable drive
    /// ("/storage/<name>/...") that is not mounted now: the library shows such
    /// tracks dimmed. Cached per drive for a few seconds (the rows ask often).
    /// `epoch` is not used: a QML binding passes a counter to ask again.
    Q_INVOKABLE bool isDriveMissing(const QString& fileUrl, int epoch = 0) const;

    /// The playlists a track can be added to (the user's own, not the hidden ones):
    /// [{id, name}] in the order of their names ("Add to playlists", 17/12/2026)
    Q_INVOKABLE QVariantList playlists() const;
    /// True when the playlist holds the track already
    Q_INVOKABLE bool isInPlaylist(const mixxx::qml::QmlTrackProxy* track, int playlistId) const;
    /// Adds the track at the end of the playlist. False when the playlist holds it already
    /// or on a failure
    Q_INVOKABLE bool addToPlaylist(const mixxx::qml::QmlTrackProxy* track, int playlistId) const;
    /// A new playlist (the name gets a number when it is taken): its id, -1 on a failure
    Q_INVOKABLE int createPlaylist(const QString& name) const;

    /// Android: a song sent by another app, copied to `path` (empty = it could not be
    /// copied), goes to the library and to the end of the playlist "Requests"
    void addRequest(const QString& path);

  signals:
    void requestAdded(const QString& title);
    void requestFailed();

  private:
    struct DriveState {
        qint64 checkedAtMs = 0;
        bool missing = false;
    };
    mutable QHash<QString, DriveState> m_driveStates;
    QElapsedTimer m_driveClock;

    static inline std::shared_ptr<Library> s_pLibrary;
};

} // namespace qml
} // namespace mixxx
