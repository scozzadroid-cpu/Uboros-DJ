#pragma once

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QSqlDatabase>
#include <QString>

#include "track/track_decl.h"

/// The "star" of the Ubøros library: a track is a favourite or it is not (no 1-5 votes).
/// It is kept in the rating of the track (`library.rating`: 0 = no star, anything above =
/// star), so that it is saved with the track and travels to a rekordbox export as one star.
///
/// This class is the one place that knows which files are favourites, by file location:
/// the lists of the library, the decks and the controller mapping all ask it. A list of an
/// external source (the rekordbox export of a USB drive) has no rating of ours in its rows;
/// by location its tracks still show their star once they have been starred. Track::setRating
/// keeps it up to date, so any change of a rating, from wherever it comes, reaches the lists.
///
/// The SKULL is the other mark of a track (09/12/2026): a song that is dangerous to play in an
/// evening, good but not for dancing. It is not a rating: it is kept apart, by file location, in
/// the table `uboros_skull` of the library database, so that it never mixes with the stars of
/// rekordbox or of the files. A track may have the star, the skull, both or none.
///
/// Thread safe: Track::setRating can run on any thread; changed() is a queued notification
/// for the objects that live in the main thread. The skull is written to the database from the
/// main thread (a call from another thread is handed over to it).
class FavouriteTracks : public QObject {
    Q_OBJECT
  public:
    static FavouriteTracks* instance();

    /// Reads the tracks that already have a rating above 0 (once; later calls do nothing).
    /// Called by the library when it is ready.
    void load(const QSqlDatabase& database);

    /// 1 = favourite, 0 = not, -1 = this class does not know the location (the list should
    /// look at the rating of its own row).
    int state(const QString& location) const;

    /// A rating was set on the track with this location (Track::setRating).
    void ratingSet(const QString& location, int rating);

    /// The skull of the file with this location
    bool skull(const QString& location) const;
    /// Puts the skull on the file or takes it off (saved at once; changed() follows)
    void setSkull(const QString& location, bool on);

    /// The marks of a track in turn, the way the controller does it (SHIFT + BEAT): none ->
    /// star -> star and skull -> none. With a skull alone (set from the touch screen) the next
    /// one clears it. Returns what the track has now: bit 0 = star, bit 1 = skull.
    int cycleMarks(const TrackPointer& pTrack);

  signals:
    void changed();

  private:
    FavouriteTracks() = default;

    mutable QMutex m_mutex;
    QHash<QString, bool> m_state;
    QSet<QString> m_skulls;
    QSqlDatabase m_database;
    bool m_loaded = false;
};
