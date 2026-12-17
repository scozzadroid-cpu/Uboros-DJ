#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <memory>

#include "control/controlobject.h"
#include "control/controlproxy.h"
#include "control/controlpushbutton.h"

namespace mixxx {
namespace qml {

/// Key Sync as a switch: [ChannelN],key_sync_enabled (N = 1..4, off at every start).
/// Switched on ("armed"), the track that is coming in follows the key of the one
/// that plays: it is shifted to the nearest compatible key (KeyUtils::
/// shortestStepsToCompatibleKey, the rule of the engine's sync_key) when it is
/// loaded, when the switch is turned on and when the key of the playing deck
/// changes. Only the INCOMING deck is ever shifted: a loaded deck that does not
/// play. A deck that plays is never touched (its key would jump under the
/// listeners), whether it is the armed one or not: the switch arms the key sync
/// for the next track, it does not matter on which deck it was switched on. With
/// nothing playing, the armed deck follows the other loaded deck. Switched off,
/// the shift that was made stays (like KEY SYNC of rekordbox): reset_key takes it
/// away. One deck holds the switch at a time.
/// One exception to "a deck that plays is never touched": when the key of
/// ANOTHER deck is changed on purpose while its track stays loaded (key shift
/// pads, reset key, a shift by hand: a `key` change that is not a track load), the
/// deck that holds the switch follows it at once, also while it plays. That deck
/// is "in key sync": it stays on the key of the one the user is changing. A new
/// track loaded on the other deck still does not move a playing deck.
/// A shift made by hand on the deck that holds the switch (key shift, reset key,
/// sync_key: a pitch_adjust change that is neither this follower's own, a track
/// load nor a keylock switch) switches Key Sync off: the shift stays as chosen.
/// Auto Mix (QmlAutoMix) picks and shifts its own incoming track, also only the
/// incoming one: while it runs ([AutoMix],active) this follower stays out of the
/// way (two writers of the same shift), and Auto Mix only shifts a track when the
/// switch is on.
/// [ChannelN],key_sync_status (of the deck that holds the switch) tells the
/// interface what happens: 0 = the incoming track follows, 1 = waiting (no deck
/// plays / no other deck has a track with a key), 2 = the incoming track has no
/// key, 3 = armed, no incoming track (every loaded deck plays), 4 = Auto Mix
/// does it.
/// Key Sync is refused (the switch goes back off, [ChannelN],key_sync_refused
/// tells the interface to flash red) where it cannot work: the track on this deck
/// has no key, or every other loaded track has none. Shifting the key by hand
/// always works.
/// Everything happens on the GUI thread, as a reaction to control changes: no timer
/// runs while nothing changes.
class KeySyncFollower : public QObject {
    Q_OBJECT
  public:
    explicit KeySyncFollower(QObject* parent = nullptr);

  private:
    static constexpr int kDecks = 4;
    struct Deck {
        std::unique_ptr<ControlPushButton> enabled; // [ChannelN],key_sync_enabled
        std::unique_ptr<ControlObject> status;      // [ChannelN],key_sync_status
        /// [ChannelN],key_sync_refused: why Key Sync was refused a moment ago
        /// (1 = this track has no key, 2 = no other loaded track has one), 0 = not
        /// refused. The interface flashes red while it is not 0 (about 2.5 s)
        std::unique_ptr<ControlObject> refused;
        QTimer refusedTimer;
        /// [ChannelN],key_sync_confirmed (17/12/2026), while this deck follows
        /// (status 0): 1 = the audio of the two tracks confirms the shift (the
        /// interface turns KSYNC green), 0 = it does not (KSYNC stays yellow), -1 =
        /// not known yet (the two tracks are being listened to in the background:
        /// keychroma::judge, KeyChromaCache) or not following
        std::unique_ptr<ControlObject> confirmed;
        /// The deck it follows, while it follows
        int reference = -1;
        std::unique_ptr<ControlProxy> pitch;        // [ChannelN],pitch (semitones from the file key)
        std::unique_ptr<ControlProxy> distance;     // [ChannelN],visual_key_distance
        std::unique_ptr<ControlProxy> play;         // [ChannelN],play
        std::unique_ptr<ControlProxy> fileKey;      // [ChannelN],file_key
        std::unique_ptr<ControlProxy> key;          // [ChannelN],key
        std::unique_ptr<ControlProxy> loaded;       // [ChannelN],track_loaded
        std::unique_ptr<ControlProxy> trackSamples; // [ChannelN],track_samples
        std::unique_ptr<ControlProxy> pitchAdjust;  // [ChannelN],pitch_adjust
        std::unique_ptr<ControlProxy> keylock;      // [ChannelN],keylock
        /// pitch_adjust as the follower left it (or saw it when armed): another
        /// value on the armed deck is a shift by hand
        double knownAdjust = 0;
        /// Time since keylock was switched (the engine then moves pitch_adjust)
        QElapsedTimer sinceKeylockChange;
        /// Time since the track of this deck was loaded or ejected (file key,
        /// track_loaded or track_samples changed: the last one also when another
        /// track of the same key replaces a loaded one): a `key` change right
        /// after it comes with the load, a later one is a shift made on purpose
        QElapsedTimer sinceLoadChange;
        /// Time since this follower shifted the deck itself (its `key` change that
        /// follows is not a shift made on purpose)
        QElapsedTimer sinceOwnShift;
    };

    bool isEnabled(int deck) const;
    /// Watches the decks that exist (2 on a phone, 4 on a tablet/PC), also those added later
    void watchDecks();
    void watchDeck(int deck);
    void onEnabledChanged(int deck, double value);
    /// 0 when Key Sync can work for this deck (it may wait for the next track), 1
    /// when its loaded track has no key, 2 when the other loaded tracks have none
    int refusalReason(int deck) const;
    /// The switch of the deck goes back off and the interface says why (red flash)
    void refuse(int deck, int reason);
    /// The `key` of a deck changed (shift, reset, or a track load)
    void onKeyChanged(int deck);
    void rememberAdjust(int deck);
    /// True if the armed deck was shifted by hand: Key Sync is then switched off
    bool endedByHand(int armed);
    void schedule();
    /// Looks at the decks and shifts the incoming one if it has to
    void reconcile(bool shiftArmedNow = false);
    /// The deck whose key `incoming` follows: the playing one (any loaded deck
    /// with a key when allowStopped); -1 when there is none
    int pickReference(int incoming, bool allowStopped) const;
    int armedDeck() const;
    bool deckHasKey(int deck) const;
    void setStatus(int deck, int status);
    /// [ChannelN],key_sync_confirmed of every deck (see Deck::confirmed)
    void updateConfirmations();
    void updateConfirmation(int deck);

    Deck m_decks[kDecks];
    std::unique_ptr<ControlObject> m_pAutoMixActive; // [AutoMix],active (written by Auto Mix)
    std::unique_ptr<ControlProxy> m_pNumDecks; // [App],num_decks
    /// Gathers the changes of one track load (file key, key, loaded arrive one by one)
    QTimer m_timer;
    /// Bit per deck: its `key` changed since the last reconcile() (not the deck
    /// that holds the switch). reconcile() tells a shift made on purpose from the
    /// change that comes with a track load; the deck that holds the switch follows
    /// the first one even if it plays
    unsigned m_keyChangedMask = 0;
};

} // namespace qml
} // namespace mixxx
