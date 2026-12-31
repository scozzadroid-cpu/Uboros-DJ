#include "qml/qmlautomix.h"

#include <QRandomGenerator>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QVariantMap>
#include <algorithm>
#include <cmath>

#include "control/controlobject.h"
#include "library/library.h"
#include "library/trackcollection.h"
#include "library/trackcollectionmanager.h"
#include "mixer/basetrackplayer.h"
#include "mixer/playermanager.h"
#include "moc_qmlautomix.cpp"
#include "qml/automixstructure.h"
#include "qml/automixstructuretrack.h"
#include "qml/qmllibraryproxy.h"
#include "qml/qmlplayermanagerproxy.h"
#include "track/beats.h"
#include "track/keyutils.h"
#include "track/track.h"
#include "util/assert.h"
#include "util/logger.h"

namespace mixxx {
namespace qml {

namespace {

const Logger kLogger("AutoMix");

// What the DJ ticks in the popup of the choice are keys (text): "fav" = the tracks with the
// star (library.rating > 0), "pl:<id>" = a playlist of the app, "usb:<name>" = a playlist of
// a USB drive or the whole drive (the name in the rekordbox_playlists table, which lives
// while the drive is connected: the root name is the path of the drive, the playlists
// are "<path>-->name[-->name]")
const QString kFavouritesKey = QStringLiteral("fav");
const QString kPlaylistPrefix = QStringLiteral("pl:");
const QString kDrivePrefix = QStringLiteral("usb:");
const QString kDriveDelimiter = QStringLiteral("-->");

// For now Auto Mix picks from the tracks of USB drives only (09/12/2026, the DJ's decision: they
// are analysed and better kept than the ones on the phone). On Android a drive is mounted as
// /storage/<volume>; /storage/emulated is the phone itself. Other platforms: no restriction.
#ifdef Q_OS_ANDROID
const QString kDriveTracksSql = QStringLiteral(
        "track_locations.location LIKE '/storage/%' "
        "AND track_locations.location NOT LIKE '/storage/emulated/%' "
        "AND track_locations.location NOT LIKE '/storage/self/%'");
#else
const QString kDriveTracksSql = QStringLiteral("1");
#endif

/// A piece of SQL with its values (positional ?), so that no name of a file or a drive is
/// ever written in the text of the query
struct Condition {
    QString sql;
    QVariantList binds;
};

/// SQL condition on the library table (alias `library`) for the tracks of what is chosen
/// (the union of all the keys). The ids are integers made by QmlAutoMix.
Condition chosenTracksCondition(const QStringList& keys, const QString& library) {
    QStringList playlistIds;
    QStringList drives;
    bool favourites = false;
    for (const QString& key : keys) {
        if (key == kFavouritesKey) {
            favourites = true;
        } else if (key.startsWith(kPlaylistPrefix)) {
            playlistIds.append(QString::number(key.mid(kPlaylistPrefix.size()).toInt()));
        } else if (key.startsWith(kDrivePrefix)) {
            drives.append(key.mid(kDrivePrefix.size()));
        }
    }
    Condition result;
    QStringList conditions;
    if (!playlistIds.isEmpty()) {
        conditions.append(QStringLiteral("%1.id IN (SELECT track_id FROM PlaylistTracks "
                                         "WHERE playlist_id IN (%2))")
                                  .arg(library, playlistIds.join(QChar(','))));
    }
    if (favourites) {
        conditions.append(QStringLiteral("%1.rating>0").arg(library));
    }
    if (!drives.isEmpty()) {
        // The files of the playlists of the drives (RekordboxFeature keeps the tables while a
        // drive is connected); the tracks have to be in the library too (a drive is prepared
        // by itself when it is plugged: the tracks are imported with their analysis)
        QStringList marks;
        for (const QString& drive : drives) {
            marks.append(QStringLiteral("?"));
            result.binds.append(drive);
        }
        conditions.append(
                QStringLiteral("%1.location IN (SELECT tl_d.id FROM track_locations tl_d "
                               "WHERE tl_d.location IN (SELECT rl_d.location FROM "
                               "rekordbox_playlist_tracks pt_d JOIN rekordbox_playlists p_d "
                               "ON p_d.id=pt_d.playlist_id JOIN rekordbox_library rl_d "
                               "ON rl_d.id=pt_d.track_id WHERE p_d.name IN (%2)))")
                        .arg(library, marks.join(QChar(','))));
    }
    result.sql = conditions.isEmpty()
            ? QStringLiteral("1")
            : QStringLiteral("(%1)").arg(conditions.join(QStringLiteral(" OR ")));
    return result;
}

constexpr int kTickMs = 25;
// No fitting track in the library: when to look again
constexpr int kRetryChoiceMs = 15000;
// The next track is not loaded and analyzed after this long: take another
constexpr int kWaitNextMs = 45000;
// A new choice of playlists replaces the waiting track after this pause, unless the
// playing track ends within kKeepNextSeconds (a new one would not be loaded in time)
constexpr int kReconsiderMs = 700;
constexpr double kKeepNextSeconds = 25;
// The song structure needs the finished waveform of the next track: waited for
// this long, then the old mix points are used
constexpr int kWaitStructureMs = 6000;
// The detector's own confidence (0..1) from which its mix points are used
// (>= 0.5 was right on 95% of the test tracks, and on 64% of them it was that sure)
constexpr double kMinStructureConfidence = 0.5;
constexpr double kMixBeats = 32;
// The length of the blend follows how well the two keys fit (multiples of half a
// phrase): the same key and almost the same tempo can take its time (64), a
// different but compatible key gets the usual 32, and a key that is unknown or has
// to be shifted (KSYNC) the shortest (16): two harmonies that do not match must not
// overlap for long when nobody rides the EQ
constexpr int kShortMixBeats = 16;
constexpr int kLongMixBeats = 64;
constexpr double kLongMixTempoDifference = 0.04; // 4%
// Echo out of the outgoing track at the end of the mix, then its tail
constexpr double kEchoOutBeat = 30;
constexpr double kEchoTailBeats = 4;
constexpr int kPhraseBeats = 16;
constexpr double kMaxTempoDifference = 0.08; // 8%
// After a mix the track goes back to its own tempo in this many beats (more when it is
// further away than kMaxTempoDifference: a track loaded by the DJ)
constexpr double kTempoReturnBeats = 32;
// The rate is off by more than this from what was set (sync rounds it): the DJ moved it
constexpr double kTempoMovedByDj = 0.0004;
constexpr int kMaxKeyShift = 2;              // semitones
constexpr int kNumStems = 4;
// NI stem order
constexpr int kDrums = 0;
constexpr int kBass = 1;
constexpr int kMelody = 2;
constexpr int kVocals = 3;

double ramp(double t, double from, double to) {
    if (t <= from) {
        return 0;
    }
    if (t >= to) {
        return 1;
    }
    return (t - from) / (to - from);
}

QString deviceRoot(const QString& location) {
    // /storage/XXXX-XXXX/... (USB drive) or the parent folder of the track
    if (location.startsWith(QStringLiteral("/storage/")) &&
            !location.startsWith(QStringLiteral("/storage/emulated/"))) {
        const int slash = location.indexOf(QChar('/'), 9);
        if (slash > 0) {
            return location.left(slash + 1);
        }
    }
    const int slash = location.lastIndexOf(QChar('/'));
    return slash > 0 ? location.left(slash + 1) : QString();
}

QString keyText(track::io::key::ChromaticKey key) {
    return KeyUtils::keyToString(key, KeyUtils::KeyNotation::Lancelot);
}

} // namespace

struct QmlAutoMix::Deck {
    explicit Deck(const QString& g)
            : group(g),
              play(g, QStringLiteral("play")),
              playposition(g, QStringLiteral("playposition")),
              trackSamples(g, QStringLiteral("track_samples")),
              trackLoaded(g, QStringLiteral("track_loaded")),
              bpm(g, QStringLiteral("bpm")),
              fileBpm(g, QStringLiteral("file_bpm")),
              rateRatio(g, QStringLiteral("rate_ratio")),
              key(g, QStringLiteral("key")),
              volume(g, QStringLiteral("volume")),
              syncEnabled(g, QStringLiteral("sync_enabled")),
              quantize(g, QStringLiteral("quantize")),
              keylock(g, QStringLiteral("keylock")),
              pitchAdjust(g, QStringLiteral("pitch_adjust")),
              keySync(g, QStringLiteral("key_sync_enabled")),
              stemCount(g, QStringLiteral("stem_count")),
              stemsReady(g, QStringLiteral("stems_ready")),
              stemProgress(g, QStringLiteral("stem_progress")),
              introStart(g, QStringLiteral("intro_start_position")),
              outroStart(g, QStringLiteral("outro_start_position")),
              cuePoint(g, QStringLiteral("cue_point")),
              filter(QStringLiteral("[QuickEffectRack1_") + g + QStringLiteral("]"),
                      QStringLiteral("super1")),
              // PAD FX unit of the deck (unit 2 = deck 1, unit 3 = deck 2),
              // slot 1 = Echo: free for Auto Mix, BEAT FX stays the DJ's
              echo(g == QStringLiteral("[Channel1]")
                              ? QStringLiteral("[EffectRack1_EffectUnit2_Effect1]")
                              : QStringLiteral("[EffectRack1_EffectUnit3_Effect1]"),
                      QStringLiteral("enabled")),
              eqLow(QStringLiteral("[EqualizerRack1_") + g + QStringLiteral("_Effect1]"),
                      QStringLiteral("parameter1")),
              eqMid(QStringLiteral("[EqualizerRack1_") + g + QStringLiteral("_Effect1]"),
                      QStringLiteral("parameter2")),
              eqHigh(QStringLiteral("[EqualizerRack1_") + g + QStringLiteral("_Effect1]"),
                      QStringLiteral("parameter3")),
              stems{PollingControlProxy(g.chopped(1) + QStringLiteral("_Stem1]"),
                            QStringLiteral("volume")),
                      PollingControlProxy(g.chopped(1) + QStringLiteral("_Stem2]"),
                              QStringLiteral("volume")),
                      PollingControlProxy(g.chopped(1) + QStringLiteral("_Stem3]"),
                              QStringLiteral("volume")),
                      PollingControlProxy(g.chopped(1) + QStringLiteral("_Stem4]"),
                              QStringLiteral("volume"))},
              stemMutes{PollingControlProxy(g.chopped(1) + QStringLiteral("_Stem1]"),
                                QStringLiteral("mute")),
                      PollingControlProxy(g.chopped(1) + QStringLiteral("_Stem2]"),
                              QStringLiteral("mute")),
                      PollingControlProxy(g.chopped(1) + QStringLiteral("_Stem3]"),
                              QStringLiteral("mute")),
                      PollingControlProxy(g.chopped(1) + QStringLiteral("_Stem4]"),
                              QStringLiteral("mute"))} {
    }

    TrackPointer track(const std::shared_ptr<PlayerManager>& pPlayerManager) const {
        BaseTrackPlayer* pPlayer = pPlayerManager->getPlayer(group);
        return pPlayer ? pPlayer->getLoadedTrack() : TrackPointer();
    }
    bool isPlaying() const {
        return play.toBool() && trackLoaded.toBool();
    }
    // Stems for a whole mix. Nearly every track has the four slots (instant stems),
    // also when nothing was ever separated: until a part is, the whole track sounds in
    // the second slot and the others are silent. stem_progress is -1 for real stem
    // files and sidecars (all there), else the share separated so far.
    bool hasUsableStems() const {
        if (stemCount.get() < kNumStems || stemsReady.get() <= 0) {
            return false;
        }
        const double progress = stemProgress.get();
        return progress < 0 || progress >= 0.999;
    }
    // Three stems: bass and melody together in the second slot, the third one is
    // silent and has no label
    static bool stemsHaveMelodyWithBass(const TrackPointer& pTrack) {
        if (!pTrack) {
            return false;
        }
        const auto infos = pTrack->getStemInfo();
        return infos.size() >= kNumStems && infos.at(kMelody).getLabel().isEmpty();
    }
    // Current position in frames
    double frame() const {
        return playposition.get() * trackSamples.get() / 2;
    }
    void seekToFrame(double frame) {
        const double samples = trackSamples.get();
        if (samples > 0) {
            playposition.set(std::clamp(frame * 2 / samples, 0.0, 1.0));
        }
    }

    QString group;
    PollingControlProxy play;
    PollingControlProxy playposition;
    PollingControlProxy trackSamples;
    PollingControlProxy trackLoaded;
    PollingControlProxy bpm;
    PollingControlProxy fileBpm;
    PollingControlProxy rateRatio;
    PollingControlProxy key;
    PollingControlProxy volume;
    PollingControlProxy syncEnabled;
    PollingControlProxy quantize;
    PollingControlProxy keylock;
    PollingControlProxy pitchAdjust;
    // KSYNC (KeySyncFollower): armed, the incoming track may be shifted
    PollingControlProxy keySync;
    PollingControlProxy stemCount;
    PollingControlProxy stemsReady;
    PollingControlProxy stemProgress;
    PollingControlProxy introStart;
    PollingControlProxy outroStart;
    PollingControlProxy cuePoint;
    PollingControlProxy filter;
    PollingControlProxy echo;
    PollingControlProxy eqLow;
    PollingControlProxy eqMid;
    PollingControlProxy eqHigh;
    PollingControlProxy stems[kNumStems];
    PollingControlProxy stemMutes[kNumStems];
    QString loadedLocation; // what Auto Mix loaded here
    QString replacedLocation; // what was on the deck before: still there while it loads
    double startFrame = 0;  // where the next track starts (intro/first beat)

    // Song structure of the loaded track (see AutoMixStructure), made once per
    // track. False while the waveform is not complete yet (try again later).
    bool computeStructure(const TrackPointer& pTrack) {
        const QString location = pTrack ? pTrack->getLocation() : QString();
        if (location.isEmpty()) {
            return false;
        }
        if (structureFor == location) {
            return true;
        }
        const auto input = fromTrack(pTrack);
        if (!input) {
            return false;
        }
        structure = AutoMixStructure().analyze(*input);
        beatTimes = input->beats;
        sampleRate = pTrack->getSampleRate().toDouble();
        structureFor = location;
        kLogger.info() << "Structure of" << location << "confidence" << structure.confidence
                       << "phrase" << structure.phrase16 << "mix in" << structure.mixIn
                       << "mix out" << structure.mixOut << "of" << beatTimes.size()
                       << "beats";
        return true;
    }
    // Sure enough to be followed (needs computeStructure() first)
    bool structureTrusted() const {
        return structure.valid() && structure.confidence >= kMinStructureConfidence;
    }
    // Position of beat `index` of the structure's beat list, in frames
    double structureFrame(int index) const {
        return beatTimes[static_cast<std::size_t>(index)] * sampleRate;
    }
    bool structureHasBeat(int index) const {
        return index >= 0 && static_cast<std::size_t>(index) < beatTimes.size();
    }
    QString structureFor;
    AutoMixStructure::Result structure;
    std::vector<double> beatTimes;
    double sampleRate = 0;
};

QmlAutoMix::QmlAutoMix(QObject* parent)
        : QObject(parent),
          m_pPlayerManager(QmlPlayerManagerProxy::playerManager()),
          m_crossfader(QStringLiteral("[Master]"), QStringLiteral("crossfader")) {
    m_decks[0] = std::make_unique<Deck>(QStringLiteral("[Channel1]"));
    m_decks[1] = std::make_unique<Deck>(QStringLiteral("[Channel2]"));
    m_timer.setInterval(kTickMs);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &QmlAutoMix::tick);
    // Ticking several playlists in a row is one change: the waiting track is
    // replaced once, a moment after the last tick
    m_reconsiderTimer.setSingleShot(true);
    m_reconsiderTimer.setInterval(kReconsiderMs);
    connect(&m_reconsiderTimer, &QTimer::timeout, this, &QmlAutoMix::reconsiderNext);
    m_status = tr("Auto Mix off");
}

QmlAutoMix::~QmlAutoMix() = default;

QmlAutoMix* QmlAutoMix::create(QQmlEngine* pQmlEngine, QJSEngine* pJsEngine) {
    Q_UNUSED(pJsEngine);
    VERIFY_OR_DEBUG_ASSERT(QmlPlayerManagerProxy::playerManager() && QmlLibraryProxy::get()) {
        qWarning() << "AutoMix: PlayerManager or Library not registered yet";
        return nullptr;
    }
    return new QmlAutoMix(pQmlEngine);
}

void QmlAutoMix::setStatus(const QString& status) {
    if (status == m_status) {
        return;
    }
    m_status = status;
    kLogger.info() << status;
    emit statusChanged(status);
}

void QmlAutoMix::setStructureMix(bool enabled) {
    if (enabled == m_structureMix) {
        return;
    }
    m_structureMix = enabled;
    emit structureMixChanged();
}

QVariantList QmlAutoMix::playlists() const {
    QVariantList keys;
    for (const QString& key : m_choices) {
        keys.append(key);
    }
    return keys;
}

QVariantList QmlAutoMix::availableSources() {
    // Rows for the popup: {kind: "item"|"header", key, name, tracks, group}. An item with
    // group "" stands alone; the others belong to the header with the same group
    QVariantList list;
    QSet<QString> existing;
    const auto addItem = [&](const QString& key,
                                 const QString& name,
                                 int tracks,
                                 const QString& group) {
        QVariantMap entry;
        entry.insert(QStringLiteral("kind"), QStringLiteral("item"));
        entry.insert(QStringLiteral("key"), key);
        entry.insert(QStringLiteral("name"), name);
        entry.insert(QStringLiteral("tracks"), tracks);
        entry.insert(QStringLiteral("group"), group);
        list.append(entry);
        existing.insert(key);
    };
    const auto addHeader = [&](const QString& group, const QString& name) {
        QVariantMap entry;
        entry.insert(QStringLiteral("kind"), QStringLiteral("header"));
        entry.insert(QStringLiteral("group"), group);
        entry.insert(QStringLiteral("name"), name);
        list.append(entry);
    };
    Library* pLibrary = QmlLibraryProxy::get();
    QSqlDatabase database = pLibrary->trackCollectionManager()->internalCollection()->database();

    // The USB drives that are connected: the whole drive and each playlist of it
    struct DriveItem {
        QString key;
        QString name;
        int tracks;
    };
    struct Drive {
        QString label;
        QList<DriveItem> items;
    };
    QMap<QString, Drive> drives; // by path of the drive
    QSqlQuery driveQuery(database);
    if (driveQuery.exec(QStringLiteral(
                "SELECT p.name, (SELECT COUNT(*) FROM rekordbox_playlist_tracks pt "
                "WHERE pt.playlist_id=p.id), "
                "(SELECT rl.device FROM rekordbox_library rl JOIN rekordbox_playlist_tracks pt2 "
                "ON pt2.track_id=rl.id WHERE pt2.playlist_id=p.id LIMIT 1) "
                "FROM rekordbox_playlists p ORDER BY p.name COLLATE NOCASE"))) {
        while (driveQuery.next()) {
            const QString name = driveQuery.value(0).toString();
            const int tracks = driveQuery.value(1).toInt();
            if (tracks <= 0) {
                continue; // folders of playlists, empty playlists
            }
            const QString root = name.section(kDriveDelimiter, 0, 0);
            Drive& drive = drives[root];
            if (name == root) {
                const QString device = driveQuery.value(2).toString();
                drive.label = device.isEmpty() ? root.section(QLatin1Char('/'), -1) : device;
                drive.items.prepend({kDrivePrefix + name, tr("Whole drive"), tracks});
            } else {
                QString shown = name.mid(root.size() + kDriveDelimiter.size());
                shown.replace(kDriveDelimiter, QStringLiteral(" \u203a "));
                drive.items.append({kDrivePrefix + name, shown, tracks});
            }
        }
    }
    // (the tables do not exist when the rekordbox feature is off: the query fails, no drives)
    for (auto it = drives.cbegin(); it != drives.cend(); ++it) {
        const QString group = kDrivePrefix + it.key();
        const QString label = it.value().label.isEmpty()
                ? it.key().section(QLatin1Char('/'), -1)
                : it.value().label;
        addHeader(group, tr("USB") + QStringLiteral(" \u00b7 ") + label);
        for (const DriveItem& item : it.value().items) {
            addItem(item.key, item.name, item.tracks, group);
        }
    }

    // A drive that went away takes its choices with it: they would match nothing
    const QStringList before = m_choices;
    m_choices.removeIf([&existing](const QString& key) {
        return key.startsWith(kDrivePrefix) && !existing.contains(key);
    });
    if (m_choices != before) {
        m_noChoice.invalidate();
        emit playlistsChanged();
    }
    return list;
}

void QmlAutoMix::setPlaylistSelected(const QString& key, bool selected) {
    setKeysSelected({key}, selected);
}

void QmlAutoMix::setKeysSelected(const QStringList& keys, bool selected) {
    bool changed = false;
    for (const QString& key : keys) {
        if (selected == m_choices.contains(key)) {
            continue;
        }
        if (selected) {
            m_choices.append(key);
        } else {
            m_choices.removeAll(key);
        }
        changed = true;
    }
    if (!changed) {
        return;
    }
    // A new choice is a new start: the next track is looked for again at once
    m_noChoice.invalidate();
    emit playlistsChanged();
    m_reconsiderTimer.start();
}

void QmlAutoMix::clearPlaylists() {
    if (m_choices.isEmpty()) {
        return;
    }
    m_choices.clear();
    m_noChoice.invalidate();
    emit playlistsChanged();
    m_reconsiderTimer.start();
}

bool QmlAutoMix::inChosenPlaylists(const QString& location) const {
    if (m_choices.isEmpty()) {
        return true;
    }
    Library* pLibrary = QmlLibraryProxy::get();
    QSqlQuery query(pLibrary->trackCollectionManager()->internalCollection()->database());
    const Condition condition = chosenTracksCondition(m_choices, QStringLiteral("library"));
    query.prepare(QStringLiteral(
                          "SELECT 1 FROM library JOIN track_locations tl "
                          "ON library.location=tl.id "
                          "WHERE tl.location=? AND %1 LIMIT 1")
                    .arg(condition.sql));
    query.addBindValue(location);
    for (const QVariant& value : condition.binds) {
        query.addBindValue(value);
    }
    return query.exec() && query.next();
}

void QmlAutoMix::reconsiderNext() {
    // Everything is allowed again: what waits stays
    if (!m_active || m_choices.isEmpty()) {
        return;
    }
    if (m_state != State::WaitingForNext && m_state != State::Ready) {
        return;
    }
    Deck* pNext = m_pPending;
    if (!pNext || pNext->loadedLocation.isEmpty() || pNext->isPlaying()) {
        return;
    }
    Deck* pPlaying = playingDeck();
    if (pPlaying == pNext || inChosenPlaylists(pNext->loadedLocation)) {
        return;
    }
    if (pPlaying) {
        // Too near the end to load another one in time: the waiting track stays
        const TrackPointer pTrack = pPlaying->track(m_pPlayerManager);
        const auto sampleRate = pTrack ? pTrack->getSampleRate() : audio::SampleRate();
        if (!sampleRate.isValid() ||
                (pPlaying->trackSamples.get() / 2 - pPlaying->frame()) / sampleRate.value() <
                        kKeepNextSeconds) {
            return;
        }
    }
    const QString waiting = pNext->loadedLocation;
    // Nothing fits in the chosen playlists (yet): the waiting track stays and the
    // usual fallback to all the tracks of the drives happens when the next one is chosen
    if (loadNextTrack(pPlaying, pNext, false)) {
        kLogger.info() << "Chosen playlists changed: replacing the waiting track" << waiting;
        m_usedLocations.remove(waiting);
        m_pPending = pNext;
        m_waiting.start();
        m_noChoice.invalidate();
        m_state = State::WaitingForNext;
    }
}

QmlAutoMix::Deck* QmlAutoMix::playingDeck() const {
    // The louder playing deck if both play
    Deck* pBest = nullptr;
    for (const auto& pDeck : m_decks) {
        if (pDeck->isPlaying() && (!pBest || pDeck->volume.get() > pBest->volume.get())) {
            pBest = pDeck.get();
        }
    }
    return pBest;
}

QmlAutoMix::Deck* QmlAutoMix::otherDeck(const Deck* pDeck) const {
    return pDeck == m_decks[0].get() ? m_decks[1].get() : m_decks[0].get();
}

void QmlAutoMix::setActive(bool active) {
    if (active == m_active) {
        return;
    }
    m_active = active;
    m_pReturning = nullptr;
    if (active) {
        m_state = State::Idle;
        m_noChoice.invalidate();
        m_pPending = nullptr;
        m_usedLocations.clear();
        connectLoadFailed();
        // The crossfader must not hide one of the decks
        m_crossfader.set(0);
        for (const auto& pDeck : m_decks) {
            pDeck->loadedLocation.clear();
            const TrackPointer pTrack = pDeck->track(m_pPlayerManager);
            if (pTrack) {
                m_usedLocations.insert(pTrack->getLocation());
            }
        }
        startPlaybackIfIdle();
        m_timer.start();
        setStatus(tr("Auto Mix on"));
    } else {
        m_timer.stop();
        if (m_state == State::Mixing) {
            releaseTransition();
        }
        for (const auto& pDeck : m_decks) {
            if (!pDeck->isPlaying()) {
                resetDeckMix(pDeck.get());
            }
        }
        m_state = State::Idle;
        setStatus(tr("Auto Mix off"));
    }
    // KeySyncFollower stays out of the way while Auto Mix runs
    ControlObject::set(ConfigKey(QStringLiteral("[AutoMix]"), QStringLiteral("active")),
            active ? 1.0 : 0.0);
    emit activeChanged(active);
}

void QmlAutoMix::connectLoadFailed() {
    // Not in the constructor: the decks may not be there yet
    if (m_loadFailedConnected) {
        return;
    }
    for (const auto& pDeck : m_decks) {
        if (!m_pPlayerManager->getPlayer(pDeck->group)) {
            return;
        }
    }
    m_loadFailedConnected = true;
    for (const auto& pDeck : m_decks) {
        connect(m_pPlayerManager->getPlayer(pDeck->group),
                &BaseTrackPlayer::loadFailed,
                this,
                [this, pFailed = pDeck.get()]() {
                    if (m_active && m_state == State::WaitingForNext && m_pPending == pFailed) {
                        m_loadFailed = true;
                    }
                });
    }
}

void QmlAutoMix::resetDeckMix(Deck* pDeck) {
    pDeck->volume.set(1.0);
    pDeck->filter.set(0.5);
    pDeck->echo.set(0);
    pDeck->eqLow.set(pDeck->eqLow.getDefault());
    pDeck->eqMid.set(pDeck->eqMid.getDefault());
    pDeck->eqHigh.set(pDeck->eqHigh.getDefault());
    for (int i = 0; i < kNumStems; ++i) {
        pDeck->stems[i].set(1.0);
        pDeck->stemMutes[i].set(0);
    }
}

void QmlAutoMix::startPlaybackIfIdle() {
    if (playingDeck()) {
        return;
    }
    // Nothing plays: play a loaded deck, or load a track on deck 1
    for (const auto& pDeck : m_decks) {
        if (pDeck->trackLoaded.toBool()) {
            resetDeckMix(pDeck.get());
            otherDeck(pDeck.get())->volume.set(0);
            pDeck->play.set(1);
            return;
        }
    }
    if (tryLoadNext(nullptr, m_decks[0].get())) {
        m_state = State::WaitingForNext;
    }
}

bool QmlAutoMix::tryLoadNext(Deck* pPlaying, Deck* pNext) {
    // Choosing reads the whole library (GUI thread): when nothing fits, ask
    // again every now and then, not at every tick
    if (m_noChoice.isValid() && !m_noChoice.hasExpired(kRetryChoiceMs)) {
        return false;
    }
    if (!loadNextTrack(pPlaying, pNext)) {
        m_noChoice.start();
        return false;
    }
    m_noChoice.invalidate();
    m_pPending = pNext;
    m_waiting.start();
    return true;
}

bool QmlAutoMix::keySyncArmed() const {
    for (const auto& pDeck : m_decks) {
        if (pDeck->keySync.toBool()) {
            return true;
        }
    }
    return false;
}

bool QmlAutoMix::loadNextTrack(Deck* pPlaying, Deck* pNext, bool allowFallback) {
    struct Choice {
        QString location;
        double score;
        int keyShift;
        int mixBeats;
    };
    QString root;
    double refBpm = 0;
    auto refKey = track::io::key::INVALID;
    if (pPlaying) {
        const TrackPointer pTrack = pPlaying->track(m_pPlayerManager);
        if (pTrack) {
            root = deviceRoot(pTrack->getLocation());
        }
        // The tempo it will have when the next track comes in
        refBpm = pPlaying == m_pReturning ? pPlaying->fileBpm.get() : pPlaying->bpm.get();
        refKey = KeyUtils::keyFromNumericValue(pPlaying->key.get());
    }

    Library* pLibrary = QmlLibraryProxy::get();
    const QSqlDatabase database =
            pLibrary->trackCollectionManager()->internalCollection()->database();
    QList<Choice> choices;
    const int maxKeyShift = keySyncArmed() ? kMaxKeyShift : 0;
    // The tracks that fit, from the chosen playlists or from all the tracks of the drives
    const auto collect = [&](bool onlyChosenPlaylists) {
        QString sql = QStringLiteral(
                "SELECT track_locations.location, library.bpm, library.key_id "
                "FROM library JOIN track_locations ON library.location=track_locations.id "
                "WHERE library.mixxx_deleted=0 AND track_locations.fs_deleted=0 "
                "AND library.played=0 AND library.bpm>0 AND ");
        sql += kDriveTracksSql;
        Condition condition;
        if (onlyChosenPlaylists) {
            condition = chosenTracksCondition(m_choices, QStringLiteral("library"));
            sql += QStringLiteral(" AND ") + condition.sql;
        }
        QSqlQuery query(database);
        query.prepare(sql);
        for (const QVariant& value : std::as_const(condition.binds)) {
            query.addBindValue(value);
        }
        if (!query.exec()) {
            kLogger.warning() << "Track query failed" << query.lastError();
            return;
        }
        while (query.next()) {
            const QString location = query.value(0).toString();
            if (m_usedLocations.contains(location)) {
                continue;
            }
            const double bpm = query.value(1).toDouble();
            const auto key = KeyUtils::keyFromNumericValue(query.value(2).toDouble());
            double score = 0;
            int keyShift = 0;
            if (!root.isEmpty() && !location.startsWith(root)) {
                score += 3; // other folder/drive
            }
            // Almost the same tempo as it is (not half/double): a long mix may fit
            bool sameTempo = false;
            if (refBpm > 0) {
                // Also half/double tempo
                double best = 10;
                for (double factor : {0.5, 1.0, 2.0}) {
                    best = std::min(best, std::fabs(refBpm / (bpm * factor) - 1));
                }
                if (best > kMaxTempoDifference) {
                    continue;
                }
                score += best * 40; // 1 point every 2.5%
                sameTempo = std::fabs(refBpm / bpm - 1) <= kLongMixTempoDifference;
            }
            int mixBeats = static_cast<int>(kMixBeats);
            if (refKey == track::io::key::INVALID) {
                mixBeats = kShortMixBeats; // no key to compare with
            } else {
                if (key == track::io::key::INVALID) {
                    score += 4;
                    mixBeats = kShortMixBeats;
                } else {
                    const QList<track::io::key::ChromaticKey> compatible =
                            KeyUtils::getCompatibleKeys(refKey);
                    int bestShift = 99;
                    // A key shift is made only when KSYNC is armed: without it only the
                    // tracks that are compatible as they are come in
                    for (int shift = -maxKeyShift; shift <= maxKeyShift; ++shift) {
                        if (compatible.contains(KeyUtils::scaleKeySteps(key, shift)) &&
                                std::abs(shift) < std::abs(bestShift)) {
                            bestShift = shift;
                        }
                    }
                    if (bestShift == 99) {
                        continue; // never clashing keys
                    }
                    keyShift = bestShift;
                    score += std::abs(bestShift) * 1.5;
                    const bool sameKey = KeyUtils::scaleKeySteps(key, bestShift) == refKey;
                    if (sameKey) {
                        score -= 0.5; // same key
                    }
                    // The same key as it is (not shifted) at almost the same tempo can
                    // take the longest blend; a key that had to be shifted the shortest;
                    // a compatible different key keeps the usual one
                    if (bestShift != 0) {
                        mixBeats = kShortMixBeats;
                    } else if (sameKey && sameTempo) {
                        mixBeats = kLongMixBeats;
                    }
                }
            }
            // A little variety among equally good tracks
            score += QRandomGenerator::global()->bounded(1.0);
            choices.append({location, score, keyShift, mixBeats});
        }
    };
    // Chosen playlists first: the whole pool at once, not one after the other.
    // When no track is left in them (or none fits), back to all the tracks of the drives.
    // The screen is told now, while the playing track still has a long way to
    // go, so the music never stops and the change is not a surprise
    bool leftChosenPlaylists = false;
    if (!m_choices.isEmpty()) {
        collect(true);
        leftChosenPlaylists = choices.isEmpty();
    }
    if (m_choices.isEmpty() || (leftChosenPlaylists && allowFallback)) {
        collect(false);
    }
    if (leftChosenPlaylists && allowFallback && !choices.isEmpty()) {
        m_choices.clear();
        emit playlistsChanged();
        emit playlistsExhausted();
        kLogger.info() << "No track left in the chosen playlists: all tracks of the drives";
    }
    if (choices.isEmpty()) {
        if (allowFallback) {
            QSqlQuery count(database);
            const bool drivesHaveTracks = !count.exec(QStringLiteral(
                                                  "SELECT COUNT(*) FROM library JOIN track_locations "
                                                  "ON library.location=track_locations.id "
                                                  "WHERE library.mixxx_deleted=0 "
                                                  "AND track_locations.fs_deleted=0 "
                                                  "AND library.bpm>0 AND ") +
                                                  kDriveTracksSql) ||
                    (count.next() && count.value(0).toInt() > 0);
            setStatus(drivesHaveTracks
                            ? tr("Auto Mix: no compatible track left")
                            : tr("Auto Mix: plug in a USB drive (it picks from USB tracks only)"));
        }
        return false;
    }
    const auto best = std::min_element(choices.cbegin(),
            choices.cend(),
            [](const Choice& a, const Choice& b) { return a.score < b.score; });
    m_usedLocations.insert(best->location);
    {
        const TrackPointer pBefore = pNext->track(m_pPlayerManager);
        pNext->replacedLocation = pBefore ? pBefore->getLocation() : QString();
    }
    pNext->loadedLocation = best->location;
    m_loadFailed = false;
    pNext->play.set(0);
    pNext->volume.set(pPlaying ? 0.0 : 1.0);
    resetDeckMix(pNext);
    if (pPlaying) {
        pNext->volume.set(0);
    }
    m_pPlayerManager->slotLoadLocationToPlayer(best->location, pNext->group, false);
    m_pendingKeyShift = best->keyShift;
    m_pendingMixBeats = best->mixBeats;
    kLogger.info() << "Next track" << best->location << "key shift" << best->keyShift
                   << "mix beats" << best->mixBeats << "score" << best->score;
    setStatus(tr("Auto Mix: loading the next track"));
    return true;
}

bool QmlAutoMix::prepareNextDeck(Deck* pPlaying, Deck* pNext) {
    // Wait for the load and the beat grid
    const TrackPointer pTrack = pNext->track(m_pPlayerManager);
    if (!pTrack || pTrack->getLocation() != pNext->loadedLocation ||
            !pNext->trackLoaded.toBool() || pNext->fileBpm.get() <= 0 ||
            pNext->trackSamples.get() <= 0) {
        return false;
    }
    const BeatsPointer pBeats = pTrack->getBeats();
    if (!pBeats) {
        return false;
    }
    // The song structure needs the finished waveform: wait a little for it
    bool structured = false;
    if (m_structureMix) {
        if (pNext->computeStructure(pTrack)) {
            structured = pNext->structureTrusted();
        } else if (!m_waiting.hasExpired(kWaitStructureMs)) {
            return false;
        }
    }
    // Start point: intro cue, else main cue, else first beat
    double startSamples = pNext->introStart.get();
    if (startSamples <= 0) {
        startSamples = pNext->cuePoint.get();
    }
    double startFrame = startSamples > 0 ? startSamples / 2 : 0;
    if (startFrame <= 0) {
        const auto first = pBeats->firstBeat();
        startFrame = first.isValid() ? first.value() : 0;
    }
    // With a sure structure: start 16 beats (one phrase) before the first full
    // part (drop), so that it lands on the bass swap of the mix (beat 16). When the
    // intro is shorter than that, the old start stays.
    m_mixBeats = m_pendingMixBeats;
    if (structured) {
        const auto& s = pNext->structure;
        // The full part lands on the bass swap, half way through the mix: a long
        // mix needs a longer intro, otherwise it is shortened to what the intro allows
        for (int mixBeats = m_mixBeats; mixBeats >= kShortMixBeats; mixBeats -= kPhraseBeats) {
            const int from = s.mixIn - mixBeats / 2;
            if (s.mixIn >= 0 && from >= s.first && pNext->structureHasBeat(from)) {
                startFrame = pNext->structureFrame(from);
                m_mixBeats = mixBeats;
                kLogger.info() << "Next track starts at beat" << from << "(full part at"
                               << s.mixIn << ") mix beats" << mixBeats;
                break;
            }
        }
    }
    m_loadFailures = 0;
    pNext->startFrame = startFrame;
    pNext->keylock.set(1);
    // No quantize: sync aligns the phase; quantize would stay on afterwards
    pNext->pitchAdjust.set(m_pendingKeyShift);
    pNext->seekToFrame(startFrame);
    if (pPlaying) {
        pPlaying->syncEnabled.set(1);
        pNext->syncEnabled.set(1);
        pNext->volume.set(0);
    } else {
        pNext->volume.set(1);
    }
    const TrackPointer pTrack2 = pNext->track(m_pPlayerManager);
    setStatus(tr("Auto Mix next: %1 – %2 (%3, %4 BPM%5)")
                    .arg(pTrack2->getArtist(),
                            pTrack2->getTitle(),
                            keyText(KeyUtils::keyFromNumericValue(pNext->key.get())),
                            QString::number(pNext->fileBpm.get(), 'f', 1),
                            m_pendingKeyShift
                                    ? tr(", key %1%2")
                                              .arg(m_pendingKeyShift > 0 ? "+" : "")
                                              .arg(m_pendingKeyShift)
                                    : QString()));
    return true;
}

bool QmlAutoMix::adoptTrackOfTheDj(Deck* pPlaying, Deck* pNext) {
    const TrackPointer pTrack = pNext->track(m_pPlayerManager);
    if (!pTrack || pNext->loadedLocation.isEmpty()) {
        return false;
    }
    const QString location = pTrack->getLocation();
    if (location == pNext->loadedLocation || location == pNext->replacedLocation) {
        return false;
    }
    kLogger.info() << "The DJ loaded" << location << "over the waiting track"
                   << pNext->loadedLocation;
    m_usedLocations.remove(pNext->loadedLocation);
    m_usedLocations.insert(location);
    pNext->loadedLocation = location;
    pNext->replacedLocation.clear();
    // The keys decide how long the two overlap, as for a track chosen by Auto Mix; the
    // key of the DJ's track is not changed
    m_pendingKeyShift = 0;
    m_pendingMixBeats = kShortMixBeats;
    const auto playingKey = pPlaying ? KeyUtils::keyFromNumericValue(pPlaying->key.get())
                                     : track::io::key::INVALID;
    const auto nextKey = pTrack->getKey();
    if (playingKey != track::io::key::INVALID && nextKey != track::io::key::INVALID &&
            KeyUtils::getCompatibleKeys(playingKey).contains(nextKey)) {
        m_pendingMixBeats = static_cast<int>(kMixBeats);
    }
    m_loadFailed = false;
    m_pPending = pNext;
    m_waiting.start();
    m_state = State::WaitingForNext;
    return true;
}

void QmlAutoMix::tick() {
    if (!m_active) {
        return;
    }
    Deck* pPlaying = playingDeck();
    returnTempo(pPlaying);
    switch (m_state) {
    case State::Idle: {
        if (!pPlaying) {
            startPlaybackIfIdle();
            return;
        }
        // Both decks play (the DJ's own mix, or Auto Mix switched off and on
        // during a transition): nothing is loaded over a playing track
        if (otherDeck(pPlaying)->isPlaying()) {
            setStatus(tr("Auto Mix: waiting for a free deck"));
            return;
        }
        if (tryLoadNext(pPlaying, otherDeck(pPlaying))) {
            m_state = State::WaitingForNext;
        }
        return;
    }
    case State::WaitingForNext: {
        // The deck the track was loaded on, also when the other one stopped
        // meanwhile (not deck 1: its own track would be played again)
        Deck* pNext = m_pPending ? m_pPending : m_decks[0].get();
        if (pPlaying == pNext) {
            // The user started it
            m_state = State::Idle;
            return;
        }
        if (adoptTrackOfTheDj(pPlaying, pNext)) {
            return;
        }
        if (!pPlaying) {
            // First track of the set, or the other deck ended while this one
            // was not ready yet: start it as soon as it is
            if (prepareNextDeck(nullptr, pNext)) {
                pNext->play.set(1);
                m_state = State::Idle;
                return;
            }
        } else if (prepareNextDeck(pPlaying, pNext)) {
            m_state = State::Ready;
            return;
        }
        // The file cannot be loaded or analyzed (drive pulled out, damaged
        // file): choose another track instead of waiting forever
        if (m_loadFailed || m_waiting.hasExpired(kWaitNextMs)) {
            qWarning() << "Auto Mix: the next track is not ready, another one is chosen";
            if (m_loadFailed) {
                // One bad file: another one right away. With the drive gone every file
                // fails: then only every now and then
                m_loadFailed = false;
                if (++m_loadFailures > 3) {
                    m_noChoice.start();
                }
            }
            pNext->loadedLocation.clear();
            m_state = State::Idle;
        }
        return;
    }
    case State::Ready: {
        if (!pPlaying) {
            m_state = State::Idle;
            return;
        }
        Deck* pNext = otherDeck(pPlaying);
        if (!pNext->track(m_pPlayerManager)) {
            // Ejected: another one is chosen
            m_state = State::Idle;
            return;
        }
        if (adoptTrackOfTheDj(pPlaying, pNext)) {
            return;
        }
        const TrackPointer pTrack = pPlaying->track(m_pPlayerManager);
        const BeatsPointer pBeats = pTrack ? pTrack->getBeats() : BeatsPointer();
        if (!pBeats || pPlaying->bpm.get() <= 0) {
            return;
        }
        const auto sampleRate = pTrack->getSampleRate();
        const double frame = pPlaying->frame();
        const double endFrame = pPlaying->trackSamples.get() / 2;
        const auto firstBeat = pBeats->firstBeat();
        if (!firstBeat.isValid() || !sampleRate.isValid()) {
            return;
        }
        // Mix out at the outro cue, else so that the mix ends at the last beat
        const auto lastBeat = pBeats->findPrevBeat(audio::FramePos(endFrame));
        const double beatFrames = 60.0 / pPlaying->fileBpm.get() * sampleRate.value();
        double mixStartFrame = lastBeat.isValid()
                ? lastBeat.value() - m_mixBeats * beatFrames
                : endFrame - m_mixBeats * beatFrames;
        const double outro = pPlaying->outroStart.get() / 2;
        if (outro > 0 && outro < mixStartFrame) {
            mixStartFrame = outro;
        }
        // With a sure song structure: leave on the phrase line where the outro
        // begins (the detector keeps 32 beats of music after it) and count the
        // phrases from the real phrase line, not from the first beat of the grid
        const AutoMixStructure::Result* pStructure = nullptr;
        if (m_structureMix && pPlaying->computeStructure(pTrack) &&
                pPlaying->structureTrusted() &&
                pPlaying->structureHasBeat(pPlaying->structure.mixOut)) {
            pStructure = &pPlaying->structure;
            mixStartFrame = pPlaying->structureFrame(pStructure->mixOut);
        }
        const double beat = (frame - firstBeat.value()) / beatFrames;
        const double beatsToMix = (mixStartFrame - frame) / beatFrames;
        bool start;
        if (pStructure) {
            double inPhrase = std::fmod(beat - pStructure->phrase16 + 1e-3, kPhraseBeats);
            if (inPhrase < 0) {
                inPhrase += kPhraseBeats;
            }
            // Just reached the phrase line, or, if it is already past, the next
            // phrase line; right away if it is far past
            start = (beatsToMix <= 0 && std::floor(beat) != m_lastPhraseBeat &&
                            (beatsToMix > -0.5 || inPhrase < 0.25)) ||
                    beatsToMix < -kPhraseBeats;
        } else {
            // Start on a phrase boundary (16 beats from the first beat) within
            // the 16 beats before the mix point, or right away if too late
            const bool phrase = std::fmod(beat + 1e-3, kPhraseBeats) < 0.25;
            start = (beatsToMix <= kPhraseBeats && phrase &&
                            std::floor(beat) != m_lastPhraseBeat) ||
                    beatsToMix < -kPhraseBeats;
        }
        if (start) {
            m_lastPhraseBeat = std::floor(beat);
            // A long mix must fit in the music that is left of the outgoing track
            const double beatsLeft =
                    ((lastBeat.isValid() ? lastBeat.value() : endFrame) - frame) / beatFrames;
            while (m_mixBeats > kShortMixBeats && m_mixBeats > beatsLeft + 0.5) {
                m_mixBeats -= kPhraseBeats;
            }
            startTransition(pPlaying, pNext);
        } else if (beatsToMix > 0) {
            // Countdown in the status line
            const int seconds = static_cast<int>(beatsToMix * 60 / pPlaying->bpm.get());
            if (seconds % 5 == 0) {
                const QString prefix = m_status.section(QStringLiteral(" · "), 0, 0);
                setStatus(prefix + tr(" · mix in %1:%2")
                                           .arg(seconds / 60)
                                           .arg(seconds % 60, 2, 10, QChar('0')));
            }
        }
        return;
    }
    case State::Mixing: {
        if (!m_pFrom || !m_pTo) {
            m_state = State::Idle;
            return;
        }
        const TrackPointer pTrack = m_pTo->track(m_pPlayerManager);
        if (!pTrack || !m_pTo->play.toBool()) {
            // Stopped by the DJ
            finishTransition();
            return;
        }
        const auto sampleRate = pTrack->getSampleRate();
        const double beatFrames = 60.0 / m_pTo->fileBpm.get() * sampleRate.value();
        const double beats = (m_pTo->frame() - m_transitionStartFrame) / beatFrames;
        applyTransition(beats);
        if (beats >= m_transitionBeats ||
                (!m_pFrom->play.toBool() && beats < kEchoOutBeat * m_mixScale)) {
            // Done, or the DJ stopped the outgoing track early
            finishTransition();
        }
        return;
    }
    }
}

void QmlAutoMix::startTransition(Deck* pPlaying, Deck* pNext) {
    m_pReturning = nullptr; // the mix runs at the tempo of now
    m_pFrom = pPlaying;
    m_pTo = pNext;
    m_stemsFrom = pPlaying->hasUsableStems();
    m_stemsTo = pNext->hasUsableStems();
    m_bassWithMelodyFrom =
            Deck::stemsHaveMelodyWithBass(pPlaying->track(m_pPlayerManager));
    m_bassWithMelodyTo = Deck::stemsHaveMelodyWithBass(pNext->track(m_pPlayerManager));
    // The 32-beat timeline of applyTransition is stretched for the longer mixes
    m_mixScale = m_mixBeats / kMixBeats;
    m_transitionBeats = (kEchoOutBeat + kEchoTailBeats) * m_mixScale;
    m_transitionStartFrame = pNext->startFrame;
    kLogger.info() << "Mix of" << m_mixBeats << "beats";
    // The echo out uses the PAD FX unit of the outgoing deck: make sure it is
    // on and routed to that deck (the FLX4 mapping does it, the GUI alone not)
    {
        const QString unit = pPlaying->group == QStringLiteral("[Channel1]")
                ? QStringLiteral("[EffectRack1_EffectUnit2]")
                : QStringLiteral("[EffectRack1_EffectUnit3]");
        PollingControlProxy(unit, QStringLiteral("enabled")).set(1);
        PollingControlProxy(unit, QStringLiteral("group_") + pPlaying->group +
                        QStringLiteral("_enable"))
                .set(1);
        PollingControlProxy mix(unit, QStringLiteral("mix"));
        if (mix.get() < 0.3) {
            mix.set(0.8);
        }
        PollingControlProxy meta(unit.chopped(1) + QStringLiteral("_Effect1]"),
                QStringLiteral("meta"));
        if (meta.getParameter() < 0.3) {
            meta.setParameter(0.6);
        }
    }
    // Start muted (stems/EQ), then the fader; sync aligns the beat
    applyTransition(0);
    pNext->play.set(1);
    m_state = State::Mixing;
    setStatus(tr("Auto Mix: mixing (%1)")
                    .arg(m_stemsFrom || m_stemsTo ? tr("stems") : tr("EQ")));
}

void QmlAutoMix::applyTransition(double beats) {
    // In the units of the 32-beat timeline below
    const double t = beats / m_mixScale;
    Deck* a = m_pFrom; // outgoing
    Deck* b = m_pTo;   // incoming
    const double eqUnityA = a->eqLow.getDefault();
    const double eqUnityB = b->eqLow.getDefault();
    const double bassSwap = ramp(t, 16, 17);

    // Incoming: high-pass opening over the first 8 beats (filter super1
    // 0.5 = off, > 0.5 = high-pass)
    b->filter.set(0.5 + 0.22 * (1 - ramp(t, 0, 8)));
    if (m_stemsTo) {
        b->volume.set(1);
        b->stems[kDrums].set(ramp(t, 0, 8));
        b->stems[kVocals].set(ramp(t, 24, 26));
        if (m_bassWithMelodyTo) {
            // One stem for both: it comes in like the melody, and the LOW of the EQ
            // keeps its bass out until the swap
            b->stems[kBass].set(ramp(t, 8, 16));
            b->eqLow.set(eqUnityB * bassSwap);
        } else {
            b->stems[kMelody].set(ramp(t, 8, 16));
            b->stems[kBass].set(bassSwap);
            b->eqLow.set(eqUnityB);
        }
    } else {
        b->volume.set(ramp(t, 0, 8));
        b->eqLow.set(eqUnityB * bassSwap);
    }

    // Outgoing: high-pass rising from beat 16, then echo out: Echo on at
    // beat kEchoOutBeat, the deck stops a beat later and the echo rings on
    // (the channel's effects are post-fader, so the fader stays up)
    a->filter.set(0.5 + 0.18 * ramp(t, 16, 28));
    if (m_stemsFrom) {
        a->stems[kDrums].set(1 - ramp(t, 16, 20));
        a->stems[kVocals].set(1 - ramp(t, 20, 24)); // out before the new vocals
        if (m_bassWithMelodyFrom) {
            a->eqLow.set(eqUnityA * (1 - bassSwap));
            a->stems[kBass].set(1 - ramp(t, 24, 30));
        } else {
            a->stems[kBass].set(1 - bassSwap);
            a->stems[kMelody].set(1 - ramp(t, 24, 30));
        }
        a->volume.set(1);
    } else {
        a->eqLow.set(eqUnityA * (1 - bassSwap));
        a->volume.set(1 - 0.5 * ramp(t, 24, kEchoOutBeat));
    }
    if (t >= kEchoOutBeat && t < kEchoOutBeat + kEchoTailBeats) {
        a->echo.set(1);
    }
    if (t >= kEchoOutBeat + 1 && a->play.toBool()) {
        a->play.set(0);
    }
}

void QmlAutoMix::releaseTransition() {
    // Auto Mix switched off in the middle of a mix: both tracks keep playing
    // and the DJ takes over from where the mix is (nothing jumps)
    if (m_pFrom && !m_pFrom->play.toBool()) {
        // The outgoing track has already stopped (echo tail): the mix is over
        finishTransition();
        return;
    }
    if (m_pFrom) {
        // An echo left on over a playing track would not stop by itself
        m_pFrom->echo.set(0);
    }
    m_pFrom = nullptr;
    m_pTo = nullptr;
}

void QmlAutoMix::finishTransition() {
    if (m_pFrom && m_pTo) {
        applyTransition(m_transitionBeats);
        m_pFrom->play.set(0);
        resetDeckMix(m_pFrom);
        m_pFrom->volume.set(0);
        resetDeckMix(m_pTo);
        if (m_active && m_pTo->isPlaying()) {
            startTempoReturn(m_pTo);
        }
    }
    m_pFrom = nullptr;
    m_pTo = nullptr;
    m_state = State::Idle;
    setStatus(tr("Auto Mix on"));
}

void QmlAutoMix::startTempoReturn(Deck* pDeck) {
    const double rate = pDeck->rateRatio.get();
    const double bpm = pDeck->bpm.get();
    if (rate <= 0 || rate == 1 || bpm <= 0) {
        return;
    }
    const double beats =
            kTempoReturnBeats * std::max(1.0, std::fabs(1 - rate) / kMaxTempoDifference);
    pDeck->keylock.set(1);
    m_pReturning = pDeck;
    m_returnRate = rate;
    m_returnStep = (1 - rate) * kTickMs / (beats * 60000 / bpm);
    kLogger.info() << pDeck->group << "Back to its own tempo in" << beats << "beats:" << bpm
                   << "->" << pDeck->fileBpm.get() << "BPM";
}

void QmlAutoMix::returnTempo(const Deck* pPlaying) {
    if (!m_pReturning) {
        return;
    }
    const double rate = m_pReturning->rateRatio.get();
    if (pPlaying != m_pReturning || otherDeck(pPlaying)->isPlaying() ||
            std::fabs(rate - m_returnRate) > kTempoMovedByDj) {
        // Stopped, mixed or changed by the DJ: the tempo stays as it is
        kLogger.info() << m_pReturning->group << "Tempo left to the DJ, rate" << rate;
        m_pReturning = nullptr;
        return;
    }
    // From the planned rate, not from the one just read: a slow move of the tempo
    // fader adds up until it is seen
    const double left = 1 - m_returnRate;
    const bool last = std::fabs(left) <= std::fabs(m_returnStep) || left * m_returnStep < 0;
    m_returnRate = last ? 1.0 : m_returnRate + m_returnStep;
    m_pReturning->rateRatio.set(m_returnRate);
    if (last) {
        kLogger.info() << m_pReturning->group << "Back to its own tempo";
        m_pReturning = nullptr;
    }
}

} // namespace qml
} // namespace mixxx
