#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QThreadPool>
#include <atomic>
#include <memory>
#include <optional>

#include "track/keychroma.h"
#include "track/track_decl.h"

/// The keychroma::Profile of the tracks Key Sync works on (17/12/2026), worked
/// out once per track in the background: one whole decode at the lowest priority,
/// one track at a time (about 1 s for 6 minutes of music on a PC), kept in memory
/// for the last 64 tracks. Only asked for while Key Sync follows a deck, so
/// nothing runs for whoever does not use it.
class KeyChromaCache : public QObject {
    Q_OBJECT
  public:
    /// Lives on the GUI thread, made on first use
    static KeyChromaCache* instance();
    ~KeyChromaCache() override;

    /// The profile when it is ready; otherwise starts working it out (once) and
    /// returns nothing: profileReady() follows (also when it fails: then the
    /// profile is there and not valid)
    std::optional<mixxx::keychroma::Profile> profile(const TrackPointer& pTrack);

  signals:
    void profileReady(const QString& location);

  private:
    explicit KeyChromaCache(QObject* parent = nullptr);
    void store(const QString& location, const mixxx::keychroma::Profile& profile);

    QHash<QString, mixxx::keychroma::Profile> m_profiles;
    // Oldest first, for the limit
    QStringList m_order;
    QSet<QString> m_pending;
    QThreadPool m_pool;
    // Set when the app closes: a decode under way stops at its next block
    std::shared_ptr<std::atomic<bool>> m_pStop;
};
