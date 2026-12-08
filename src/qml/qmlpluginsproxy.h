#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

namespace mixxx {
namespace qml {

/// Mixxx.Plugins: what the plugins compiled into the app (src/plugins) ask
/// of the QML interface. Empty when there are none.
class QmlPluginsProxy : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Plugins)
    QML_SINGLETON
    /// QML files (relative to the QML root), one Dashboard section each
    Q_PROPERTY(QStringList dashboardSections READ dashboardSections CONSTANT)
    /// Sidebar labels that must not be shown now
    Q_PROPERTY(QStringList hiddenLabels READ hiddenLabels NOTIFY hiddenLabelsChanged)
    /// group ("[Channel1]") -> {title, artist, progress, state, message} while a plugin gets the
    /// track of the deck (see PluginHost::loadingInfo)
    Q_PROPERTY(QVariantMap loadingInfo READ loadingInfo NOTIFY loadingInfoChanged)
    /// Progress of prefetchPlaylists(): {plugin, active, total, done, failed, skipped, running,
    /// pending, error} (see PluginHost::prefetchProgress); empty until one was started
    Q_PROPERTY(QVariantMap prefetchProgress READ prefetchProgress NOTIFY prefetchProgressChanged)
    /// How many songs of the playlists are not on the device yet and a plugin can get (see
    /// refreshPlaylistTracksMissing())
    Q_PROPERTY(int playlistTracksMissing READ playlistTracksMissing NOTIFY
                    playlistTracksMissingChanged)

  public:
    explicit QmlPluginsProxy(QObject* parent = nullptr);
    static QmlPluginsProxy* create(QQmlEngine* pQmlEngine, QJSEngine* pJsEngine);

    QStringList dashboardSections() const;
    QStringList hiddenLabels() const;
    QVariantMap loadingInfo() const;
    QVariantMap prefetchProgress() const;
    int playlistTracksMissing() const {
        return m_playlistTracksMissing;
    }

    /// A track of a library list was selected (file location): plugins may prefetch it
    Q_INVOKABLE void trackSelected(const QUrl& url);

    /// Gets and analyzes, in the background, the songs of these playlists (ids of the table
    /// Playlists; an empty list: every playlist that is not hidden) that the plugins have not
    /// got on the device yet (PluginHost::prefetchTracks). Returns how many songs were taken on
    /// (0 when none is missing, or the plugin refused: see its error text). The progress is in
    /// prefetchProgress
    Q_INVOKABLE int prefetchPlaylists(const QVariantList& playlistIds);
    /// Stops what prefetchPlaylists() started (the download running now may finish)
    Q_INVOKABLE void cancelPrefetch();
    /// Counts the songs of the playlists that are not on the device (playlistTracksMissing)
    Q_INVOKABLE void refreshPlaylistTracksMissing();

  signals:
    void hiddenLabelsChanged();
    void loadingInfoChanged();
    void prefetchProgressChanged();
    void playlistTracksMissingChanged();

  private:
    int m_playlistTracksMissing = 0;
};

} // namespace qml
} // namespace mixxx
