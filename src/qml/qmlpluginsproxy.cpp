#include "qml/qmlpluginsproxy.h"

#include <QSet>
#include <QSqlQuery>

#include "library/library.h"
#include "library/trackcollection.h"
#include "library/trackcollectionmanager.h"
#include "moc_qmlpluginsproxy.cpp"
#include "plugins/pluginhost.h"
#include "qml/qmllibraryproxy.h"

namespace mixxx {
namespace qml {

namespace {
/// The files of the tracks of the playlists with these ids (empty: every playlist that is not
/// hidden: no Auto DJ queue, no list a plugin keeps for itself), once each, in the order of the
/// playlists. Not the tracks that were removed from the library (mixxx_deleted)
QStringList playlistLocations(const QList<int>& playlistIds) {
    QStringList locations;
    Library* pLibrary = QmlLibraryProxy::get();
    if (pLibrary == nullptr) {
        return locations;
    }
    QString where = QStringLiteral("Playlists.hidden=0 AND library.mixxx_deleted=0");
    if (!playlistIds.isEmpty()) {
        QStringList ids;
        for (const int id : playlistIds) {
            ids.append(QString::number(id));
        }
        where += QStringLiteral(" AND Playlists.id IN (%1)").arg(ids.join(QLatin1Char(',')));
    }
    QSqlQuery query(pLibrary->trackCollectionManager()->internalCollection()->database());
    query.setForwardOnly(true);
    if (!query.exec(QStringLiteral(
                "SELECT track_locations.location FROM PlaylistTracks "
                "JOIN Playlists ON Playlists.id=PlaylistTracks.playlist_id "
                "JOIN library ON library.id=PlaylistTracks.track_id "
                "JOIN track_locations ON track_locations.id=library.location "
                "WHERE ") +
                where +
                QStringLiteral(" ORDER BY PlaylistTracks.playlist_id, PlaylistTracks.position"))) {
        qWarning() << "Plugins: playlist query failed" << query.lastError();
        return locations;
    }
    QSet<QString> seen;
    while (query.next()) {
        const QString location = query.value(0).toString();
        if (!location.isEmpty() && !seen.contains(location)) {
            seen.insert(location);
            locations.append(location);
        }
    }
    return locations;
}
} // namespace

QmlPluginsProxy::QmlPluginsProxy(QObject* parent)
        : QObject(parent) {
    connect(&plugins::PluginHost::instance(),
            &plugins::PluginHost::hiddenLabelsChanged,
            this,
            &QmlPluginsProxy::hiddenLabelsChanged);
    connect(&plugins::PluginHost::instance(),
            &plugins::PluginHost::loadingInfoChanged,
            this,
            &QmlPluginsProxy::loadingInfoChanged);
    connect(&plugins::PluginHost::instance(),
            &plugins::PluginHost::prefetchProgressChanged,
            this,
            &QmlPluginsProxy::prefetchProgressChanged);
}

QmlPluginsProxy* QmlPluginsProxy::create(QQmlEngine* pQmlEngine, QJSEngine*) {
    return new QmlPluginsProxy(pQmlEngine);
}

QStringList QmlPluginsProxy::dashboardSections() const {
    return plugins::PluginHost::instance().dashboardSections();
}

QStringList QmlPluginsProxy::hiddenLabels() const {
    return plugins::PluginHost::instance().hiddenLabels();
}

QVariantMap QmlPluginsProxy::loadingInfo() const {
    return plugins::PluginHost::instance().loadingInfo();
}

QVariantMap QmlPluginsProxy::prefetchProgress() const {
    return plugins::PluginHost::instance().prefetchProgress();
}

void QmlPluginsProxy::trackSelected(const QUrl& url) {
    if (url.isLocalFile()) {
        plugins::PluginHost::instance().prefetchTrack(url.toLocalFile());
    }
}

int QmlPluginsProxy::prefetchPlaylists(const QVariantList& playlistIds) {
    QList<int> ids;
    for (const QVariant& value : playlistIds) {
        bool ok = false;
        const int id = value.toInt(&ok);
        if (ok) {
            ids.append(id);
        }
    }
    if (ids.isEmpty() && !playlistIds.isEmpty()) {
        return 0; // ids were asked, none of them is a number: not "every playlist"
    }
    const QStringList locations = playlistLocations(ids);
    if (locations.isEmpty()) {
        return 0;
    }
    const int taken = plugins::PluginHost::instance().prefetchTracks(locations);
    refreshPlaylistTracksMissing();
    return taken;
}

void QmlPluginsProxy::cancelPrefetch() {
    plugins::PluginHost::instance().cancelPrefetch();
}

void QmlPluginsProxy::refreshPlaylistTracksMissing() {
    const int missing = plugins::PluginHost::instance().missingTracks(playlistLocations({}));
    if (missing != m_playlistTracksMissing) {
        m_playlistTracksMissing = missing;
        emit playlistTracksMissingChanged();
    }
}

} // namespace qml
} // namespace mixxx
