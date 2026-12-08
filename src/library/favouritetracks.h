#pragma once

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QSqlDatabase>
#include <QString>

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
/// Thread safe: Track::setRating can run on any thread; changed() is a queued notification
/// for the objects that live in the main thread.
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

  signals:
    void changed();

  private:
    FavouriteTracks() = default;

    mutable QMutex m_mutex;
    QHash<QString, bool> m_state;
    bool m_loaded = false;
};
