#include "library/favouritetracks.h"

#include <QMutexLocker>
#include <QSqlError>
#include <QSqlQuery>

#include "moc_favouritetracks.cpp"
#include "util/logger.h"

namespace {
const mixxx::Logger kLogger("FavouriteTracks");
} // namespace

FavouriteTracks* FavouriteTracks::instance() {
    static FavouriteTracks* s_pInstance = new FavouriteTracks();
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
    if (count > 0) {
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
