#include "qml/qmllibrarytracklistmodel.h"

#include <qnamespace.h>

#include <QObject>
#include <QPointer>
#include <QSet>
#include <QQmlEngine>
#include <QRegularExpression>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QVariant>

#include "library/basesqltablemodel.h"
#include "library/basetracktablemodel.h"
#include "library/columncache.h"
#include "library/favouritetracks.h"
#include "library/trackavailability.h"
#include "mixer/playerinfo.h"
#include "sources/stemsidecar.h"
#include "moc_qmllibrarytracklistmodel.cpp"
#include "qml/asyncimageprovider.h"
#include "qml/qmllibrarytracklistcolumn.h"
#include "qml_owned_ptr.h"
#include "qmltrackproxy.h"
#include "track/track.h"
#include "util/assert.h"
#include "util/parented_ptr.h"

namespace mixxx {
namespace qml {
namespace {
const QHash<int, QByteArray> kRoleNames = {
        {Qt::DisplayRole, "display"},
        {Qt::DecorationRole, "decoration"},
        {QmlLibraryTrackListModel::Delegate, "delegate"},
        {QmlLibraryTrackListModel::Track, "track"},
        {QmlLibraryTrackListModel::FileURL, "file_url"},
        {QmlLibraryTrackListModel::CoverArt, "cover_art"},
        {QmlLibraryTrackListModel::Played, "played"},
        {QmlLibraryTrackListModel::HasStems, "has_stems"},
        {QmlLibraryTrackListModel::Favourite, "favourite"},
        {QmlLibraryTrackListModel::Skull, "skull"},
};

// Locations of the tracks played in this session (the history marks a track
// as played when it becomes the current playing track). Shared by all lists,
// so tracks of external sources (rekordbox devices, folders), which have no
// "played" column, are marked too.
QSet<QString>& playedLocations() {
    static QSet<QString> s_locations;
    return s_locations;
}

QColor colorFromRgbCode(double colorValue) {
    if (colorValue < 0 || colorValue > 0xFFFFFF) {
        return {};
    }

    QRgb rgbValue = static_cast<QRgb>(colorValue) | 0xFF000000;
    return QColor(rgbValue);
}
} // namespace

QmlLibraryTrackListModel::QmlLibraryTrackListModel(
        const QList<QmlLibraryTrackListColumn*>& librarySource,
        QAbstractItemModel* pModel,
        QObject* pParent,
        bool tracksOnDisplay,
        bool searchable)
        : QIdentityProxyModel(pParent),
          m_columns(),
          m_tracksOnDisplay(tracksOnDisplay),
          m_searchable(false) {
    m_columns.reserve(librarySource.size());
    for (const auto* pColumn : std::as_const(librarySource)) {
        m_columns.emplace_back(make_parented<QmlLibraryTrackListColumn>(this,
                pColumn->label(),
                pColumn->fillSpan(),
                pColumn->columnIdx(),
                pColumn->preferredWidth(),
                pColumn->delegate(),
                pColumn->role()));
    }

    auto* pTrackModel = dynamic_cast<TrackModel*>(pModel);
    VERIFY_OR_DEBUG_ASSERT(pTrackModel) {
        return;
    }
    // Only the SQL based models filter by text (the file browser ignores
    // search()); the others have no search field
    auto* const pSqlModel = qobject_cast<BaseSqlTableModel*>(pModel);
    m_searchable = searchable && pSqlModel != nullptr;
    if (m_searchable) {
        // The table model may be shared with other lists (all tracks, the
        // playlists...) and keep the text of the previous one: every list
        // starts unfiltered. The filter of the source itself (artist, folder)
        // is the extra filter of the model, not the search.
        pSqlModel->setSearch(QString());
    }
    pTrackModel->select();
    setSourceModel(pModel);

    // The files of the library were checked again (a drive plugged or removed,
    // a copy deleted): read the rows again, the tracks that are not there left the list
    if (pSqlModel != nullptr) {
        if (auto* pAvailability = TrackAvailability::instance()) {
            connect(pAvailability,
                    &TrackAvailability::finished,
                    this,
                    [pGuard = QPointer<BaseSqlTableModel>(pSqlModel)](bool changed) {
                        if (changed && pGuard) {
                            pGuard->select();
                        }
                    });
        }
    }

    // A star was set or removed (here, on a deck, from the controller): the visible rows ask again
    connect(FavouriteTracks::instance(),
            &FavouriteTracks::changed,
            this,
            [this]() {
                if (rowCount() > 0 && columnCount() > 0) {
                    emit dataChanged(index(0, 0),
                            index(rowCount() - 1, columnCount() - 1),
                            {Favourite, Skull});
                }
            },
            Qt::QueuedConnection);

    connect(&PlayerInfo::instance(),
            &PlayerInfo::currentPlayingTrackChanged,
            this,
            [this](TrackPointer pTrack) {
                if (!pTrack) {
                    return;
                }
                const QString location = pTrack->getLocation();
                if (location.isEmpty()) {
                    return;
                }
                // Every list refreshes, also when another list added it first
                playedLocations().insert(location);
                if (rowCount() > 0 && columnCount() > 0) {
                    emit dataChanged(index(0, 0),
                            index(rowCount() - 1, columnCount() - 1),
                            {Played});
                }
            });
}

QVariant QmlLibraryTrackListModel::data(const QModelIndex& proxyIndex, int role) const {
    if (!proxyIndex.isValid()) {
        return {};
    }

    VERIFY_OR_DEBUG_ASSERT(checkIndex(proxyIndex)) {
        return {};
    }
    auto columnIdx = proxyIndex.column();
    VERIFY_OR_DEBUG_ASSERT(columnIdx >= 0 || columnIdx < m_columns.size()) {
        return {};
    }

    auto* const pTrackTableModel = qobject_cast<BaseTrackTableModel*>(sourceModel());
    auto* const pTrackModel = dynamic_cast<TrackModel*>(sourceModel());

    const auto& pColumn = m_columns[columnIdx];

    switch (role) {
    case Track: {
        if (pTrackModel == nullptr || !m_tracksOnDisplay) {
            // For sources outside of the library, getTrack() imports the
            // file. Don't do that for every displayed row, the track is
            // requested with getTrack(row) when it is really needed.
            return {};
        }
        auto pTrack = make_qml_owned<QmlTrackProxy>(pTrackModel->getTrack(
                QIdentityProxyModel::mapToSource(proxyIndex)));
        return QVariant::fromValue(pTrack.get());
    }
    case Qt::DecorationRole: {
        if (pTrackTableModel == nullptr) {
            return QColor();
        };
        return colorFromRgbCode(QIdentityProxyModel::data(
                proxyIndex.siblingAtColumn(pTrackTableModel->fieldIndex(
                        ColumnCache::COLUMN_LIBRARYTABLE_COLOR)),
                Qt::DisplayRole)
                        .toDouble());
    }
    case CoverArt: {
        QString location;
        if (pTrackTableModel != nullptr) {
            location = QIdentityProxyModel::data(
                    proxyIndex.siblingAtColumn(pTrackTableModel->fieldIndex(
                            ColumnCache::COLUMN_TRACKLOCATIONSTABLE_LOCATION)),
                    Qt::DisplayRole)
                               .toString();
        } else if (pTrackModel != nullptr && !m_tracksOnDisplay) {
            location = pTrackModel->getTrackLocation(
                    QIdentityProxyModel::mapToSource(proxyIndex));
        } else if (pTrackModel != nullptr) {
            auto pTrack = pTrackModel->getTrack(
                    QIdentityProxyModel::mapToSource(proxyIndex));
            location = pTrack->getCoverInfo().coverLocation;
        }
        if (location.isEmpty()) {
            return {};
        }

        return AsyncImageProvider::trackLocationToCoverArtUrl(location);
    }
    case FileURL: {
        if (pTrackModel == nullptr) {
            return {};
        }
        return pTrackModel->getTrackUrl(QIdentityProxyModel::mapToSource(proxyIndex));
    }
    case Delegate:
        return QVariant::fromValue(pColumn->delegate());
        break;
    case HasStems: {
        if (pTrackModel == nullptr) {
            return false;
        }
        return mixxx::trackHasStems(pTrackModel->getTrackLocation(
                QIdentityProxyModel::mapToSource(proxyIndex)));
    }
    case Skull: {
        if (pTrackModel == nullptr) {
            return false;
        }
        return FavouriteTracks::instance()->skull(pTrackModel->getTrackLocation(
                QIdentityProxyModel::mapToSource(proxyIndex)));
    }
    case Favourite: {
        if (pTrackModel == nullptr) {
            return false;
        }
        // By file: a list of a drive (rekordbox export) has no rating of ours in its rows.
        // A file the star does not know yet shows the rating its own row has, if any.
        const int state = FavouriteTracks::instance()->state(pTrackModel->getTrackLocation(
                QIdentityProxyModel::mapToSource(proxyIndex)));
        if (state >= 0) {
            return state > 0;
        }
        if (pTrackTableModel != nullptr) {
            const int ratingColumn = pTrackTableModel->fieldIndex(
                    ColumnCache::COLUMN_LIBRARYTABLE_RATING);
            if (ratingColumn >= 0) {
                return QIdentityProxyModel::data(proxyIndex.siblingAtColumn(ratingColumn),
                               Qt::DisplayRole)
                               .toInt() > 0;
            }
        }
        return false;
    }
    case Played: {
        if (pTrackTableModel != nullptr) {
            const int playedColumn = pTrackTableModel->fieldIndex(
                    ColumnCache::COLUMN_LIBRARYTABLE_PLAYED);
            if (playedColumn >= 0 &&
                    QIdentityProxyModel::data(proxyIndex.siblingAtColumn(playedColumn),
                            Qt::DisplayRole)
                            .toBool()) {
                return true;
            }
        }
        if (playedLocations().isEmpty() || pTrackModel == nullptr) {
            return false;
        }
        return playedLocations().contains(pTrackModel->getTrackLocation(
                QIdentityProxyModel::mapToSource(proxyIndex)));
    }
    }
    if (pColumn->columnIdx() < 0) {
        // Use proxyIndex.column()
        return QIdentityProxyModel::data(proxyIndex, role);
    }
    return QIdentityProxyModel::data(
            proxyIndex.siblingAtColumn(pTrackTableModel != nullptr
                            ? pTrackTableModel->fieldIndex(
                                      static_cast<ColumnCache::Column>(
                                              pColumn->columnIdx()))
                            : pColumn->columnIdx()),
            role);
}

void QmlLibraryTrackListModel::setSearchText(const QString& text) {
    // '|' (and the word OR) split the query into alternatives in the search
    // syntax, which would let the rows of the source filter through: the
    // field is a plain "all these words" search
    QString clean = text;
    clean.replace(QLatin1Char('|'), QLatin1Char(' '));
    // (the operator is the upper case word only)
    static const QRegularExpression kOrWord(QStringLiteral("\\bOR\\b"));
    clean.replace(kOrWord, QStringLiteral("or"));
    clean = clean.simplified();
    if (!m_searchable || clean == m_searchText) {
        return;
    }
    auto* const pTrackModel = dynamic_cast<TrackModel*>(sourceModel());
    VERIFY_OR_DEBUG_ASSERT(pTrackModel) {
        return;
    }
    m_searchText = clean;
    // BaseSqlTableModel: stores the text and reads the rows again (the
    // filter runs in the database, once per change of the text)
    pTrackModel->search(clean);
    emit searchTextChanged();
}

int QmlLibraryTrackListModel::columnCount(const QModelIndex& parent) const {
    VERIFY_OR_DEBUG_ASSERT(static_cast<QmlLibraryTrackListModel*>(
                                   parent.internalPointer()) != this) {
        return 0;
    }
    return m_columns.size();
}

QVariant QmlLibraryTrackListModel::headerData(
        int section, Qt::Orientation orientation, int role) const {
    VERIFY_OR_DEBUG_ASSERT(section >= 0 || section < m_columns.size()) {
        return {};
    }
    // TODO role
    return m_columns[section]->label();
}

QHash<int, QByteArray> QmlLibraryTrackListModel::roleNames() const {
    return kRoleNames;
}

QUrl QmlLibraryTrackListModel::getUrl(int row) const {
    auto* const pTrackModel = dynamic_cast<TrackModel*>(sourceModel());

    if (pTrackModel == nullptr) {
        // TODO search for column with role
        return {};
    }
    return pTrackModel->getTrackUrl(sourceModel()->index(row, 0));
}

QmlTrackProxy* QmlLibraryTrackListModel::getTrack(int row) const {
    auto* const pTrackModel = dynamic_cast<TrackModel*>(sourceModel());

    if (pTrackModel == nullptr) {
        // TODO search for column with role
        return {};
    }
    return make_qml_owned<QmlTrackProxy>(pTrackModel->getTrack(sourceModel()->index(row, 0)));
}

bool QmlLibraryTrackListModel::toggleFavourite(int row) {
    auto* const pTrackModel = dynamic_cast<TrackModel*>(sourceModel());
    if (pTrackModel == nullptr || row < 0 || row >= rowCount()) {
        return false;
    }
    const bool wasFavourite = data(index(row, 0), Favourite).toBool();
    // For a drive that is not in the library yet, getTrack() imports the file
    const TrackPointer pTrack = pTrackModel->getTrack(sourceModel()->index(row, 0));
    if (!pTrack) {
        return false;
    }
    pTrack->setRating(wasFavourite ? 0 : 1);
    // (Track::setRating tells the lists and the decks, once the rating really changed)
    FavouriteTracks::instance()->ratingSet(pTrack->getLocation(), wasFavourite ? 0 : 1);
    return !wasFavourite;
}

bool QmlLibraryTrackListModel::toggleSkull(int row) {
    auto* const pTrackModel = dynamic_cast<TrackModel*>(sourceModel());
    if (pTrackModel == nullptr || row < 0 || row >= rowCount()) {
        return false;
    }
    const QString location = pTrackModel->getTrackLocation(sourceModel()->index(row, 0));
    const bool on = !FavouriteTracks::instance()->skull(location);
    FavouriteTracks::instance()->setSkull(location, on);
    return on;
}

void QmlLibraryTrackListModel::cycleMarks(int row) {
    auto* const pTrackModel = dynamic_cast<TrackModel*>(sourceModel());
    if (pTrackModel == nullptr || row < 0 || row >= rowCount()) {
        return;
    }
    // For a drive that is not in the library yet, getTrack() imports the file
    FavouriteTracks::instance()->cycleMarks(
            pTrackModel->getTrack(sourceModel()->index(row, 0)));
}

TrackModel::Capabilities QmlLibraryTrackListModel::getCapabilities() const {
    auto* const pTrackModel = dynamic_cast<TrackModel*>(sourceModel());

    if (pTrackModel != nullptr) {
        return pTrackModel->getCapabilities();
    }
    return TrackModel::Capability::None;
}
bool QmlLibraryTrackListModel::hasCapabilities(TrackModel::Capabilities caps) const {
    return (getCapabilities() & caps) == caps;
}
void QmlLibraryTrackListModel::sort(int column, Qt::SortOrder order) {
    VERIFY_OR_DEBUG_ASSERT(column >= 0 || column < m_columns.size()) {
        return;
    }
    const auto& pColumn = m_columns[column];
    emit layoutAboutToBeChanged(QList<QPersistentModelIndex>(),
            QAbstractItemModel::VerticalSortHint);
    if (pColumn->columnIdx() < 0) {
        // Use proxyIndex.column()
        return sourceModel()->sort(column, order);
    }
    auto* const pTrackTableModel = qobject_cast<BaseTrackTableModel*>(sourceModel());
    sourceModel()->sort(pTrackTableModel != nullptr
                    ? pTrackTableModel->fieldIndex(
                              static_cast<ColumnCache::Column>(
                                      pColumn->columnIdx()))
                    : pColumn->columnIdx(),
            order);
    emit layoutChanged(QList<QPersistentModelIndex>(), QAbstractItemModel::VerticalSortHint);
}

} // namespace qml
} // namespace mixxx
