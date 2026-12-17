#include "library/favouritetracks.h"

#include <QCoreApplication>
#include <QMetaObject>
#include <QMutexLocker>
#include <QSqlError>
#include <QSqlQuery>
#include <QThread>

#include "moc_favouritetracks.cpp"
#include "track/track.h"
#include "util/logger.h"

namespace {
const mixxx::Logger kLogger("FavouriteTracks");
} // namespace

FavouriteTracks* FavouriteTracks::instance() {
    static FavouriteTracks* s_pInstance = []() {
        auto* pInstance = new FavouriteTracks();
        // It talks to the database: the main thread, whichever thread asks for it first
        if (QCoreApplication::instance() &&
                pInstance->thread() != QCoreApplication::instance()->thread()) {
            pInstance->moveToThread(QCoreApplication::instance()->thread());
        }
        return pInstance;
    }();
    return s_pInstance;
}

void FavouriteTracks::load(const QSqlDatabase& database) {
    {
        QMutexLocker locker(&m_mutex);
        if (m_loaded) {
            return;
        }
        m_loaded = true;
    }
    m_database = database;
    // The skulls (own table: created here, kept with the library)
    QSqlQuery skulls(database);
    if (!skulls.exec(QStringLiteral(
                "CREATE TABLE IF NOT EXISTS uboros_skull (location TEXT PRIMARY KEY)")) ||
            !skulls.exec(QStringLiteral("SELECT location FROM uboros_skull"))) {
        kLogger.warning() << "Cannot read the skulls:" << skulls.lastError();
    } else {
        QMutexLocker locker(&m_mutex);
        while (skulls.next()) {
            m_skulls.insert(skulls.value(0).toString());
        }
        kLogger.info() << m_skulls.size() << "skull tracks";
    }
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral(
                "SELECT track_locations.location FROM library JOIN track_locations"
                " ON library.location=track_locations.id"
                " WHERE library.rating>0 AND library.mixxx_deleted=0"))) {
        kLogger.warning() << "Cannot read the favourites:" << query.lastError();
        return;
    }
    int count = 0;
    {
        QMutexLocker locker(&m_mutex);
        while (query.next()) {
            const QString location = query.value(0).toString();
            // A change made before this reading finished is newer
            if (!m_state.contains(location)) {
                m_state.insert(location, true);
                count++;
            }
        }
    }
    kLogger.info() << count << "favourite tracks";
    if (count > 0 || !m_skulls.isEmpty()) {
        emit changed();
    }
}

int FavouriteTracks::state(const QString& location) const {
    if (location.isEmpty()) {
        return -1;
    }
    QMutexLocker locker(&m_mutex);
    const auto it = m_state.constFind(location);
    if (it == m_state.constEnd()) {
        return -1;
    }
    return it.value() ? 1 : 0;
}

void FavouriteTracks::ratingSet(const QString& location, int rating) {
    if (location.isEmpty()) {
        return;
    }
    const bool on = rating > 0;
    {
        QMutexLocker locker(&m_mutex);
        const auto it = m_state.constFind(location);
        if (it != m_state.constEnd() && it.value() == on) {
            return;
        }
        m_state.insert(location, on);
    }
    emit changed();
}

bool FavouriteTracks::skull(const QString& location) const {
    if (location.isEmpty()) {
        return false;
    }
    QMutexLocker locker(&m_mutex);
    return m_skulls.contains(location);
}

void FavouriteTracks::setSkull(const QString& location, bool on) {
    if (location.isEmpty()) {
        return;
    }
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(
                this,
                [this, location, on]() { setSkull(location, on); },
                Qt::QueuedConnection);
        return;
    }
    {
        QMutexLocker locker(&m_mutex);
        if (m_skulls.contains(location) == on) {
            return;
        }
        if (on) {
            m_skulls.insert(location);
        } else {
            m_skulls.remove(location);
        }
    }
    if (m_database.isValid() && m_database.isOpen()) {
        // The table is made again if it is not there (a first run, a database from a backup)
        QSqlQuery(m_database).exec(QStringLiteral(
                "CREATE TABLE IF NOT EXISTS uboros_skull (location TEXT PRIMARY KEY)"));
        QSqlQuery query(m_database);
        query.prepare(on ? QStringLiteral("INSERT OR IGNORE INTO uboros_skull (location) VALUES (?)")
                         : QStringLiteral("DELETE FROM uboros_skull WHERE location=?"));
        query.addBindValue(location);
        if (!query.exec()) {
            kLogger.warning() << "Cannot save the skull:" << query.lastError();
        }
    } else {
        kLogger.warning() << "Skull not saved: the library database is not known yet";
    }
    emit changed();
}

int FavouriteTracks::cycleMarks(const TrackPointer& pTrack) {
    if (!pTrack) {
        return 0;
    }
    const QString location = pTrack->getLocation();
    const int state = FavouriteTracks::state(location);
    // What the lists show: the star kept by location, otherwise the rating of the track
    const bool star = state >= 0 ? state > 0 : pTrack->getRating() > 0;
    const bool hasSkull = skull(location);
    if (hasSkull) {
        // star and skull (or the skull alone): all off
        setSkull(location, false);
        if (star) {
            pTrack->setRating(0);
            ratingSet(location, 0);
        }
        return 0;
    }
    if (star) {
        setSkull(location, true);
        return 3;
    }
    pTrack->setRating(1);
    ratingSet(location, 1);
    return 1;
}
