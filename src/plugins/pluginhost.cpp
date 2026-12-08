#include "plugins/pluginhost.h"

#include "library/trackavailability.h"
#include "moc_pluginhost.cpp"
#include "util/logger.h"

namespace mixxx {
namespace plugins {

namespace {
const Logger kLogger("PluginHost");
} // namespace

PluginHost& PluginHost::instance() {
    static PluginHost host;
    return host;
}

void PluginHost::add(Plugin* pPlugin) {
    if (!pPlugin) {
        return;
    }
    pPlugin->setParent(this);
    m_plugins.append(pPlugin);
}

void PluginHost::init(UserSettingsPointer pConfig) {
    if (m_initialized) {
        return;
    }
    m_initialized = true;
    registerBuiltinPlugins(*this);
    for (Plugin* pPlugin : std::as_const(m_plugins)) {
        kLogger.info() << "plugin" << pPlugin->id();
        pPlugin->init(pConfig);
    }
}

QStringList PluginHost::dashboardSections() const {
    QStringList sections;
    for (const Plugin* pPlugin : m_plugins) {
        sections += pPlugin->dashboardSections();
    }
    return sections;
}

void PluginHost::setLabelHidden(const QString& label, bool hidden) {
    const bool wasHidden = m_hiddenLabels.contains(label);
    if (hidden == wasHidden) {
        return;
    }
    if (hidden) {
        m_hiddenLabels.append(label);
    } else {
        m_hiddenLabels.removeAll(label);
    }
    emit hiddenLabelsChanged();
}

void PluginHost::addPlaceholderRoot(const QString& path) {
    TrackAvailability::addPlaceholderRoot(path);
}

bool PluginHost::prepareTrack(const QString& group,
        const TrackPointer& pTrack,
        const std::function<void(TrackPointer)>& ready) {
    for (Plugin* pPlugin : std::as_const(m_plugins)) {
        if (pPlugin->prepareTrack(group, pTrack, ready)) {
            return true;
        }
    }
    return false;
}

void PluginHost::prefetchTrack(const QString& location) {
    for (Plugin* pPlugin : std::as_const(m_plugins)) {
        pPlugin->prefetchTrack(location);
    }
}

int PluginHost::prefetchTracks(const QStringList& locations) {
    int taken = 0;
    for (Plugin* pPlugin : std::as_const(m_plugins)) {
        taken += pPlugin->prefetchTracks(locations);
    }
    return taken;
}

void PluginHost::cancelPrefetch() {
    for (Plugin* pPlugin : std::as_const(m_plugins)) {
        pPlugin->cancelPrefetch();
    }
}

int PluginHost::missingTracks(const QStringList& locations) const {
    int missing = 0;
    for (const Plugin* pPlugin : m_plugins) {
        missing += pPlugin->missingTracks(locations);
    }
    return missing;
}

void PluginHost::setPrefetchProgress(const QVariantMap& progress) {
    if (m_prefetchProgress == progress) {
        return;
    }
    m_prefetchProgress = progress;
    emit prefetchProgressChanged();
}

void PluginHost::setLoadingInfo(const QString& group, const QVariantMap& info) {
    if (info.isEmpty()) {
        if (m_loadingInfo.remove(group) == 0) {
            return;
        }
    } else {
        if (m_loadingInfo.value(group).toMap() == info) {
            return;
        }
        m_loadingInfo.insert(group, info);
    }
    emit loadingInfoChanged();
}

#ifndef UBOROS_HAS_PLUGINS
void registerBuiltinPlugins(PluginHost&) {
}
#endif

} // namespace plugins
} // namespace mixxx
