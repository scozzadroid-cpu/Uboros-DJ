#include "qml/keysyncfollower.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "mixer/playerinfo.h"
#include "mixer/playermanager.h"
#include "track/keychroma.h"
#include "track/keychromacache.h"
#include "track/keyutils.h"
#include "util/logger.h"
#include "moc_keysyncfollower.cpp"

namespace mixxx {
namespace qml {

namespace {
const Logger kLogger("KeySyncFollower");
constexpr int kGatherMs = 150;
// A `key` change within this time of a load/eject of the same deck belongs to the load
constexpr qint64 kLoadWindowMs = 600;
// How long the interface flashes red after a refused Key Sync
constexpr int kRefusedMs = 2500;
// A pitch_adjust further than this (semitones) from the known one is a shift
// by hand; below it, rounding of the engine
constexpr double kHandShift = 0.05;
} // namespace

KeySyncFollower::KeySyncFollower(QObject* parent)
        : QObject(parent) {
    m_timer.setSingleShot(true);
    m_timer.setInterval(kGatherMs);
    connect(&m_timer, &QTimer::timeout, this, [this]() { reconcile(); });

    // Auto Mix says here when it runs (it shifts its own incoming track)
    m_pAutoMixActive = std::make_unique<ControlObject>(
            ConfigKey(QStringLiteral("[AutoMix]"), QStringLiteral("active")));
    // The state shown changes when Auto Mix starts or stops
    connect(m_pAutoMixActive.get(), &ControlObject::valueChanged, this, [this]() {
        // What Auto Mix did to the shift is not a shift by hand
        if (const int armed = armedDeck(); armed >= 0) {
            rememberAdjust(armed);
        }
        schedule();
    });
    for (int deck = 0; deck < kDecks; ++deck) {
        // The switch exists for every deck (the QML of a 4 deck interface asks for it)
        Deck& d = m_decks[deck];
        d.enabled = std::make_unique<ControlPushButton>(
                ConfigKey(PlayerManager::groupForDeck(deck), QStringLiteral("key_sync_enabled")));
        d.enabled->setButtonMode(mixxx::control::ButtonMode::Toggle);
        d.status = std::make_unique<ControlObject>(
                ConfigKey(PlayerManager::groupForDeck(deck), QStringLiteral("key_sync_status")));
        d.refused = std::make_unique<ControlObject>(
                ConfigKey(PlayerManager::groupForDeck(deck), QStringLiteral("key_sync_refused")));
        d.confirmed = std::make_unique<ControlObject>(
                ConfigKey(PlayerManager::groupForDeck(deck), QStringLiteral("key_sync_confirmed")));
        d.confirmed->set(-1);
        d.refusedTimer.setSingleShot(true);
        d.refusedTimer.setInterval(kRefusedMs);
        connect(&d.refusedTimer, &QTimer::timeout, this, [this, deck]() {
            m_decks[deck].refused->set(0);
        });
        connect(d.enabled.get(), &ControlObject::valueChanged, this, [this, deck](double value) {
            onEnabledChanged(deck, value);
        });
    }
    m_pNumDecks = std::make_unique<ControlProxy>(
            ConfigKey(QStringLiteral("[App]"), QStringLiteral("num_decks")), this);
    m_pNumDecks->connectValueChanged(this, [this](double) { watchDecks(); });
    watchDecks();
    // A track has been listened to: the shift can be confirmed (or not)
    connect(KeyChromaCache::instance(),
            &KeyChromaCache::profileReady,
            this,
            [this](const QString&) { updateConfirmations(); });
}

void KeySyncFollower::watchDecks() {
    const int decks = std::min(kDecks, static_cast<int>(m_pNumDecks->get()));
    for (int deck = 0; deck < decks; ++deck) {
        if (!m_decks[deck].key) {
            watchDeck(deck);
        }
    }
}

void KeySyncFollower::watchDeck(int deck) {
    const QString group = PlayerManager::groupForDeck(deck);
    Deck& d = m_decks[deck];
    d.pitch = std::make_unique<ControlProxy>(
            ConfigKey(group, QStringLiteral("pitch")), this);
    d.distance = std::make_unique<ControlProxy>(
            ConfigKey(group, QStringLiteral("visual_key_distance")), this);
    d.play = std::make_unique<ControlProxy>(
            ConfigKey(group, QStringLiteral("play")), this);
    d.fileKey = std::make_unique<ControlProxy>(
            ConfigKey(group, QStringLiteral("file_key")), this);
    d.key = std::make_unique<ControlProxy>(
            ConfigKey(group, QStringLiteral("key")), this);
    d.loaded = std::make_unique<ControlProxy>(
            ConfigKey(group, QStringLiteral("track_loaded")), this);
    d.trackSamples = std::make_unique<ControlProxy>(
            ConfigKey(group, QStringLiteral("track_samples")), this);
    d.pitchAdjust = std::make_unique<ControlProxy>(
            ConfigKey(group, QStringLiteral("pitch_adjust")), this);
    d.keylock = std::make_unique<ControlProxy>(
            ConfigKey(group, QStringLiteral("keylock")), this);
    // A track loaded on (or ejected from) any deck, or a key that changed: the
    // incoming track may have to follow. Changes of play do not matter: a track
    // that starts to play keeps the shift it has. A key that another deck
    // changed on purpose is followed by the deck that holds the switch, also
    // while it plays (reconcile()).
    const auto loadChanged = [this, deck](double) {
        m_decks[deck].sinceLoadChange.restart();
        schedule();
    };
    d.fileKey->connectValueChanged(this, loadChanged);
    d.loaded->connectValueChanged(this, loadChanged);
    d.trackSamples->connectValueChanged(this, loadChanged);
    d.key->connectValueChanged(this, [this, deck](double) { onKeyChanged(deck); });
    // Looked at in reconcile(), when the changes that came with it have arrived
    d.pitchAdjust->connectValueChanged(this, [this](double) { schedule(); });
    d.keylock->connectValueChanged(this, [this, deck](double) {
        m_decks[deck].sinceKeylockChange.restart();
        schedule();
    });
}

void KeySyncFollower::rememberAdjust(int deck) {
    Deck& d = m_decks[deck];
    if (d.pitchAdjust) {
        d.knownAdjust = d.pitchAdjust->get();
    }
}

bool KeySyncFollower::endedByHand(int armed) {
    Deck& d = m_decks[armed];
    if (!d.pitchAdjust || std::abs(d.pitchAdjust->get() - d.knownAdjust) <= kHandShift) {
        return false;
    }
    const auto recent = [](const QElapsedTimer& timer) {
        return timer.isValid() && timer.elapsed() < kLoadWindowMs;
    };
    if (recent(d.sinceLoadChange) || recent(d.sinceKeylockChange)) {
        rememberAdjust(armed);
        return false;
    }
    kLogger.info() << "deck" << (armed + 1) << "key shifted by hand: Key Sync switched off";
    // set() from this object does not call onEnabledChanged() back
    d.enabled->set(0);
    setStatus(armed, 0);
    return true;
}

void KeySyncFollower::onKeyChanged(int deck) {
    const int armed = armedDeck();
    if (armed < 0) {
        return;
    }
    // The key of the deck that holds the switch is the follower's own work (or
    // a shift by hand, which ends the key sync): only the other decks lead
    if (deck != armed) {
        m_keyChangedMask |= 1u << deck;
    }
    schedule();
}

bool KeySyncFollower::isEnabled(int deck) const {
    return m_decks[deck].enabled->toBool();
}

int KeySyncFollower::armedDeck() const {
    for (int deck = 0; deck < kDecks; ++deck) {
        if (isEnabled(deck)) {
            return deck;
        }
    }
    return -1;
}

bool KeySyncFollower::deckHasKey(int deck) const {
    const Deck& d = m_decks[deck];
    return d.loaded && d.key && d.loaded->toBool() &&
            KeyUtils::keyFromNumericValue(d.key->get()) != mixxx::track::io::key::INVALID;
}

void KeySyncFollower::onEnabledChanged(int deck, double value) {
    {
        const Deck& d = m_decks[deck];
        kLogger.info() << "deck" << (deck + 1) << (value > 0 ? "switched on" : "switched off")
                       << "- playing" << (d.play ? d.play->toBool() : false)
                       << "- file key"
                       << (d.fileKey ? KeyUtils::keyToString(KeyUtils::keyFromNumericValue(
                                               d.fileKey->get()))
                                     : QString())
                       << "- shift" << (d.pitch ? d.pitch->get() : 0.0);
    }
    if (value <= 0) {
        setStatus(deck, 0);
        updateConfirmations();
        return;
    }
    // Where Key Sync cannot work it is not armed: the switch goes back off and the
    // interface flashes red (shifting by hand stays possible)
    if (const int reason = refusalReason(deck); reason > 0) {
        refuse(deck, reason);
        return;
    }
    // One deck at a time
    for (int other = 0; other < kDecks; ++other) {
        if (other != deck && isEnabled(other)) {
            // set() from this object does not call onEnabledChanged() back
            m_decks[other].enabled->set(0);
            setStatus(other, 0);
        }
    }
    // Switched on by hand (pill, pad 8): this deck follows now, also when it
    // is already playing, like KEY SYNC of rekordbox
    rememberAdjust(deck);
    reconcile(true);
}

int KeySyncFollower::refusalReason(int deck) const {
    const Deck& own = m_decks[deck];
    if (own.loaded && own.fileKey && own.loaded->toBool() &&
            KeyUtils::keyFromNumericValue(own.fileKey->get()) ==
                    mixxx::track::io::key::INVALID) {
        return 1;
    }
    const int decks = std::min(kDecks, static_cast<int>(m_pNumDecks->get()));
    bool otherLoaded = false;
    bool otherKey = false;
    for (int other = 0; other < decks; ++other) {
        if (other == deck || !m_decks[other].loaded || !m_decks[other].loaded->toBool()) {
            continue;
        }
        otherLoaded = true;
        otherKey = otherKey || deckHasKey(other);
    }
    // Nothing loaded elsewhere: it may wait for the next track
    return (otherLoaded && !otherKey) ? 2 : 0;
}

void KeySyncFollower::refuse(int deck, int reason) {
    kLogger.info() << "deck" << (deck + 1) << "Key Sync not possible:"
                   << (reason == 1 ? "the track on this deck has no key"
                                   : "no other loaded track has a key");
    Deck& d = m_decks[deck];
    // set() from this object does not call onEnabledChanged() back
    d.enabled->set(0);
    setStatus(deck, 0);
    d.refused->set(reason);
    d.refusedTimer.start();
}

void KeySyncFollower::schedule() {
    if (armedDeck() >= 0) {
        m_timer.start();
    }
}

int KeySyncFollower::pickReference(int incoming, bool allowStopped) const {
    const int decks = std::min(kDecks, static_cast<int>(m_pNumDecks->get()));
    int stopped = -1;
    for (int other = 0; other < decks; ++other) {
        if (other == incoming || !deckHasKey(other)) {
            continue;
        }
        if (m_decks[other].play && m_decks[other].play->toBool()) {
            return other; // the track that plays is the one to follow
        }
        if (allowStopped && stopped < 0) {
            stopped = other;
        }
    }
    return stopped;
}

void KeySyncFollower::setStatus(int deck, int status) {
    Deck& d = m_decks[deck];
    if (d.status && static_cast<int>(d.status->get()) != status) {
        d.status->set(status);
        kLogger.info() << "deck" << (deck + 1) << "status" << status
                       << "(0 following, 1 waiting, 2 no key on the incoming track, 3 armed with no"
                          " incoming track, 4 Auto Mix)";
    }
}

void KeySyncFollower::reconcile(bool shiftArmedNow) {
    const int armed = armedDeck();
    if (armed < 0) {
        return;
    }
    const unsigned keyChanged = std::exchange(m_keyChangedMask, 0u);
    if (m_pAutoMixActive->toBool()) {
        // Auto Mix chooses and shifts its incoming track itself
        rememberAdjust(armed);
        setStatus(armed, 4);
        updateConfirmations();
        return;
    }
    if (!shiftArmedNow && endedByHand(armed)) {
        return;
    }
    const int decks = std::min(kDecks, static_cast<int>(m_pNumDecks->get()));
    // Found again below when the armed deck follows one
    m_decks[armed].reference = -1;
    // The deck that PLAYS (the master), other than the armed one, whose key was
    // changed ON PURPOSE (its track did not load or eject around it and this
    // follower did not shift it): the armed deck follows it at once, also while it
    // plays. A deck that does not play (cued, being prepared) never leads.
    int liveReference = -1;
    for (int deck = 0; deck < decks; ++deck) {
        const Deck& d = m_decks[deck];
        const auto recent = [](const QElapsedTimer& timer) {
            return timer.isValid() && timer.elapsed() < kLoadWindowMs;
        };
        if ((keyChanged & (1u << deck)) && deck != armed && d.play && d.play->toBool() &&
                !recent(d.sinceLoadChange) && !recent(d.sinceOwnShift) && deckHasKey(deck)) {
            liveReference = deck;
        }
    }
    bool followed = false;
    bool noKey = false;
    bool waiting = false;
    bool anyIncoming = false;
    for (int incoming = 0; incoming < decks; ++incoming) {
        const Deck& d = m_decks[incoming];
        if (!d.loaded || !d.fileKey || !d.pitch || !d.loaded->toBool()) {
            continue;
        }
        const bool playing = d.play && d.play->toBool();
        const bool followLive = liveReference >= 0 && incoming == armed;
        if (playing && !(shiftArmedNow && incoming == armed) && !followLive) {
            // A playing deck is not shifted on its own by a new track on the
            // other deck: only when its switch is pressed, or when the key of the
            // other deck is changed on purpose (followLive)
            continue;
        }
        anyIncoming = true;
        if (KeyUtils::keyFromNumericValue(d.fileKey->get()) == mixxx::track::io::key::INVALID) {
            noKey = true;
            continue;
        }
        // With a deck that plays every incoming deck follows it; with nothing
        // playing only the deck that holds the switch follows the other one
        const int reference = followLive ? liveReference : pickReference(incoming, incoming == armed);
        if (playing && reference < 0) {
            continue;
        }
        if (reference < 0) {
            waiting = true;
            continue;
        }
        if (incoming == armed) {
            m_decks[armed].reference = reference;
        }
        const Deck& t = m_decks[reference];
        const auto thisKey = KeyUtils::keyFromNumericValue(d.fileKey->get());
        // What sync_key of the engine does: the reference's effective key (after
        // its own shift) and its fraction of a semitone
        const auto targetKey = KeyUtils::keyFromNumericValue(t.key->get());
        const int steps = KeyUtils::shortestStepsToCompatibleKey(thisKey, targetKey);
        const double pitch = steps + t.distance->get();
        if (std::abs(d.pitch->get() - pitch) > 1e-6) {
            m_decks[incoming].sinceOwnShift.restart();
            d.pitch->set(pitch);
            // The engine has moved pitch_adjust by now: the follower's own
            rememberAdjust(incoming);
            kLogger.info() << (playing ? "playing deck" : "incoming deck") << (incoming + 1)
                           << (followLive ? "follows the key change of deck" : "follows deck")
                           << (reference + 1) << "key" << KeyUtils::keyToString(targetKey)
                           << "- shift" << pitch << "semitones";
        }
        followed = true;
    }
    if (!followed) {
        // The armed deck plays and the other deck has a key: it is in key sync, it
        // follows the key changes of the other deck at once (not "armed, no incoming
        // track": the chip must not look switched off while the user works)
        const Deck& a = m_decks[armed];
        if (a.play && a.play->toBool() && deckHasKey(armed) && pickReference(armed, true) >= 0) {
            followed = true;
            m_decks[armed].reference = pickReference(armed, true);
        }
    }
    setStatus(armed, followed ? 0 : (noKey ? 2 : (waiting ? 1 : (anyIncoming ? 1 : 3))));
    updateConfirmations();
}

void KeySyncFollower::updateConfirmations() {
    for (int deck = 0; deck < kDecks; ++deck) {
        updateConfirmation(deck);
    }
}

void KeySyncFollower::updateConfirmation(int deck) {
    Deck& d = m_decks[deck];
    if (!d.confirmed) {
        return;
    }
    int value = -1;
    keychroma::Verdict verdict;
    int shift = 0;
    const int reference = d.reference;
    if (isEnabled(deck) && d.status && static_cast<int>(d.status->get()) == 0 &&
            reference >= 0 && reference < kDecks && reference != deck && d.pitch &&
            m_decks[reference].pitch) {
        PlayerInfo& playerInfo = PlayerInfo::instance();
        const TrackPointer pFollower = playerInfo.getTrackInfo(PlayerManager::groupForDeck(deck));
        const TrackPointer pLeader =
                playerInfo.getTrackInfo(PlayerManager::groupForDeck(reference));
        KeyChromaCache* pCache = KeyChromaCache::instance();
        // Both asked for, so that both are worked out while waiting
        const auto follower = pCache->profile(pFollower);
        const auto leader = pCache->profile(pLeader);
        if (follower && leader && follower->valid && leader->valid) {
            // The semitones between the two as they sound now (each from its file
            // key); what is left of a semitone counts as tuning
            const double between = d.pitch->get() - m_decks[reference].pitch->get();
            shift = static_cast<int>(std::lround(between));
            keychroma::Profile moved = *follower;
            moved.tuningCents += (between - shift) * 100;
            verdict = keychroma::judge(moved, *leader, shift);
            value = verdict.confirmed ? 1 : 0;
        }
    }
    if (static_cast<int>(d.confirmed->get()) != value) {
        d.confirmed->set(value);
        if (value >= 0) {
            kLogger.info() << "deck" << (deck + 1) << "following deck" << (reference + 1)
                           << "shift" << shift << (value ? "CONFIRMED" : "not confirmed")
                           << "by the audio: smoothest shift" << verdict.smoothestShift
                           << "most similar" << verdict.mostSimilarShift << "margin"
                           << verdict.margin << "tuning difference"
                           << verdict.tuningDifferenceCents << "cents";
        }
    }
}

} // namespace qml
} // namespace mixxx
