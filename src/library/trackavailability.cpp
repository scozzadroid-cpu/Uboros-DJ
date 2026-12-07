#include "library/trackavailability.h"

#include <QDir>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QStringList>
#include <QThread>
#include <QVector>
#include <QtConcurrentRun>
#include <QtDebug>
#include <algorithm>

#include "library/queryutil.h"
#include "moc_trackavailability.cpp"
#include "util/db/dbconnectionpooled.h"
#include "util/db/dbconnectionpooler.h"
#include "util/logger.h"

namespace {

const mixxx::Logger kLogger("TrackAvailability");

// Placeholder folders: declared at start-up, read by the worker thread
QMutex s_placeholderMutex;
QStringList s_placeholderRoots; // each one ends with '/'

QStringList placeholderRoots() {
    const QMutexLocker locker(&s_placeholderMutex);
    return s_placeholderRoots;
}

/// Returns the number of flags changed, -1 when the database could not be used
int verifyFiles(mixxx::DbConnectionPoolPtr pDbConnectionPool) {
    const mixxx::DbConnectionPooler dbConnectionPooler(pDbConnectionPool);
    QSqlDatabase database = mixxx::DbConnectionPooled(pDbConnectionPool);
    if (!database.isOpen()) {
        return -1;
    }
    QThread::currentThread()->setPriority(QThread::LowPriority);

    struct Change {
        int id;
        int fsDeleted;
    };
    QVector<Change> changes;
    const QStringList roots = placeholderRoots();
    {
        QSqlQuery query(database);
        query.setForwardOnly(true);
        if (!query.exec(QStringLiteral(
                    "SELECT track_locations.id, track_locations.location, "
                    "track_locations.fs_deleted, library.mixxx_deleted "
                    "FROM track_locations "
                    "LEFT JOIN library ON library.location = track_locations.id"))) {
            LOG_FAILED_QUERY(query);
            return -1;
        }
        while (query.next()) {
            const QString location = query.value(1).toString();
            if (location.isEmpty()) {
                continue;
            }
            // A hidden track in a placeholder folder is listed before its file
            // exists: not missing (and one marked before is put right)
            const bool placeholder = query.value(3).toInt() > 0 &&
                    std::any_of(roots.cbegin(), roots.cend(), [&location](const QString& root) {
                        return location.startsWith(root);
                    });
            const int want = placeholder || QFileInfo::exists(location) ? 0 : 1;
            if (want != query.value(2).toInt()) {
                changes.append({query.value(0).toInt(), want});
            }
        }
    }
    if (changes.isEmpty()) {
        return 0;
    }
    ScopedTransaction transaction(database);
    QSqlQuery update(database);
    update.prepare(QStringLiteral("UPDATE track_locations SET fs_deleted=:v WHERE id=:id"));
    for (const Change& change : std::as_const(changes)) {
        update.bindValue(QStringLiteral(":v"), change.fsDeleted);
        update.bindValue(QStringLiteral(":id"), change.id);
        if (!update.exec()) {
            LOG_FAILED_QUERY(update);
        }
    }
    transaction.commit();
    return static_cast<int>(changes.size());
}

} // namespace

TrackAvailability::TrackAvailability(
        mixxx::DbConnectionPoolPtr pDbConnectionPool, QObject* pParent)
        : QObject(pParent),
          m_pDbConnectionPool(std::move(pDbConnectionPool)) {
    s_pInstance = this;
    connect(&m_watcher, &QFutureWatcher<int>::finished, this, &TrackAvailability::onFinished);
}

TrackAvailability::~TrackAvailability() {
    if (s_pInstance == this) {
        s_pInstance = nullptr;
    }
    m_future.waitForFinished();
}

// static
void TrackAvailability::addPlaceholderRoot(const QString& path) {
    if (path.isEmpty()) {
        return;
    }
    const QString root = QDir::cleanPath(path) + QLatin1Char('/');
    const QMutexLocker locker(&s_placeholderMutex);
    if (!s_placeholderRoots.contains(root)) {
        s_placeholderRoots.append(root);
    }
}

void TrackAvailability::verify() {
    if (m_future.isRunning()) {
        m_again = true;
        return;
    }
    m_again = false;
    m_future = QtConcurrent::run(verifyFiles, m_pDbConnectionPool);
    m_watcher.setFuture(m_future);
}

void TrackAvailability::onFinished() {
    const int changed = m_future.result();
    m_hasRun = true;
    if (changed > 0) {
        kLogger.info() << changed << "track(s) changed between present and missing";
    }
    emit finished(changed > 0);
    if (m_again) {
        verify();
    }
}
