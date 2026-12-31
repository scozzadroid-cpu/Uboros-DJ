#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QtQml>
#include <memory>

#include "control/pollingcontrolproxy.h"
#include "track/track_decl.h"

class PlayerManager;

namespace mixxx {
namespace qml {

/// Auto Mix for the phone interface: lets the DJ walk away from the console.
///
/// It plays deck 1 and 2 in turn. While one deck plays, it chooses the next
/// track and loads it on the other deck: a track not played in this session,
/// from the same drive/folder tree as the playing one when possible, with a
/// key compatible on the Camelot wheel (or, when KSYNC is armed, one that
/// becomes compatible with a key shift of at most 2 semitones, applied to the
/// incoming track only, with keylock) and a BPM close to the current tempo. Near the end of the playing track (at its outro
/// cue, or 32 beats before its last beat) it starts the next one on a phrase
/// boundary with sync and quantize, and mixes over 32 beats:
///  - both tracks with stems: drums in first, bass swap at beat 16 with the
///    melody, outgoing vocals out before the incoming vocals come in;
///  - otherwise the EQ: incoming low cut, bass swap at beat 16, outgoing
///    fader down over the last 8 beats (stems are used on the deck that has
///    them).
/// After the mix the new track goes back to its own tempo over 32 beats, unless
/// the DJ moves the tempo.
class QmlAutoMix : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ isActive WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    /// Keys of the sources Auto Mix may choose from (empty = all the library), see availableSources()
    Q_PROPERTY(QVariantList playlists READ playlists NOTIFY playlistsChanged)
    /// Mix points from the song structure (phrases, drop, outro) when the detector
    /// is confident; off = the old points (intro/outro cue, 32 beats before the end)
    Q_PROPERTY(bool structureMix READ structureMix WRITE setStructureMix NOTIFY structureMixChanged)
    QML_NAMED_ELEMENT(AutoMix)
    QML_SINGLETON

  public:
    explicit QmlAutoMix(QObject* parent = nullptr);
    ~QmlAutoMix() override;

    static QmlAutoMix* create(QQmlEngine* pQmlEngine, QJSEngine* pJsEngine);

    bool isActive() const {
        return m_active;
    }
    void setActive(bool active);
    QString status() const {
        return m_status;
    }
    QVariantList playlists() const;
    bool structureMix() const {
        return m_structureMix;
    }
    void setStructureMix(bool enabled);

    /// What Auto Mix can pick from, for the popup of the choice: rows {kind: "item"|"header",
    /// key, name, tracks, group}. The favourites, the playlists of the app, the USB drives
    /// that are connected with their playlists; an item with a group belongs to the header
    /// with that group. A drive that is gone is taken out of the choice.
    Q_INVOKABLE QVariantList availableSources();
    /// Adds/removes a source (a key of a row): the tracks of all the chosen sources are
    /// together the pool Auto Mix picks from (no need to finish one first)
    Q_INVOKABLE void setPlaylistSelected(const QString& key, bool selected);
    /// The same for a group of keys at once (one change, one replacement of the waiting track)
    Q_INVOKABLE void setKeysSelected(const QStringList& keys, bool selected);
    /// Back to all the tracks of the USB drives
    Q_INVOKABLE void clearPlaylists();

  signals:
    void activeChanged(bool active);
    void statusChanged(const QString& status);
    void playlistsChanged();
    void structureMixChanged();
    /// No track left in the chosen playlists: Auto Mix goes back to the whole
    /// library (the choice is cleared). Sent when the next track is chosen,
    /// well before the transition, so the screen can warn the DJ.
    void playlistsExhausted();

  private:
    struct Deck;
    struct Candidate;

    enum class State {
        Idle,
        WaitingForNext,  // the next track is loading/analyzing
        Ready,           // next track loaded, waiting for the transition point
        Mixing,
    };

    void tick();
    void startPlaybackIfIdle();
    bool keySyncArmed() const;
    /// allowFallback: with chosen playlists that have nothing left, go to the whole library
    bool loadNextTrack(Deck* pPlaying, Deck* pNext, bool allowFallback = true);
    /// The chosen playlists changed: the track waiting on the other deck is replaced by
    /// one of them when it is not in them
    void reconsiderNext();
    bool inChosenPlaylists(const QString& location) const;
    bool prepareNextDeck(Deck* pPlaying, Deck* pNext);
    /// The DJ loaded another track on the deck where the next one waits: that one
    /// becomes the next (true: state changed to WaitingForNext)
    bool adoptTrackOfTheDj(Deck* pPlaying, Deck* pNext);
    void connectLoadFailed();
    void startTransition(Deck* pPlaying, Deck* pNext);
    void applyTransition(double beats);
    void finishTransition();
    /// Switched off while mixing
    void releaseTransition();
    /// The track that stayed goes from the tempo of the mix to its own, in small steps
    void startTempoReturn(Deck* pDeck);
    void returnTempo(const Deck* pPlaying);
    void resetDeckMix(Deck* pDeck);
    void setStatus(const QString& status);
    Deck* playingDeck() const;
    Deck* otherDeck(const Deck* pDeck) const;

    std::shared_ptr<PlayerManager> m_pPlayerManager;
    std::unique_ptr<Deck> m_decks[2];
    QTimer m_timer;
    QTimer m_reconsiderTimer;
    bool m_active = false;
    State m_state = State::Idle;
    QString m_status;
    QSet<QString> m_usedLocations;
    QStringList m_choices;
    bool m_structureMix = true;
    // The deck the next track was loaded on, and since when it is awaited
    Deck* m_pPending = nullptr;
    QElapsedTimer m_waiting;
    // No track could be chosen: the library is asked again only after a while
    QElapsedTimer m_noChoice;
    bool tryLoadNext(Deck* pPlaying, Deck* pNext);
    Deck* m_pFrom = nullptr;
    Deck* m_pTo = nullptr;
    double m_transitionStartFrame = 0;
    double m_transitionBeats = 32;
    // Length of the mix in beats (32, 48 or 64) and its stretch of the 32-beat
    // timeline: the longer mixes are for tracks in the same or a close key
    int m_pendingMixBeats = 32; // chosen with the next track
    int m_mixBeats = 32;        // of the mix being prepared or running
    double m_mixScale = 1;
    double m_lastPhraseBeat = -1;
    bool m_stemsFrom = false;
    bool m_stemsTo = false;
    // Three-stem files: bass and melody are one stem
    bool m_bassWithMelodyFrom = false;
    bool m_bassWithMelodyTo = false;
    // The file chosen last could not be loaded
    bool m_loadFailed = false;
    int m_loadFailures = 0; // in a row
    bool m_loadFailedConnected = false;
    int m_pendingKeyShift = 0;
    // The deck going back to its own tempo (nullptr: none), the rate last given to it
    // and the change per tick
    Deck* m_pReturning = nullptr;
    double m_returnRate = 1;
    double m_returnStep = 0;
    PollingControlProxy m_crossfader;
};

} // namespace qml
} // namespace mixxx
