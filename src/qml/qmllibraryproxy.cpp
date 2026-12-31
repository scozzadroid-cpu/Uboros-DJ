#include "control/controlobject.h"
#include "qml/qmllibraryproxy.h"

#include <QAbstractItemModel>
#include <algorithm>
#include <QFileInfo>
#include <QQmlEngine>
#include <QSqlQuery>
#include <QUrl>

#include "analyzer/analyzerscheduledtrack.h"
#include "library/trackcollection.h"
#include "library/trackcollectionmanager.h"
#ifdef __ANDROID__
#include <QCoreApplication>
#include <QFuture>
#include <QJniObject>
#include <QtConcurrentRun>
#include <QtCore/private/qjnihelpers_p.h>
#include <functional>
#include <mutex>
#endif

#include "library/dao/playlistdao.h"
#include "library/favouritetracks.h"
#include "library/library.h"
#include "library/librarytablemodel.h"
#include "moc_qmllibraryproxy.cpp"
#include "preferences/replaygainsettings.h"
#include "qml/qmlconfigproxy.h"
#include "qml/qmllibraryproxy.h"
#include "qml/qmllibrarytracklistmodel.h"
#include "qmltrackproxy.h"
#include "track/track.h"
#include "util/androidstorage.h"
#include "util/storagevolume.h"
#include "util/assert.h"

namespace mixxx {
namespace qml {

#ifdef __ANDROID__
namespace {
/// The intents that arrive while the app runs. It listens from the moment the native
/// library is loaded: what comes before the interface is ready waits here.
class IntentInbox : public QtAndroidPrivate::NewIntentListener {
  public:
    using Receiver = std::function<void(const QJniObject&)>;

    IntentInbox() {
        QtAndroidPrivate::registerNewIntentListener(this);
    }

    /// Android main thread
    bool handleNewIntent(JNIEnv* pEnv, jobject intent) override {
        Q_UNUSED(pEnv);
        const QJniObject received(intent);
        const std::lock_guard<std::mutex> lock(m_mutex);
        if (m_receiver) {
            m_receiver(received);
        } else {
            m_waiting.append(received);
        }
        return false;
    }

    void setReceiver(Receiver receiver) {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_receiver = std::move(receiver);
        if (m_receiver) {
            for (const QJniObject& intent : std::as_const(m_waiting)) {
                m_receiver(intent);
            }
            m_waiting.clear();
        }
    }

  private:
    std::mutex m_mutex;
    Receiver m_receiver;
    QList<QJniObject> m_waiting;
};

// Never deleted: Android can call it until the process ends
IntentInbox* const s_pIntentInbox = new IntentInbox();

/// The songs sent by other apps ("Share", "Open with"): the intent that started the
/// app and the ones that arrive while it runs. The file is copied on a worker thread
/// (org.mixxx.SharedAudio); no deck is ever touched.
class SharedAudioReceiver : public QObject {
  public:
    explicit SharedAudioReceiver(QmlLibraryProxy* pLibrary)
            : QObject(pLibrary),
              m_pLibrary(pLibrary) {
        // Called on the main thread of Android
        s_pIntentInbox->setReceiver([this](const QJniObject& intent) {
            QMetaObject::invokeMethod(
                    this, [this, intent]() { receive(intent); }, Qt::QueuedConnection);
        });
        // Once: the interface can be loaded again
        static bool s_startIntentRead = false;
        if (!s_startIntentRead) {
            s_startIntentRead = true;
            const QJniObject activity = QNativeInterface::QAndroidApplication::context();
            receive(activity.callObjectMethod("getIntent", "()Landroid/content/Intent;"));
        }
    }
    ~SharedAudioReceiver() override {
        s_pIntentInbox->setReceiver({});
    }

  private:
    void receive(const QJniObject& intent) {
        if (!intent.isValid() ||
                !QJniObject::callStaticMethod<jboolean>("org/mixxx/SharedAudio",
                        "hasAudio",
                        "(Landroid/content/Intent;)Z",
                        intent.object<jobject>())) {
            return;
        }
        QtConcurrent::run([intent]() {
            const QJniObject context = QNativeInterface::QAndroidApplication::context();
            return QJniObject::callStaticObjectMethod("org/mixxx/SharedAudio",
                    "copy",
                    "(Landroid/content/Context;Landroid/content/Intent;)Ljava/lang/String;",
                    context.object<jobject>(),
                    intent.object<jobject>())
                    .toString();
        }).then(this, [this](const QString& path) { m_pLibrary->addRequest(path); });
    }

    QmlLibraryProxy* const m_pLibrary;
};
} // namespace
#endif

QmlLibraryProxy::QmlLibraryProxy(QObject* parent)
        : QObject(parent) {
    m_driveClock.start();
#ifdef __ANDROID__
    new SharedAudioReceiver(this);
#endif
}

QmlLibraryTrackListModel* QmlLibraryProxy::model() const {
    return make_qml_owned<QmlLibraryTrackListModel>(
            QList<QmlLibraryTrackListColumn*>{}, s_pLibrary->trackTableModel())
            .get();
}

void QmlLibraryProxy::analyze(const QmlTrackProxy* track) const {
    VERIFY_OR_DEBUG_ASSERT(track && track->internal()) {
        return;
    }
    emit s_pLibrary->analyzeTracks({track->internal()->getId()});
}

QVariantList QmlLibraryProxy::playlists() const {
    QVariantList out;
    if (!s_pLibrary || !s_pLibrary->trackCollectionManager()) {
        return out;
    }
    const PlaylistDAO& playlistDao =
            s_pLibrary->trackCollectionManager()->internalCollection()->getPlaylistDAO();
    QList<QPair<int, QString>> list = playlistDao.getPlaylists(PlaylistDAO::PLHT_NOT_HIDDEN);
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
        return QString::localeAwareCompare(a.second, b.second) < 0;
    });
    for (const auto& playlist : std::as_const(list)) {
        out.append(QVariantMap{{QStringLiteral("id"), playlist.first},
                {QStringLiteral("name"), playlist.second}});
    }
    return out;
}

bool QmlLibraryProxy::isInPlaylist(const QmlTrackProxy* track, int playlistId) const {
    if (!s_pLibrary || !s_pLibrary->trackCollectionManager() || !track || !track->internal()) {
        return false;
    }
    const PlaylistDAO& playlistDao =
            s_pLibrary->trackCollectionManager()->internalCollection()->getPlaylistDAO();
    return playlistDao.isTrackInPlaylist(track->internal()->getId(), playlistId);
}

bool QmlLibraryProxy::addToPlaylist(const QmlTrackProxy* track, int playlistId) const {
    if (!s_pLibrary || !s_pLibrary->trackCollectionManager() || !track || !track->internal() ||
            playlistId < 0) {
        return false;
    }
    const TrackId trackId = track->internal()->getId();
    if (!trackId.isValid()) {
        return false;
    }
    PlaylistDAO& playlistDao =
            s_pLibrary->trackCollectionManager()->internalCollection()->getPlaylistDAO();
    if (playlistDao.isTrackInPlaylist(trackId, playlistId)) {
        return false;
    }
    // The result of a plugin search is a hidden row (out of "All tracks"): in a playlist of
    // the user it must show. Shown first, so that the count of the playlist includes it
    s_pLibrary->trackCollectionManager()->unhideTracks({trackId});
    return playlistDao.appendTrackToPlaylist(trackId, playlistId);
}

int QmlLibraryProxy::createPlaylist(const QString& name) const {
    QString unique = name.trimmed();
    if (unique.isEmpty() || !s_pLibrary || !s_pLibrary->trackCollectionManager()) {
        return -1;
    }
    PlaylistDAO& playlistDao =
            s_pLibrary->trackCollectionManager()->internalCollection()->getPlaylistDAO();
    return playlistDao.createUniquePlaylist(&unique, PlaylistDAO::PLHT_NOT_HIDDEN);
}

void QmlLibraryProxy::addRequest(const QString& path) {
    if (path.isEmpty() || !s_pLibrary || !s_pLibrary->trackCollectionManager()) {
        emit requestFailed();
        return;
    }
    TrackCollectionManager* pTrackCollectionManager = s_pLibrary->trackCollectionManager();
    const TrackPointer pTrack =
            pTrackCollectionManager->getOrAddTrack(TrackRef::fromFilePath(path));
    const QString playlistName = QStringLiteral("Requests");
    PlaylistDAO& playlistDao = pTrackCollectionManager->internalCollection()->getPlaylistDAO();
    int playlistId = pTrack ? playlistDao.getPlaylistIdFromName(playlistName) : -1;
    if (pTrack && playlistId < 0) {
        playlistId = createPlaylist(playlistName);
    }
    if (playlistId < 0) {
        qWarning() << "Cannot add the shared file to the requests:" << path;
        emit requestFailed();
        return;
    }
    const TrackId trackId = pTrack->getId();
    pTrackCollectionManager->unhideTracks({trackId});
    // The same song sent twice is one row
    if (!playlistDao.isTrackInPlaylist(trackId, playlistId)) {
        playlistDao.appendTrackToPlaylist(trackId, playlistId);
    }
    const QString title = pTrack->getTitle();
    emit requestAdded(title.isEmpty() ? QFileInfo(path).completeBaseName() : title);
}

bool QmlLibraryProxy::isDriveMissing(const QString& fileUrl, int epoch) const {
    Q_UNUSED(epoch);
    const QString path = fileUrl.startsWith(QLatin1String("file:"))
            ? QUrl(fileUrl).toLocalFile()
            : fileUrl;
    const QLatin1String prefix("/storage/");
    if (!path.startsWith(prefix)) {
        return false;
    }
    const QString volume = path.mid(prefix.size()).section(QLatin1Char('/'), 0, 0);
    if (volume.isEmpty()) {
        return false;
    }
    constexpr qint64 kValidMs = 3000;
    const qint64 now = m_driveClock.isValid() ? m_driveClock.elapsed() : 0;
    const auto it = m_driveStates.constFind(volume);
    if (it != m_driveStates.constEnd() && m_driveClock.isValid() &&
            now - it->checkedAtMs < kValidMs) {
        return it->missing;
    }
    DriveState state;
    state.missing = !mixxx::missingStorageVolume(prefix + volume + QLatin1Char('/')).isEmpty();
    state.checkedAtMs = now;
    m_driveStates.insert(volume, state);
    return state.missing;
}

int QmlLibraryProxy::analyzeTracksWithoutBpm() const {
    VERIFY_OR_DEBUG_ASSERT(s_pLibrary) {
        return 0;
    }
    // Also the tracks that have a BPM (from rekordbox or the tags) but whose
    // loudness (ReplayGain) was never measured: the analysis computes only what
    // a track lacks, so they cost one decoding each, in the background, at the
    // lowest priority. (Tracks loaded on a deck get it when they are loaded.)
    const UserSettingsPointer pConfig = QmlConfigProxy::get();
    const bool wantReplayGain =
            !pConfig || ReplayGainSettings(pConfig).getReplayGainAnalyzerEnabled();
    QSqlQuery query(s_pLibrary->trackCollectionManager()->internalCollection()->database());
    query.prepare(QStringLiteral(
            // Not the tracks whose file is missing (a copy that was deleted, a drive that
            // is not connected): analyzing them only fails, hundreds of times at every start.
            // Tracks played lately first, never played last: the batch may be cut short at
            // any moment (a deck starts to play, the app is closed)
            "SELECT id FROM library WHERE mixxx_deleted=0 AND (bpm IS NULL OR bpm<=0") +
            (wantReplayGain ? QStringLiteral(" OR replaygain IS NULL OR replaygain<=0")
                            : QString()) +
            QStringLiteral(") AND location IN (SELECT id FROM track_locations WHERE fs_deleted=0) "
                           "ORDER BY (last_played_at IS NULL), last_played_at DESC, "
                           "timesplayed DESC"));
    if (!query.exec()) {
        qWarning() << "analyzeTracksWithoutBpm: query failed" << query.lastQuery();
        return 0;
    }
    QList<AnalyzerScheduledTrack> tracks;
    while (query.next()) {
        tracks.append(AnalyzerScheduledTrack(TrackId(query.value(0))));
    }
    qInfo() << "Analyzing" << tracks.size() << "track(s) without BPM"
            << (wantReplayGain ? "or loudness" : "");
    if (!tracks.isEmpty()) {
        emit s_pLibrary->analyzeTracks(tracks);
    }
    return static_cast<int>(tracks.size());
}

bool QmlLibraryProxy::importUsbDrives() const {
#ifdef __ANDROID__
    // The import takes the USB drives away from Android to read them
    // itself, also a drive that is mounted: a deck that plays from it would
    // lose its track. Never while a deck plays.
    for (int i = 1; i <= 8; ++i) {
        auto* pPlay = ControlObject::getControl(
                ConfigKey(QStringLiteral("[Channel%1]").arg(i), QStringLiteral("play")),
                ControlFlag::NoWarnIfMissing);
        if (!pPlay) {
            break;
        }
        if (pPlay->get() > 0) {
            qWarning() << "USB import refused: a deck is playing";
            return false;
        }
    }
    // Same folder as the one searched by RekordboxFeature
    const QString destRoot = mixxx::androidstorage::rekordboxImportRoot();
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    QJniObject::callStaticMethod<void>("org/mixxx/UsbImporter",
            "start",
            "(Landroid/content/Context;Ljava/lang/String;)V",
            context.object<jobject>(),
            QJniObject::fromString(destRoot).object<jstring>());
    return true;
#else
    return false;
#endif
}

// static
QmlLibraryProxy* QmlLibraryProxy::create(QQmlEngine* pQmlEngine, QJSEngine* pJsEngine) {
    // The implementation of this method is mostly taken from the code example
    // that shows the replacement for `qmlRegisterSingletonInstance()` when
    // using `QML_SINGLETON`.
    // https://doc.qt.io/qt-6/qqmlengine.html#QML_SINGLETON

    // The instance has to exist before it is used. We cannot replace it.
    VERIFY_OR_DEBUG_ASSERT(s_pLibrary) {
        qWarning() << "Library hasn't been registered yet";
        return nullptr;
    }
    // The tracks that already have a star (rating above 0), read once
    FavouriteTracks::instance()->load(
            s_pLibrary->trackCollectionManager()->internalCollection()->database());
    return new QmlLibraryProxy(pQmlEngine);
}

} // namespace qml
} // namespace mixxx
