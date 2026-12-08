#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <functional>

#include "preferences/usersettings.h"
#include "track/track_decl.h"

namespace mixxx {
namespace qml {
class QmlLibrarySource;
class QmlLibraryTrackListColumn;
} // namespace qml

namespace plugins {

/// A plugin is code that lives OUTSIDE this source tree (a folder with a
/// plugin.cmake, see cmake/UborosPlugins.cmake and docs in PLUGINS.md) and is
/// compiled into the app only when the folder is given with
/// -DUBOROS_PLUGINS_DIR=<folder>[;<folder>...]. Without it nothing of this
/// exists in the app: no thread, no timer, no QML. The host only offers the
/// few extension points below, so that a plugin never needs a change in the
/// files of this tree and both can be developed at the same time.
class Plugin : public QObject {
    Q_OBJECT
  public:
    explicit Plugin(QObject* parent = nullptr)
            : QObject(parent) {
    }

    /// Short lower case name, e.g. "example" (QML folder, settings group)
    virtual QString id() const = 0;

    /// Called once at start-up, before the QML interface is created. The
    /// plugin must stay idle (no threads, no timers, no network) until the
    /// user does something with it.
    virtual void init(UserSettingsPointer pConfig) {
        Q_UNUSED(pConfig)
    }

    /// Entries for the sidebar of the library, created when the sidebar is
    /// built. They are shown above the USB drives (Rekordbox source). The
    /// entry is hidden or shown later with PluginHost::setLabelHidden().
    virtual QList<qml::QmlLibrarySource*> createLibrarySources(QObject* parent,
            const QList<qml::QmlLibraryTrackListColumn*>& defaultColumns) {
        Q_UNUSED(parent)
        Q_UNUSED(defaultColumns)
        return {};
    }

    /// QML files, relative to the QML root (e.g. "Plugins/example/Dashboard.qml"):
    /// each one is a section at the end of the Dashboard (Dashboard > ...)
    virtual QStringList dashboardSections() const {
        return {};
    }

    /// Called before a track is loaded into a deck/sampler/preview deck ("group").
    /// A plugin whose tracks are not on the device yet (a streaming service)
    /// returns true and calls `ready` later, on the GUI thread, with the track
    /// to load (a track whose file now exists), or with null if it could not be
    /// got. Return false (default) to let the load go on at once.
    virtual bool prepareTrack(const QString& group,
            const TrackPointer& pTrack,
            const std::function<void(TrackPointer)>& ready) {
        Q_UNUSED(group)
        Q_UNUSED(pTrack)
        Q_UNUSED(ready)
        return false;
    }

    /// The user selected the track with this file location in a library list:
    /// a plugin may start getting it in the background (and analyze it).
    virtual void prefetchTrack(const QString& location) {
        Q_UNUSED(location)
    }

    /// The same for many tracks at once (the songs of the playlists): a plugin may get
    /// the ones that are not on the device yet in the background, a few at a time and behind
    /// whatever a deck waits for, and analyze them. Returns how many tracks it took on (0:
    /// none, or it does not do this). Unlike prefetchTrack(), nothing that was asked before is
    /// dropped. Progress: PluginHost::setPrefetchProgress().
    virtual int prefetchTracks(const QStringList& locations) {
        Q_UNUSED(locations)
        return 0;
    }

    /// Stops the work started by prefetchTracks() (a download already running may finish)
    virtual void cancelPrefetch() {
    }

    /// How many of these files are not on the device and could be got by prefetchTracks() now
    virtual int missingTracks(const QStringList& locations) const {
        Q_UNUSED(locations)
        return 0;
    }
};

class PluginHost : public QObject {
    Q_OBJECT
  public:
    static PluginHost& instance();

    /// Takes ownership
    void add(Plugin* pPlugin);
    /// Creates the plugins compiled in (registerBuiltinPlugins) and initializes them, once
    void init(UserSettingsPointer pConfig);

    const QList<Plugin*>& plugins() const {
        return m_plugins;
    }
    QStringList dashboardSections() const;

    /// Sidebar labels the library must not show now (e.g. "Example" until the
    /// user has signed in)
    QStringList hiddenLabels() const {
        return m_hiddenLabels;
    }
    void setLabelHidden(const QString& label, bool hidden);

    /// A folder where the plugin keeps tracks it can fetch: placeholders (hidden
    /// tracks whose file is not on the device yet) and tracks the user put in a
    /// playlist or a crate are never treated as missing files there (without this
    /// the start-up check takes them out of the lists). Declare it in
    /// Plugin::init(), and any new folder when it is chosen.
    void addPlaceholderRoot(const QString& path);

    /// See Plugin::prepareTrack(): true when a plugin took over the load
    bool prepareTrack(const QString& group,
            const TrackPointer& pTrack,
            const std::function<void(TrackPointer)>& ready);
    void prefetchTrack(const QString& location);
    /// See Plugin::prefetchTracks(): the sum of what the plugins took on
    int prefetchTracks(const QStringList& locations);
    void cancelPrefetch();
    /// See Plugin::missingTracks(): the sum for the plugins
    int missingTracks(const QStringList& locations) const;

    /// Progress of the work of prefetchTracks(): {plugin, active, total, done, failed, skipped,
    /// running, pending, error}. Empty until a plugin has started some. total = tracks taken
    /// on, done + failed + skipped of them are over, running are being got now, pending wait
    /// their turn; error says why the work stopped (empty when it did not)
    QVariantMap prefetchProgress() const {
        return m_prefetchProgress;
    }
    void setPrefetchProgress(const QVariantMap& progress);

    /// What a deck shows while a plugin gets its track (a panel over the info bar): group
    /// ("[Channel1]") -> {title, artist, progress (0..1, -1 = not known yet), state ("loading" or
    /// "error"), message}. Absent when the deck waits for nothing.
    QVariantMap loadingInfo() const {
        return m_loadingInfo;
    }
    /// An empty map clears it
    void setLoadingInfo(const QString& group, const QVariantMap& info);

  signals:
    void hiddenLabelsChanged();
    void loadingInfoChanged();
    void prefetchProgressChanged();

  private:
    PluginHost() = default;

    QList<Plugin*> m_plugins;
    QStringList m_hiddenLabels;
    QVariantMap m_loadingInfo;
    QVariantMap m_prefetchProgress;
    bool m_initialized = false;
};

/// Defined by the file CMake generates when plugins are configured
/// (UBOROS_HAS_PLUGINS), empty otherwise
void registerBuiltinPlugins(PluginHost& host);

} // namespace plugins
} // namespace mixxx
