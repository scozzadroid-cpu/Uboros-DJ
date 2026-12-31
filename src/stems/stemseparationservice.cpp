#include "stems/stemseparationservice.h"

#include <utility>
#ifdef __linux__
#include <pthread.h>
#endif
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>
#include <QDir>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

#include "control/controlobject.h"
#include "control/controlpushbutton.h"
#include "moc_stemseparationservice.cpp"
#include "sources/soundsourceproxy.h"
#include "stems/htdemucs.h"
#include "stems/resamplingseparator.h"
#include "stems/scnet.h"
#include "stems/spleeter.h"
#include "stems/stemcache.h"
#include "stems/stemstore.h"
#include "util/androidpower.h"
#include "track/track.h"
#include "util/logger.h"
#include "soundio/audiocallbackstats.h"
#include "util/androidexitreason.h"
#include "util/threadpriority.h"

namespace mixxx {
namespace stems {

namespace {

const Logger kLogger("StemSeparation");

const QString kStemsGroup = QStringLiteral("[Stems]");
const ConfigKey kInstantStemsKey(kStemsGroup, QStringLiteral("InstantStems"));
const ConfigKey kQualityKey(kStemsGroup, QStringLiteral("Quality"));
const ConfigKey kBestWhenIdleKey(kStemsGroup, QStringLiteral("BestWhenIdle"));
const ConfigKey kLiveStemsKey(kStemsGroup, QStringLiteral("LiveStems"));
const ConfigKey kKeepStemsKey(kStemsGroup, QStringLiteral("KeepStems"));
const ConfigKey kKeepLimitKey(kStemsGroup, QStringLiteral("KeepLimitGB"));
constexpr int kDefaultKeepLimitGB = 10;
// pickJob(): not a segment, the decoded audio of the job is to be freed
constexpr int kReleaseAudio = -2;
// Heat and battery are looked at this often (x 200 ms)
constexpr int kPowerCheckTicks = 25;
// Speed test (multiple of real time, 0 = not measured) and the revision of the
// test they come from: raised when models or kernels change, the test then runs again
const ConfigKey kSpeedLightKey(kStemsGroup, QStringLiteral("SpeedLight"));
const ConfigKey kSpeedBalancedKey(kStemsGroup, QStringLiteral("SpeedBalanced"));
const ConfigKey kSpeedBestKey(kStemsGroup, QStringLiteral("SpeedBest"));
const ConfigKey kSpeedRevisionKey(kStemsGroup, QStringLiteral("SpeedRevision"));
constexpr int kSpeedRevision = 2; // 2: the automatic start of revision 1 never reached the worker
// The test of a new revision starts this long after the start, if no deck plays
constexpr double kSpeedTestDelaySeconds = 45.0;
// "Stems: track too long" on the deck
constexpr int kTooLongShownMs = 4000;
// The automatic quality is the balanced one (htdemucs) unless the test measured
// less than this: a phone below it cannot keep ahead of two playing decks
// (each needs kMinSpeed). Measured on the POCO F4 GT: 2.0x without kernel
// tuning, ~3x tuned
constexpr double kAutoMinBalancedSpeed = 1.6;
// The best quality (SCNet, only while no deck plays) is skipped below this: a
// track would take more than 2.5 times its length. POCO F4 GT: ~0.65x
constexpr double kBestMinSpeed = 0.4;

// The separation of a playing deck must stay ahead of the play position.
// Below this multiple of real time, measured over a few segments while the
// deck plays, the phone is too slow for the current quality.
constexpr double kMinSpeed = 1.2;
constexpr int kSlowSegmentsToReport = 3;
// The playing deck reached audio whose stems were requested and are still
// missing, for this long in total
constexpr double kStarvedSecondsToReport = 6.0;
// Audio callbacks over their budget while the separation runs, within one
// 10 s window
constexpr quint32 kOverBudgetToReport = 4;
constexpr int kOverBudgetWindowTicks = 50; // x 200 ms
// demucs overlap: 0.1 as the stems prepared on the PC (stems/stemify_usb.py),
// 0.25 would cost a third more segments
constexpr double kOverlap = 0.1;

std::atomic<bool> s_instantStems{true};
QPointer<StemSeparationService> s_pInstance;

QString stemsDataDir() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
            QStringLiteral("/stems");
}

QString speedTestMarkerPath() {
    return stemsDataDir() + QStringLiteral("/speedtest_running_rev%1").arg(kSpeedRevision);
}

// Tests the app ended in the middle of, before the automatic start gives up
constexpr int kMaxUnfinishedSpeedTests = 3;

void writeSpeedTestMarker(int unfinished) {
    QFile marker(speedTestMarkerPath());
    if (marker.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        marker.write(QByteArray::number(unfinished));
    }
}

} // namespace

bool instantStemsEnabled() {
    return s_instantStems.load(std::memory_order_relaxed);
}

QList<StemInfo> instantStemInfos() {
    return {StemInfo(QObject::tr("Drums"), QColor(0xFF, 0x40, 0x40)),
            StemInfo(QObject::tr("Bass + Melody"), QColor(0x00, 0xC8, 0xFF)),
            StemInfo(QString(), QColor(Qt::darkGray)),
            StemInfo(QObject::tr("Vocals"), QColor(0x40, 0xFF, 0x60))};
}

struct StemSeparationService::Job {
    QString group;
    TrackPointer pTrack;
    std::shared_ptr<StemCache> pCache;
    ControlObject* pPlayPosition = nullptr;
    ControlObject* pPlay = nullptr;
    std::atomic<bool> cancelled{false};
    /// Done or failed: never queued again
    std::atomic<bool> finished{false};
    /// Not decoded yet because of another job, see waitsForOther()
    std::atomic<bool> waiting{false};
    /// SMART CFX asked for its stems (main thread)
    bool requested = false;
    // Worker thread only
    bool prepared = false;
    bool failed = false;
    std::unique_ptr<Separator> pSeparator;
    /// Quality of this separation
    StemCache::Level level = StemCache::kBalanced;
    /// The pass at the best quality while no deck plays
    bool idle = false;
};

StemSeparationService::StemSeparationService(
        UserSettingsPointer pConfig, int deckCount, QObject* pParent)
        : QObject(pParent),
          m_pConfig(pConfig) {
    s_instantStems.store(m_pConfig->getValue(kInstantStemsKey, true));
    m_pQuality = new ControlObject(ConfigKey(kStemsGroup, QStringLiteral("quality")));
    m_pQuality->setParent(this);
    m_pQuality->set(std::clamp(m_pConfig->getValue(kQualityKey, 0), 0, 2));
    connect(m_pQuality, &ControlObject::valueChanged, this, [this](double value) {
        const int quality = std::clamp(static_cast<int>(value), 0, 2);
        m_pConfig->setValue(kQualityKey, quality);
        // Android may kill the app without a clean exit: store now
        m_pConfig->save();
        kLogger.info() << "Quality set to" << quality;
        restartLiveJobs();
    });
    m_pSlowDetected = new ControlObject(ConfigKey(kStemsGroup, QStringLiteral("slow_detected")));
    m_pSlowDetected->setParent(this);
    m_pBestWhenIdle = new ControlObject(ConfigKey(kStemsGroup, QStringLiteral("best_when_idle")));
    m_pBestWhenIdle->setParent(this);
    m_pBestWhenIdle->set(m_pConfig->getValue(kBestWhenIdleKey, true) ? 1 : 0);
    connect(m_pBestWhenIdle, &ControlObject::valueChanged, this, [this](double value) {
        m_pConfig->setValue(kBestWhenIdleKey, value > 0 ? 1 : 0);
        m_pConfig->save();
        std::lock_guard<std::mutex> lock(m_mutex);
        m_wake.notify_all();
    });
    m_pLiveStems = new ControlObject(ConfigKey(kStemsGroup, QStringLiteral("live_stems")));
    m_pLiveStems->setParent(this);
    m_pLiveStems->set(m_pConfig->getValue(kLiveStemsKey, false) ? 1 : 0);
    connect(m_pLiveStems, &ControlObject::valueChanged, this, [this](double value) {
        m_pConfig->setValue(kLiveStemsKey, value > 0 ? 1 : 0);
        m_pConfig->save();
        kLogger.info() << "Live stems" << (value > 0 ? "on" : "off");
        if (value > 0) {
            // The tracks already loaded too (the long ones wait to be asked)
            for (const auto& pDeck : m_decks) {
                if (!pDeck->realStems && pDeck->pJob && isAutoLength(*pDeck->pJob->pCache)) {
                    requestSeparation(pDeck.get());
                }
            }
        }
    });
    m_pSpeed = new ControlObject(ConfigKey(kStemsGroup, QStringLiteral("speed")));
    m_pSpeed->setParent(this);
    m_pSpeed->setReadOnly();
    // The speed test: results of the last one (kept in the settings)
    const bool currentRevision = m_pConfig->getValue(kSpeedRevisionKey, 0) == kSpeedRevision;
    const auto makeSpeedControl = [this, currentRevision](const char* name, const ConfigKey& key) {
        auto* pControl = new ControlObject(ConfigKey(kStemsGroup, QString::fromLatin1(name)));
        pControl->setParent(this);
        pControl->setReadOnly();
        pControl->forceSet(currentRevision ? m_pConfig->getValue(key, 0.0) : 0.0);
        return pControl;
    };
    m_pSpeedLight = makeSpeedControl("speed_light", kSpeedLightKey);
    m_pSpeedBalanced = makeSpeedControl("speed_balanced", kSpeedBalancedKey);
    m_pSpeedBest = makeSpeedControl("speed_best", kSpeedBestKey);
    m_measuredBalanced.store(m_pSpeedBalanced->get(), std::memory_order_relaxed);
    m_measuredBest.store(m_pSpeedBest->get(), std::memory_order_relaxed);
    m_pBusy = new ControlObject(ConfigKey(kStemsGroup, QStringLiteral("busy")));
    m_pBusy->setParent(this);
    m_pBusy->setReadOnly();
    // The stems kept next to the tracks; a restore that ends lets the
    // separation of that track go on
    m_pStore = std::make_unique<StemStore>([this]() {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_wake.notify_all();
    });
    m_pKeepStems = new ControlObject(ConfigKey(kStemsGroup, QStringLiteral("keep_stems")));
    m_pKeepStems->setParent(this);
    m_pKeepStems->set(m_pConfig->getValue(kKeepStemsKey, true) ? 1 : 0);
    m_pStore->setKeepStems(m_pKeepStems->get() > 0);
    connect(m_pKeepStems, &ControlObject::valueChanged, this, [this](double value) {
        m_pConfig->setValue(kKeepStemsKey, value > 0 ? 1 : 0);
        m_pConfig->save();
        m_pStore->setKeepStems(value > 0);
        kLogger.info() << "Keep the stems next to the tracks:" << (value > 0 ? "on" : "off");
    });
    m_pKeepLimit = new ControlObject(ConfigKey(kStemsGroup, QStringLiteral("keep_limit_gb")));
    m_pKeepLimit->setParent(this);
    m_pKeepLimit->set(std::max(0, m_pConfig->getValue(kKeepLimitKey, kDefaultKeepLimitGB)));
    m_pStore->setLimitBytes(static_cast<qint64>(m_pKeepLimit->get()) << 30);
    connect(m_pKeepLimit, &ControlObject::valueChanged, this, [this](double value) {
        const int gb = std::max(0, static_cast<int>(value));
        m_pConfig->setValue(kKeepLimitKey, gb);
        m_pConfig->save();
        m_pStore->setLimitBytes(static_cast<qint64>(gb) << 30);
        m_pStore->requestScan(true); // brings the folders within the new limit
        kLogger.info() << "Kept stems: limit" << gb << "GB per drive";
    });
    const auto makeReadOnly = [this](const char* name) {
        auto* pControl = new ControlObject(ConfigKey(kStemsGroup, QString::fromLatin1(name)));
        pControl->setParent(this);
        pControl->setReadOnly();
        return pControl;
    };
    m_pOrphanStems = makeReadOnly("orphan_stems");
    m_pOrphanAnalyses = makeReadOnly("orphan_analyses");
    m_pOrphanBytes = makeReadOnly("orphan_bytes");
    m_pOrphanBusy = makeReadOnly("orphan_busy");
    m_pPowerWarning = makeReadOnly("power_warning");
    // Buttons of the Dashboard (ControlProxy: valueChanged is emitted)
    m_pOrphanScan = new ControlObject(ConfigKey(kStemsGroup, QStringLiteral("orphan_scan")));
    m_pOrphanScan->setParent(this);
    connect(m_pOrphanScan, &ControlObject::valueChanged, this, [this](double value) {
        if (value > 0) {
            m_pStore->requestScan(false);
            m_pOrphanScan->set(0);
        }
    });
    m_pOrphanCleanup = new ControlObject(ConfigKey(kStemsGroup, QStringLiteral("orphan_cleanup")));
    m_pOrphanCleanup->setParent(this);
    connect(m_pOrphanCleanup, &ControlObject::valueChanged, this, [this](double value) {
        if (value > 0) {
            kLogger.info() << "Deleting the files left behind (asked from the Dashboard)";
            m_pStore->requestCleanup();
            m_pOrphanCleanup->set(0);
        }
    });
    m_pSpeedTest = new ControlObject(ConfigKey(kStemsGroup, QStringLiteral("speed_test")));
    m_pSpeedTest->setParent(this);
    // From the Dashboard button (a ControlProxy). A set() on this object does not
    // emit valueChanged() (ControlObject::privateValueChanged skips its own
    // changes): the automatic start calls requestSpeedTest() itself
    connect(m_pSpeedTest, &ControlObject::valueChanged, this, [this](double value) {
        if (value > 0) {
            requestSpeedTest();
        }
    });
    // Never measured with this revision: the test starts by itself (see slotUpdateControls)
    m_autoTestChecked = currentRevision;
    for (int i = 1; i <= deckCount; ++i) {
        auto pDeck = std::make_unique<Deck>();
        pDeck->group = QStringLiteral("[Channel%1]").arg(i);
        pDeck->pSeparate = new ControlPushButton(
                ConfigKey(pDeck->group, QStringLiteral("stem_separate")));
        pDeck->pSeparate->setParent(this);
        pDeck->pProgress = new ControlObject(
                ConfigKey(pDeck->group, QStringLiteral("stem_progress")));
        pDeck->pProgress->setParent(this);
        pDeck->pProgress->setReadOnly();
        pDeck->pProgress->forceSet(-1);
        pDeck->pReady = new ControlObject(
                ConfigKey(pDeck->group, QStringLiteral("stems_ready")));
        pDeck->pReady->setParent(this);
        pDeck->pReady->setReadOnly();
        pDeck->pTooLong = new ControlObject(
                ConfigKey(pDeck->group, QStringLiteral("stems_too_long")));
        pDeck->pTooLong->setParent(this);
        pDeck->pTooLong->setReadOnly();
        pDeck->pPlayPosition = ControlObject::getControl(
                ConfigKey(pDeck->group, QStringLiteral("playposition")));
        pDeck->pPlay = ControlObject::getControl(
                ConfigKey(pDeck->group, QStringLiteral("play")));
        Deck* pRaw = pDeck.get();
        connect(pDeck->pSeparate,
                &ControlObject::valueChanged,
                this,
                [this, pRaw](double value) {
                    if (value > 0) {
                        requestSeparation(pRaw);
                        // A request, not a state: whoever only sets 1 (the
                        // chip of the deck, a mapping) can ask again for
                        // the next track
                        pRaw->pSeparate->set(0);
                    }
                });
        m_decks.push_back(std::move(pDeck));
    }
    connect(&m_timer, &QTimer::timeout, this, &StemSeparationService::slotUpdateControls);
    m_timer.start(200);
    s_pInstance = this;
    m_thread = std::thread([this] { workerLoop(); });
}

StemSeparationService::~StemSeparationService() {
    m_quitting.store(true, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_quit = true;
        for (const auto& pJob : m_jobs) {
            pJob->cancelled = true;
        }
    }
    m_wake.notify_all();
    if (m_thread.joinable()) {
        m_thread.join();
    }
    // After the separation thread (it hands complete stems to the store);
    // the store's thread may still call back (restore done): m_mutex and
    // m_wake live until the end of this destructor
    m_pStore.reset();
}

// static
void StemSeparationService::deckLoaded(const QString& group,
        TrackPointer pTrack,
        std::shared_ptr<StemCache> pCache,
        bool realStems) {
    QPointer<StemSeparationService> pService = s_pInstance;
    if (!pService) {
        return;
    }
    // Stems kept next to the track: looked for here, on the deck's reader
    // thread, which is reading the drive anyway (not on the GUI thread)
    QString stemFile;
    if (pTrack && pCache && !realStems && !pCache->isComplete()) {
        stemFile = StemStore::findStemFile(pTrack->getLocation());
    }
    QMetaObject::invokeMethod(
            pService,
            [pService, group, pTrack, pCache, realStems, stemFile]() {
                if (pService) {
                    pService->slotDeckLoaded(group, pTrack, pCache, realStems, stemFile);
                }
            },
            Qt::QueuedConnection);
}

void StemSeparationService::slotDeckLoaded(const QString& group,
        TrackPointer pTrack,
        std::shared_ptr<StemCache> pCache,
        bool realStems,
        const QString& stemFile) {
    for (const auto& pDeck : m_decks) {
        if (pDeck->group != group) {
            continue;
        }
        if (pDeck->pJob) {
            // The deck changed track: stop separating the previous one
            pDeck->pJob->cancelled = true;
            pDeck->pJob.reset();
        }
        if (pDeck->pIdleJob) {
            pDeck->pIdleJob->cancelled = true;
            pDeck->pIdleJob.reset();
        }
        {
            // The worker lets the decoded track of a cancelled job go, even with nothing
            // new to separate
            std::lock_guard<std::mutex> lock(m_mutex);
        }
        m_wake.notify_all();
        pDeck->realStems = realStems;
        pDeck->starvedSeconds = 0;
        // No cache for it: a request answers with a message
        pDeck->tooLong = false;
        if (pTrack && !realStems && !pCache) {
            const int rate = pTrack->getSampleRate().value();
            pDeck->tooLong = StemCache::isTooLong(
                    static_cast<long>(pTrack->getDuration() * rate), rate);
        }
        ++pDeck->tooLongSerial;
        pDeck->pTooLong->forceSet(0);
        // Before any separation is queued: the kept stems are copied in
        // first (the cache waits as "restoring"), or a complete cache is kept
        m_pStore->trackLoaded(group, pTrack, realStems ? nullptr : pCache, stemFile);
        if (pCache && pTrack) {
            auto pJob = std::make_shared<Job>();
            pJob->group = group;
            pJob->pTrack = pTrack;
            pJob->pCache = pCache;
            pJob->pPlayPosition = pDeck->pPlayPosition;
            pJob->pPlay = pDeck->pPlay;
            pDeck->pJob = pJob;
            // Load the network now, while the track is being looked at, so
            // the first SMART CFX does not wait for it (~4.5 s)
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_preloadNet = true;
                m_wake.notify_all();
            }
            // Live stems: separate every track without stems as soon as it
            // is loaded, without waiting for SMART CFX. The same while the
            // stem mode is on ([Skin],stem_mode, e.g. SMART CFX locked): the
            // knobs of the deck are stem volumes already, its track must
            // not wait for another press.
            if (!realStems &&
                    ((m_pLiveStems->get() > 0 && isAutoLength(*pCache)) || stemMode())) {
                requestSeparation(pDeck.get());
            }
        } else if (pDeck->tooLong && (m_pLiveStems->get() > 0 || stemMode())) {
            showTooLong(pDeck.get()); // why there are no stems, where they were expected
        }
        slotUpdateControls();
        return;
    }
}

// static
bool StemSeparationService::isAutoLength(const StemCache& cache) {
    return StemCache::isAutoLength(cache.frames(), cache.sampleRate());
}

bool StemSeparationService::stemMode() {
    if (!m_pStemMode) {
        m_pStemMode = std::make_unique<ControlProxy>(
                ConfigKey(QStringLiteral("[Skin]"), QStringLiteral("stem_mode")));
    }
    return m_pStemMode->toBool();
}

void StemSeparationService::showTooLong(Deck* pDeck) {
    kLogger.info() << pDeck->group << "Stems: track too long";
    pDeck->pTooLong->forceSet(1);
    const int serial = ++pDeck->tooLongSerial;
    QTimer::singleShot(kTooLongShownMs, this, [pDeck, serial]() {
        if (pDeck->tooLongSerial == serial) {
            pDeck->pTooLong->forceSet(0);
        }
    });
}

void StemSeparationService::requestSeparation(Deck* pDeck) {
    if (pDeck->tooLong) {
        showTooLong(pDeck);
        return;
    }
    const auto& pJob = pDeck->pJob;
    if (!pJob || pJob->finished ||
            pJob->pCache->readyChunkCount() == pJob->pCache->chunkCount()) {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if (std::find(m_jobs.begin(), m_jobs.end(), pJob) == m_jobs.end()) {
        kLogger.info() << pDeck->group << "Separating the stems of"
                       << pJob->pTrack->getLocation();
        pJob->requested = true;
        pJob->level = liveLevel();
        m_jobs.push_back(pJob);
        m_wake.notify_all();
    }
}

StemCache::Level StemSeparationService::liveLevel() const {
    const int quality = static_cast<int>(m_pQuality->get());
    if (quality == 1 || m_netFailed.load(std::memory_order_relaxed)) {
        return StemCache::kLight;
    }
    if (quality == 0) {
        // Automatic: what the speed test measured on this phone
        const double balanced = m_measuredBalanced.load(std::memory_order_relaxed);
        if (balanced > 0 && balanced < kAutoMinBalancedSpeed) {
            return StemCache::kLight;
        }
    }
    return StemCache::kBalanced;
}

StemCache::Level StemSeparationService::liveLevelForWorker() const {
    // ControlObject::get() is thread safe
    return liveLevel();
}

StemCache::Level StemSeparationService::bestLevel() const {
    const double best = m_measuredBest.load(std::memory_order_relaxed);
    const bool bestTooSlow = best > 0 && best < kBestMinSpeed;
    if (!m_bestNetFailed.load(std::memory_order_relaxed) && !bestTooSlow) {
        return StemCache::kBest;
    }
    // No best quality (failed or too slow): the passes with the decks stopped still
    // go up to balanced, whatever the live quality is
    return m_netFailed.load(std::memory_order_relaxed) ? StemCache::kLight
                                                        : StemCache::kBalanced;
}

void StemSeparationService::restartLiveJobs() {
    const StemCache::Level level = liveLevel();
    for (const auto& pDeck : m_decks) {
        const auto pOld = pDeck->pJob;
        if (!pOld || !pOld->requested || pOld->finished || pOld->level == level) {
            continue;
        }
        // Same track and cache, separated from now on at the new quality
        // (what is already separated is kept, see prepareJob())
        pOld->cancelled = true;
        auto pJob = std::make_shared<Job>();
        pJob->group = pOld->group;
        pJob->pTrack = pOld->pTrack;
        pJob->pCache = pOld->pCache;
        pJob->pPlayPosition = pOld->pPlayPosition;
        pJob->pPlay = pOld->pPlay;
        pDeck->pJob = pJob;
        kLogger.info() << pDeck->group << "Separation goes on at level" << level;
        requestSeparation(pDeck.get());
    }
}

void StemSeparationService::startIdleJobs() {
    const StemCache::Level level = bestLevel();
    for (const auto& pDeck : m_decks) {
        if (pDeck->realStems || !pDeck->pJob || pDeck->pIdleJob) {
            continue;
        }
        const auto& pCache = pDeck->pJob->pCache;
        if (!isAutoLength(*pCache)) {
            continue; // hours at the best quality: not by itself
        }
        // Only tracks whose stems were asked for: now, or before (some are
        // already there, kept next to the track)
        if (!pDeck->pJob->requested && pCache->readyChunkCount() == 0) {
            continue;
        }
        if (pCache->restoring() || pCache->minLevel(0, pCache->frames()) >= level) {
            continue;
        }
        // The same track on another deck: its pass fills the cache of both
        if (std::any_of(m_decks.begin(), m_decks.end(), [&pCache](const auto& pOther) {
                return pOther->pIdleJob && !pOther->pIdleJob->finished.load() &&
                        pOther->pIdleJob->pCache == pCache;
            })) {
            continue;
        }
        auto pJob = std::make_shared<Job>();
        pJob->group = pDeck->group;
        pJob->pTrack = pDeck->pJob->pTrack;
        pJob->pCache = pCache;
        pJob->pPlayPosition = pDeck->pPlayPosition;
        pJob->pPlay = pDeck->pPlay;
        pJob->level = level;
        pJob->idle = true;
        pDeck->pIdleJob = pJob;
        kLogger.info() << pDeck->group << "No deck playing: separating at level" << level
                       << pJob->pTrack->getLocation();
        std::lock_guard<std::mutex> lock(m_mutex);
        m_jobs.push_back(pJob);
        m_wake.notify_all();
    }
}

void StemSeparationService::slotUpdateControls() {
    bool anyPlaying = false;
    for (const auto& pDeck : m_decks) {
        anyPlaying = anyPlaying || (pDeck->pPlay && pDeck->pPlay->get() > 0);
    }
    // Performance mode ([Skin],performance_mode): the passes at the best
    // quality wait as if a deck were playing, so the CPU is left to audio
    // and rendering (jobs requested explicitly keep running)
    if (!m_pPerformanceMode) {
        m_pPerformanceMode = std::make_unique<ControlProxy>(
                ConfigKey(QStringLiteral("[Skin]"), QStringLiteral("performance_mode")));
    }
    anyPlaying = anyPlaying || m_pPerformanceMode->toBool();
    m_pStore->setPlaying(anyPlaying);
    // Hot phone or low battery: only a notice in the interface, nothing is
    // held back
    if (--m_powerTicks <= 0) {
        m_powerTicks = kPowerCheckTicks;
        const int warning = mixxx::androidpower::powerWarning();
        if (m_pPowerWarning->get() != warning) {
            m_pPowerWarning->forceSet(warning);
            kLogger.info() << "Power notice:"
                           << (warning == 0 ? "none"
                                            : (warning == 1 ? "the phone is hot" : "battery low"));
        }
    }
    {
        const StemStore::Orphans orphans = m_pStore->orphans();
        const auto update = [](ControlObject* pControl, double value) {
            if (pControl->get() != value) {
                pControl->forceSet(value);
            }
        };
        update(m_pOrphanStems, orphans.stems);
        update(m_pOrphanAnalyses, orphans.analyses);
        update(m_pOrphanBytes, static_cast<double>(orphans.bytes));
        update(m_pOrphanBusy, orphans.busy);
    }
    if (anyPlaying != m_anyPlaying.load(std::memory_order_relaxed)) {
        m_anyPlaying.store(anyPlaying, std::memory_order_relaxed);
        if (!anyPlaying) {
            // Idle jobs waiting for the decks to stop
            std::lock_guard<std::mutex> lock(m_mutex);
            m_wake.notify_all();
        }
    }
    // What the separation does now (the status strip of the interface)
    {
        double busy = 0;
        if (m_speedTestRunning.load(std::memory_order_relaxed)) {
            busy = 2;
        } else {
            std::lock_guard<std::mutex> lock(m_mutex);
            for (const auto& pJob : m_jobs) {
                if (pJob->cancelled.load() || pJob->finished.load()) {
                    continue;
                }
                if (!pJob->idle) {
                    busy = 1;
                    break;
                }
                if (!anyPlaying) {
                    busy = 3;
                }
            }
        }
        if (m_pBusy->get() != busy) {
            m_pBusy->forceSet(busy);
        }
    }
    // The speed test of this phone: once per revision, a while after the start,
    // with no deck playing
    if (!m_autoTestChecked) {
        m_secondsSinceStart += 0.2;
        if (m_secondsSinceStart >= kSpeedTestDelaySeconds && !anyPlaying) {
            m_autoTestChecked = true;
            // runSpeedTest() leaves a marker while it runs and removes it when it
            // stops. Left behind = the app ended during the test. After a crash it is not
            // started by itself again; after a normal end (swiped away, stopped by
            // Android) it is, a few times
            int unfinished = 0;
            if (QFile marker(speedTestMarkerPath()); marker.open(QIODevice::ReadOnly)) {
                unfinished = std::max(1, marker.readAll().trimmed().toInt());
            }
            if (unfinished >= kMaxUnfinishedSpeedTests ||
                    (unfinished > 0 && mixxx::previousRunCrashed())) {
                // A crash is not forgotten at the next start
                writeSpeedTestMarker(kMaxUnfinishedSpeedTests);
                kLogger.warning() << "The last automatic speed test did not finish: "
                                     "not started again (the Dashboard button does it)";
            } else {
                m_pSpeedTest->set(1);
                requestSpeedTest();
            }
        }
    }
    m_idleSeconds = anyPlaying ? 0.0 : m_idleSeconds + 0.2;
    constexpr double kIdleSecondsBeforeBest = 10.0;
    if (m_idleSeconds >= kIdleSecondsBeforeBest && m_pBestWhenIdle->get() > 0) {
        startIdleJobs();
    }

    for (const auto& pDeck : m_decks) {
        if (pDeck->realStems) {
            pDeck->pProgress->forceSet(-1);
            pDeck->pReady->forceSet(1);
            continue;
        }
        if (!pDeck->pJob) {
            pDeck->pProgress->forceSet(-1);
            pDeck->pReady->forceSet(0);
            continue;
        }
        const auto& pCache = pDeck->pJob->pCache;
        pDeck->pProgress->forceSet(
                double(pCache->readyChunkCount()) / std::max(1L, pCache->chunkCount()));
        const double position = pDeck->pPlayPosition ? pDeck->pPlayPosition->get() : 0.0;
        const long frame = static_cast<long>(std::max(0.0, position) * pCache->frames());
        const bool ready = pCache->isFrameReady(frame);
        pDeck->pReady->forceSet(ready ? 1.0 : 0.0);
        // Stems requested, the first ones already there (the start-up of the
        // separation does not count), and the deck plays where they are not
        if (!ready && pDeck->pJob->requested && !pDeck->pJob->finished &&
                !pDeck->pJob->waiting &&
                pCache->readyChunkCount() > 0 && pDeck->pPlay &&
                pDeck->pPlay->get() > 0) {
            pDeck->starvedSeconds += 0.2;
        }
    }
    checkPerformance();
}

void StemSeparationService::checkPerformance() {
    const double speed = m_speed.load(std::memory_order_relaxed);
    m_pSpeed->forceSet(speed);
    if (m_slowReported) {
        return;
    }
    if (m_slowSegments.load(std::memory_order_relaxed) >= kSlowSegmentsToReport) {
        reportSlow("separation slower than playback");
        return;
    }
    for (const auto& pDeck : m_decks) {
        if (pDeck->starvedSeconds >= kStarvedSecondsToReport) {
            reportSlow("the play position caught up with the separation");
            return;
        }
    }
    // Audio dropouts that only happen while separating
    const quint32 overBudget = AudioCallbackStats::overBudgetTotal();
    if (!m_busy.load(std::memory_order_relaxed)) {
        m_overBudgetMark = overBudget;
        m_overBudgetTicks = 0;
        return;
    }
    if (++m_overBudgetTicks > kOverBudgetWindowTicks) {
        m_overBudgetMark = overBudget;
        m_overBudgetTicks = 0;
    } else if (overBudget - m_overBudgetMark >= kOverBudgetToReport) {
        reportSlow("audio callbacks over budget while separating");
    }
}

void StemSeparationService::reportSlow(const char* reason) {
    m_slowReported = true;
    kLogger.warning() << "This phone is too slow for the stem quality"
                      << m_pQuality->get() << ":" << reason << "- speed"
                      << m_speed.load(std::memory_order_relaxed) << "x real time";
    // Already at the lightest quality: nothing to propose
    if (static_cast<int>(m_pQuality->get()) != 1) {
        m_pSlowDetected->forceSet(1);
    }
}

// ------------------------------------------------------------ worker thread

/// htdemucs configuration with the best OpenCL kernel tuning already done
static HtdemucsNet::Config htdemucsConfig() {
    const QString dir = stemsDataDir();
    HtdemucsNet::Config config;
    config.modelPath = QString(dir + QStringLiteral("/htdemucs3.mnn")).toStdString();
    config.cacheDir = dir.toStdString();
    config.backend = HtdemucsNet::Backend::OpenCl;
    config.lowPrecision = true;
    // Use the best kernel tuning already done; tuning now would take minutes
    // (see tuneKernels(), which does it once while no deck plays)
    config.tuning = HtdemucsNet::Config::Tuning::Wide;
    if (!QFile::exists(QString::fromStdString(HtdemucsNet::cacheFile(config)))) {
        config.tuning = HtdemucsNet::Config::Tuning::Fast;
        if (!QFile::exists(QString::fromStdString(HtdemucsNet::cacheFile(config)))) {
            config.tuning = HtdemucsNet::Config::Tuning::None;
        }
    }
    return config;
}

bool StemSeparationService::ensureNet(StemCache::Level level) {
    if (level == StemCache::kBest) {
        if (m_pBestNet) {
            return true;
        }
        if (m_bestNetFailed.load(std::memory_order_relaxed)) {
            return false;
        }
        const QString dir = stemsDataDir();
        QDir().mkpath(dir);
        const QString model = dir + QStringLiteral("/scnet_small.mnn");
#ifdef __ANDROID__
        const QString asset = QStringLiteral("assets:/stems/scnet_small.mnn");
        if (QFileInfo(model).size() != QFileInfo(asset).size()) {
            QFile::remove(model);
            if (!QFile::copy(asset, model)) {
                kLogger.warning() << "Cannot copy the best model to" << model;
                m_bestNetFailed = true;
                return false;
            }
        }
#endif
        auto pNet = std::make_unique<ScnetNet>();
        // 2 threads: it only runs while no deck plays, but a segment takes
        // seconds and cannot be interrupted when a deck starts
        if (!pNet->init(model.toStdString(), 2)) {
            kLogger.warning() << "Cannot load the best stem model:"
                              << QString::fromStdString(pNet->error());
            m_bestNetFailed = true;
            return false;
        }
        m_pBestNet = std::move(pNet);
        return true;
    }
    if (level == StemCache::kLight) {
        if (m_pLightNet) {
            return true;
        }
        if (m_lightNetFailed.load(std::memory_order_relaxed)) {
            return false;
        }
        const QString dir = stemsDataDir();
        QDir().mkpath(dir);
        const QString model = dir + QStringLiteral("/spleeter4.mnn");
#ifdef __ANDROID__
        const QString asset = QStringLiteral("assets:/stems/spleeter4.mnn");
        if (QFileInfo(model).size() != QFileInfo(asset).size()) {
            QFile::remove(model);
            if (!QFile::copy(asset, model)) {
                kLogger.warning() << "Cannot copy the light model to" << model;
                m_lightNetFailed = true;
                return false;
            }
        }
#endif
        const auto start = std::chrono::steady_clock::now();
        auto pNet = std::make_unique<SpleeterNet>();
        // 4 threads: ~12x real time on a Snapdragon 8 Gen 1, still above
        // real time on phones a few times slower (the thread runs below
        // the audio, see workerLoop())
        if (!pNet->init(model.toStdString(), 3)) {
            kLogger.warning() << "Cannot load the light stem model:"
                              << QString::fromStdString(pNet->error());
            m_lightNetFailed = true;
            return false;
        }
        kLogger.info() << "Light stem model loaded in"
                       << std::chrono::duration<double>(
                                  std::chrono::steady_clock::now() - start)
                                  .count()
                       << "s";
        m_pLightNet = std::move(pNet);
        return true;
    }
    if (m_pNet) {
        return true;
    }
    if (m_netFailed.load(std::memory_order_relaxed)) {
        return false;
    }
    const QString dir = stemsDataDir();
    QDir().mkpath(dir);
    const QString model = dir + QStringLiteral("/htdemucs3.mnn");
#ifdef __ANDROID__
    // The model is an asset of the APK: MNN needs a real file
    const QString asset = QStringLiteral("assets:/stems/htdemucs3.mnn");
    if (QFileInfo(model).size() != QFileInfo(asset).size()) {
        QFile::remove(model);
        if (!QFile::copy(asset, model)) {
            kLogger.warning() << "Cannot copy the model to" << model;
            m_netFailed.store(true);
            return false;
        }
    }
#endif
    HtdemucsNet::Config config = htdemucsConfig();
    const auto start = std::chrono::steady_clock::now();
    auto pNet = std::make_unique<HtdemucsNet>();
    if (!pNet->init(config)) {
        kLogger.warning() << "OpenCL:" << QString::fromStdString(pNet->error())
                          << "- using the CPU";
        config.backend = HtdemucsNet::Backend::Cpu;
        pNet = std::make_unique<HtdemucsNet>();
        if (!pNet->init(config)) {
            kLogger.warning() << "Cannot load the stem model:"
                              << QString::fromStdString(pNet->error());
            m_netFailed.store(true);
            return false;
        }
    }
    kLogger.info() << "Stem model loaded in"
                   << std::chrono::duration<double>(
                              std::chrono::steady_clock::now() - start)
                              .count()
                   << "s, cache" << QString::fromStdString(HtdemucsNet::cacheFile(config));
    m_pNet = std::move(pNet);
    return true;
}

std::unique_ptr<Separator> StemSeparationService::makeSeparator(StemCache::Level level) {
    if (level == StemCache::kLight) {
        return std::make_unique<SpleeterSeparator>(m_pLightNet.get());
    }
    if (level == StemCache::kBest) {
        return std::make_unique<TrackSeparator>(
                static_cast<SegmentNet*>(m_pBestNet.get()), kOverlap);
    }
    auto pSeparator = std::make_unique<TrackSeparator>(m_pNet.get(), kOverlap);
    // CPU part of a segment in the background while the GPU runs the next one; a file
    // "no_pipeline" in the stems folder switches it off (comparisons, tests)
    pSeparator->setPipelined(!QFile::exists(stemsDataDir() + QStringLiteral("/no_pipeline")));
    return pSeparator;
}

namespace {

/// Pseudo music for the speed test: tones and noise. The speed of the networks
/// does not depend on what is played, but the audio must not be constant (the
/// normalization of a track divides by its standard deviation)
std::vector<float> syntheticAudio(long frames) {
    std::vector<float> audio(static_cast<size_t>(frames) * 2);
    uint32_t state = 12345u;
    for (long i = 0; i < frames; ++i) {
        const double t = static_cast<double>(i) / kSampleRate;
        state = state * 1664525u + 1013904223u;
        const float noise = (static_cast<int>(state >> 16) - 32768) / 32768.0f;
        const float tone = 0.25f * static_cast<float>(std::sin(6.2831853 * 110.0 * t)) +
                0.15f * static_cast<float>(std::sin(6.2831853 * 440.0 * t)) +
                0.08f * static_cast<float>(std::sin(6.2831853 * 3520.0 * t * (1.0 + 0.1 * std::sin(t))));
        audio[2 * i] = tone + 0.05f * noise;
        audio[2 * i + 1] = 0.9f * tone - 0.05f * noise;
    }
    return audio;
}

} // namespace

double StemSeparationService::measureSpeed(
        const std::function<std::unique_ptr<Separator>()>& make, bool warmUp) {
    // 12 s: a whole segment of every model (7.8 s, 11 s, 11.9 s)
    constexpr long kFrames = 12L * kSampleRate;
    const std::vector<float> audio = syntheticAudio(kFrames);
    double speed = 0;
    // The first pass only warms up (GPU kernels, memory); the last is timed
    for (int pass = warmUp ? 0 : 1; pass < 2; ++pass) {
        if (m_quitting.load(std::memory_order_relaxed) ||
                m_anyPlaying.load(std::memory_order_relaxed) || liveJobPending()) {
            return -1;
        }
        const std::unique_ptr<Separator> pSeparator = make();
        if (!pSeparator) {
            return 0;
        }
        pSeparator->setTrack(audio);
        const auto start = std::chrono::steady_clock::now();
        if (!pSeparator->processSegment(0, [](long, long, const float*) {})) {
            return 0;
        }
        pSeparator->flush(); // one segment alone: count its CPU stage too
        const double seconds = std::chrono::duration<double>(
                std::chrono::steady_clock::now() - start)
                                       .count();
        speed = seconds > 0 ? pSeparator->segmentSeconds() / seconds : 0;
    }
    return speed;
}

bool StemSeparationService::tuneKernels() {
    // Kernel tuning of the GPU, once per phone: the first run of the network
    // with it takes ~25 s (FAST) and leaves a cache that the next starts use:
    // 3.3 -> 2.2 s per segment on the POCO F4 GT
    if (!m_pNet || m_pNet->backend() != HtdemucsNet::Backend::OpenCl) {
        return false;
    }
    HtdemucsNet::Config config = htdemucsConfig();
    if (config.tuning != HtdemucsNet::Config::Tuning::None) {
        return false; // already tuned
    }
    config.tuning = HtdemucsNet::Config::Tuning::Fast;
    const auto start = std::chrono::steady_clock::now();
    HtdemucsNet net;
    if (!net.init(config) || net.backend() != HtdemucsNet::Backend::OpenCl) {
        return false;
    }
    const std::vector<float> audio = syntheticAudio(kSegmentFrames);
    TrackSeparator separator(&net, kOverlap);
    separator.setTrack(audio);
    // The cache file is written after the first run
    if (!separator.processSegment(0, [](long, long, const float*) {})) {
        return false;
    }
    const bool saved = QFile::exists(QString::fromStdString(HtdemucsNet::cacheFile(config)));
    kLogger.info() << "GPU kernels tuned in"
                   << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count()
                   << "s, cache saved:" << saved;
    return saved;
}

void StemSeparationService::requestSpeedTest() {
    kLogger.info() << "Speed test requested";
    m_speedTestRequested.store(true, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(m_mutex);
    m_wake.notify_all();
}

bool StemSeparationService::liveJobPending() {
    // A track is being separated for a deck that may play: it goes first
    std::lock_guard<std::mutex> lock(m_mutex);
    return std::any_of(m_jobs.begin(), m_jobs.end(), [](const auto& pJob) {
        return !pJob->idle && !pJob->cancelled.load();
    });
}

bool StemSeparationService::speedTestDue() const {
    return m_speedTestRequested.load(std::memory_order_relaxed) &&
            !m_anyPlaying.load(std::memory_order_relaxed);
}

void StemSeparationService::runSpeedTest() {
    m_speedTestRequested.store(false, std::memory_order_relaxed);
    const auto start = std::chrono::steady_clock::now();
    // Left behind when the app ends during the test, with how many times that
    // happened (see slotUpdateControls())
    QDir().mkpath(stemsDataDir());
    {
        int unfinished = 0;
        if (QFile marker(speedTestMarkerPath()); marker.open(QIODevice::ReadOnly)) {
            unfinished = std::max(1, marker.readAll().trimmed().toInt());
        }
        writeSpeedTestMarker(unfinished + 1);
    }
    m_speedTestRunning.store(true, std::memory_order_relaxed);
    struct MarkerRemover {
        std::atomic<bool>* pRunning;
        ~MarkerRemover() {
            pRunning->store(false, std::memory_order_relaxed);
            QFile::remove(speedTestMarkerPath());
        }
    } markerRemover{&m_speedTestRunning};
    kLogger.info() << "Speed test started";
    // True: the test stops here. A deck that started playing: it goes on when
    // the decks stop again; the app quitting: it ends
    const auto stop = [this](double measured) {
        if (m_quitting.load(std::memory_order_relaxed)) {
            return true;
        }
        if (measured < 0 || m_anyPlaying.load(std::memory_order_relaxed) || liveJobPending()) {
            kLogger.info() << "Speed test interrupted: a deck plays or a track is loading";
            m_speedTestRequested.store(true, std::memory_order_relaxed);
            return true;
        }
        return false;
    };
    double light = 0;
    double balanced = 0;
    double best = 0;
    if (ensureNet(StemCache::kLight)) {
        light = measureSpeed([this]() { return makeSeparator(StemCache::kLight); }, true);
    }
    if (stop(light)) {
        return;
    }
    if (ensureNet(StemCache::kBalanced)) {
        balanced = measureSpeed([this]() { return makeSeparator(StemCache::kBalanced); }, true);
    }
    if (stop(balanced)) {
        return;
    }
    const bool tuned = tuneKernels();
    if (stop(0)) {
        return;
    }
    if (!liveJobPending() && ensureNet(StemCache::kBest)) {
        // CPU network: one segment takes ~17 s, no warm-up pass
        best = measureSpeed([this]() { return makeSeparator(StemCache::kBest); }, false);
    }
    if (stop(best)) {
        return;
    }
    kLogger.info() << "Speed test: light" << light << "x, balanced" << balanced << "x, best"
                   << best << "x real time, in"
                   << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count()
                   << "s" << (tuned ? "(GPU kernels tuned: faster from the next start)" : "");
    QMetaObject::invokeMethod(
            this,
            [this, light, balanced, best, tuned]() { publishSpeeds(light, balanced, best, tuned); },
            Qt::QueuedConnection);
}

void StemSeparationService::publishSpeeds(double light, double balanced, double best, bool retest) {
    m_pConfig->setValue(kSpeedLightKey, light);
    m_pConfig->setValue(kSpeedBalancedKey, balanced);
    m_pConfig->setValue(kSpeedBestKey, best);
    // With the GPU kernels tuned now the next start is faster than what was
    // measured: it measures again
    m_pConfig->setValue(kSpeedRevisionKey, retest ? 0 : kSpeedRevision);
    m_pSpeedLight->forceSet(light);
    m_pSpeedBalanced->forceSet(balanced);
    m_pSpeedBest->forceSet(best);
    m_measuredBalanced.store(balanced, std::memory_order_relaxed);
    m_measuredBest.store(best, std::memory_order_relaxed);
    m_pSpeedTest->set(0);
    kLogger.info() << "Automatic quality: live" << static_cast<int>(liveLevel()) << ", best"
                   << static_cast<int>(bestLevel());
    // The automatic level may have changed
    restartLiveJobs();
}

bool StemSeparationService::prepareJob(Job* pJob) {
    pJob->prepared = true;
    const auto start = std::chrono::steady_clock::now();
    if (!pJob->idle && pJob->pCache->minLevel(0, pJob->pCache->frames()) >= pJob->level) {
        // Everything is there at this quality or a better one (the stems
        // kept next to the track were copied in while this job waited)
        kLogger.info() << pJob->group << "Stems already there, nothing to separate";
        return false;
    }
    AudioSource::OpenParams params;
    params.setChannelCount(audio::ChannelCount::stereo());
    auto pSource = SoundSourceProxy(pJob->pTrack).openAudioSource(params);
    if (!pSource || pSource->getSignalInfo().getChannelCount() != audio::ChannelCount::stereo()) {
        kLogger.warning() << pJob->group << "Cannot decode" << pJob->pTrack->getLocation();
        return false;
    }
    const int rate = pSource->getSignalInfo().getSampleRate().value();
    if (rate != pJob->pCache->sampleRate()) {
        kLogger.warning() << pJob->group << "Another sample rate than the stems:" << rate;
        return false;
    }
    // The room for the stems of a long track is taken only now
    if (!pJob->pCache->reserve()) {
        return false;
    }
    const IndexRange range = pSource->frameIndexRange();
    const long frames = pJob->pCache->frames();
    // At the rate of the networks the whole track is kept for the separator; at another rate
    // it is resampled as it is read (see ResamplingSeparator)
    constexpr SINT kBlock = 65536;
    std::vector<float> audio;
    std::vector<float> block;
    std::unique_ptr<ResamplingSeparator> pResampling;
    if (rate == kSampleRate) {
        audio.assign(size_t(frames) * 2, 0.0f);
    } else {
        pResampling = std::make_unique<ResamplingSeparator>(makeSeparator(pJob->level), rate);
        pResampling->begin(frames);
        block.assign(kBlock * 2, 0.0f);
    }
    // A read that fails (a drive that drops out) leaves silence: at the end
    // of the track that is right (a file shorter than it says), in the
    // middle the stems of that part would be silent, and kept as ready
    bool gap = false;
    for (SINT pos = range.start(); pos < range.end() && !pJob->cancelled;) {
        const SINT n = std::min(kBlock, range.end() - pos);
        const long offset = pos - range.start();
        if (offset + n > frames) {
            break;
        }
        if (pResampling) {
            std::fill(block.begin(), block.end(), 0.0f);
        }
        float* pOut = pResampling ? block.data() : audio.data() + offset * 2;
        const auto read = pSource->readSampleFrames(WritableSampleFrames(
                IndexRange::forward(pos, n), SampleBuffer::WritableSlice(pOut, n * 2)));
        const IndexRange readRange = read.frameIndexRange();
        if (!readRange.empty()) {
            if (gap) {
                kLogger.warning() << pJob->group << "Read error in the middle of"
                                  << pJob->pTrack->getLocation() << ": not separated";
                return false;
            }
            float* pRead = pOut + (readRange.start() - pos) * 2;
            if (read.readableData() != pRead) {
                std::memmove(pRead, read.readableData(), size_t(readRange.length()) * 2 * sizeof(float));
            }
        }
        if (readRange.length() < n) {
            gap = true;
            // What the decoder may have left in the part it did not give
            const long got = readRange.empty() ? 0 : readRange.end() - pos;
            std::fill(pOut + got * 2, pOut + n * 2, 0.0f);
        }
        if (pResampling) {
            pResampling->append(block.data(), n);
        }
        pos += n;
    }
    if (pJob->cancelled) {
        return false;
    }
    if (pResampling) {
        pResampling->finish();
        pJob->pSeparator = std::move(pResampling);
    } else {
        pJob->pSeparator = makeSeparator(pJob->level);
        pJob->pSeparator->setTrack(std::move(audio));
    }
    // The frames written per chunk are counted from zero: what a job before
    // this one wrote into a chunk it did not complete does not count (the
    // chunk would turn ready with frames still missing). For an idle job
    // everything is separated again; the chunks keep their current stems
    // until the new ones are complete.
    pJob->pCache->beginPass();
    if (!pJob->idle && pJob->pSeparator->canSkipSegments()) {
        // The parts already separated (at this quality or a better one, e.g.
        // before switching to the light quality) are kept
        int skipped = 0;
        for (int segment = 0; segment < pJob->pSeparator->segmentCount(); ++segment) {
            long first = 0;
            long end = 0;
            pJob->pSeparator->segmentRange(segment, &first, &end);
            if (pJob->pCache->minLevel(first, end) >= pJob->level) {
                pJob->pSeparator->skipSegment(segment);
                ++skipped;
            }
        }
        if (skipped > 0) {
            kLogger.info() << pJob->group << skipped << "segments already separated";
        }
        if (skipped == pJob->pSeparator->segmentCount()) {
            return false;
        }
    }
    kLogger.info() << pJob->group << "Decoded" << frames << "frames in"
                   << std::chrono::duration<double>(
                              std::chrono::steady_clock::now() - start)
                              .count()
                   << "s," << pJob->pSeparator->segmentCount() << "segments";
    return true;
}

bool StemSeparationService::isPlaying(const Job& job) {
    return job.pPlay && job.pPlay->get() > 0;
}

bool StemSeparationService::waitsForOther(const Job& job) const {
    // Caller holds m_mutex
    if (job.prepared || job.idle) {
        return false;
    }
    return std::any_of(m_jobs.begin(), m_jobs.end(), [&job](const auto& pOther) {
        if (pOther.get() == &job || pOther->idle || pOther->cancelled.load()) {
            return false;
        }
        if (pOther->pCache == job.pCache) {
            // The same track on two decks: one separation fills the cache of both
            return pOther->pSeparator != nullptr;
        }
        if (isAutoLength(*pOther->pCache) || isAutoLength(*job.pCache)) {
            return false;
        }
        // Two long tracks: the deck that plays goes first
        return pOther->pSeparator ? !isPlaying(job) || isPlaying(*pOther)
                                  : !pOther->prepared && isPlaying(*pOther) && !isPlaying(job);
    });
}

std::shared_ptr<StemSeparationService::Job> StemSeparationService::longJobToRelease(
        const Job& job) const {
    // Caller holds m_mutex
    if (job.idle || isAutoLength(*job.pCache)) {
        return nullptr;
    }
    const auto it = std::find_if(m_jobs.begin(), m_jobs.end(), [&job](const auto& pOther) {
        return pOther.get() != &job && !pOther->idle && pOther->pSeparator &&
                pOther->pCache != job.pCache && !isAutoLength(*pOther->pCache);
    });
    return it == m_jobs.end() ? nullptr : *it;
}

std::shared_ptr<StemSeparationService::Job> StemSeparationService::pickJob(int* pSegment) {
    // Caller holds m_mutex. In a deck: the first segment not done from the
    // play position, then from the beginning.
    m_jobs.erase(std::remove_if(m_jobs.begin(),
                         m_jobs.end(),
                         [](const auto& pJob) { return pJob->cancelled.load(); }),
            m_jobs.end());
    // First segment of a job not done from a play position (-1: none), and
    // how many segments are done in a row from there (its lead)
    const auto nextSegment = [](const Job& job, const ControlObject* pPlayPosition, int* pLead) {
        const Separator& sep = *job.pSeparator;
        const double position = pPlayPosition ? pPlayPosition->get() : 0.0;
        const int from = sep.segmentAt(static_cast<long>(std::max(0.0, position) * sep.frames()));
        for (int n = 0; n < sep.segmentCount(); ++n) {
            const int segment = (from + n) % sep.segmentCount();
            if (!sep.isSegmentDone(segment)) {
                // Past the end of the track nothing is missing ahead
                *pLead = from + n < sep.segmentCount() ? n : sep.segmentCount();
                return segment;
            }
        }
        return -1;
    };
    // The tracks of the decks first. Among them the one with the fewest
    // stems ready ahead of its play position: a track just loaded (nothing
    // ready) does not wait behind a deck that already has stems to play,
    // and two decks that both lack them take turns (round robin on a tie).
    {
        std::shared_ptr<Job> pBest;
        int bestSegment = -1;
        int bestLead = 0;
        size_t bestIndex = 0;
        for (size_t k = 0; k < m_jobs.size(); ++k) {
            const size_t index = (m_nextJob + k) % m_jobs.size();
            const auto& pJob = m_jobs[index];
            if (pJob->idle || pJob->pCache->restoring()) {
                // Restoring: its kept stems are being copied in, then only
                // what is missing
                continue;
            }
            if (!pJob->prepared) {
                if (waitsForOther(*pJob)) {
                    if (!pJob->waiting.exchange(true)) {
                        kLogger.info() << pJob->group << "Waits for the separation of another deck"
                                       << pJob->pTrack->getLocation();
                    }
                    continue;
                }
                pJob->waiting = false;
                if (auto pRelease = longJobToRelease(*pJob)) {
                    // The long track of a stopped deck makes room for the one that plays
                    *pSegment = kReleaseAudio;
                    return pRelease;
                }
                // Decoding the track comes before anything else
                m_nextJob = index + 1;
                *pSegment = -1;
                return pJob;
            }
            if (!pJob->pSeparator) {
                continue;
            }
            int lead = 0;
            int segment = nextSegment(*pJob, pJob->pPlayPosition, &lead);
            // The deck that waits with the same track needs its part too
            for (const auto& pOther : m_jobs) {
                if (pOther == pJob || pOther->idle || pOther->pCache != pJob->pCache) {
                    continue;
                }
                int otherLead = 0;
                const int otherSegment = nextSegment(*pJob, pOther->pPlayPosition, &otherLead);
                if (otherSegment >= 0 && otherLead < lead) {
                    segment = otherSegment;
                    lead = otherLead;
                }
            }
            if (segment >= 0 && (!pBest || lead < bestLead)) {
                pBest = pJob;
                bestSegment = segment;
                bestLead = lead;
                bestIndex = index;
            }
        }
        if (pBest) {
            m_nextJob = bestIndex + 1;
            *pSegment = bestSegment;
            return pBest;
        }
    }
    // The pass at the best quality only while no deck plays: round robin
    if (m_anyPlaying.load(std::memory_order_relaxed)) {
        return nullptr;
    }
    for (size_t k = 0; k < m_jobs.size(); ++k) {
        const size_t index = (m_nextJob + k) % m_jobs.size();
        const auto& pJob = m_jobs[index];
        if (!pJob->idle || pJob->pCache->restoring()) {
            continue;
        }
        if (!pJob->prepared) {
            m_nextJob = index + 1;
            *pSegment = -1;
            return pJob;
        }
        if (!pJob->pSeparator) {
            continue;
        }
        int lead = 0;
        const int segment = nextSegment(*pJob, pJob->pPlayPosition, &lead);
        if (segment >= 0) {
            m_nextJob = index + 1;
            *pSegment = segment;
            return pJob;
        }
    }
    return nullptr;
}

bool StemSeparationService::hasRunnableJob() const {
    // Caller holds m_mutex
    const bool anyPlaying = m_anyPlaying.load(std::memory_order_relaxed);
    return std::any_of(m_jobs.begin(), m_jobs.end(), [this, anyPlaying](const auto& pJob) {
        return pJob->cancelled.load() ||
                (!pJob->pCache->restoring() && (!pJob->idle || !anyPlaying) &&
                        !waitsForOther(*pJob));
    });
}

void StemSeparationService::workerLoop() {
#ifdef __linux__
    // Otherwise it inherits the name of the thread that started it
    pthread_setname_np(pthread_self(), "StemSeparation");
#endif
    // Below the audio and the GUI (the GPU has no priorities). Done before
    // the network is created so that the CPU thread pool of the inference
    // runtime inherits it. Not the lowest level: the stems of a playing deck
    // must keep up with the play position.
    mixxx::demoteCurrentThreadToBackground(
            mixxx::kThreadNiceLowest, "StemSeparation");
    std::shared_ptr<Job> pLastJob; // the job whose last segment may still be finishing on the CPU
    while (true) {
        // A job whose deck has another track now still holds the decoded one (an hour of it is
        // ~2 GB): free it. Only this thread uses the separators.
        if (pLastJob && pLastJob->cancelled) {
            pLastJob->pSeparator.reset();
            pLastJob.reset();
        }
        std::shared_ptr<Job> pJob;
        int segment = -1;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            // The speed test waits while a track is being separated for a deck
            // that may play (it runs between the segments of the idle passes)
            const auto speedTestNow = [this]() {
                return speedTestDue() &&
                        std::all_of(m_jobs.begin(), m_jobs.end(), [](const auto& pJob) {
                            return pJob->idle || pJob->cancelled.load();
                        });
            };
            m_wake.wait(lock, [this, &speedTestNow] {
                return m_quit || m_preloadNet || hasRunnableJob() || speedTestNow();
            });
            if (m_quit) {
                return;
            }
            if (speedTestNow()) {
                lock.unlock();
                runSpeedTest();
                continue;
            }
            const bool preload = std::exchange(m_preloadNet, false);
            pJob = pickJob(&segment);
            if (!pJob) {
                if (preload) {
                    lock.unlock();
                    ensureNet(liveLevelForWorker());
                }
                continue;
            }
        }
        if (segment == kReleaseAudio) {
            // Decoded again when its turn comes; the stems already made stay in the cache
            kLogger.info() << pJob->group << "Makes room for the deck that plays";
            pJob->pSeparator->flush();
            pJob->pSeparator.reset();
            pJob->prepared = false;
            continue;
        }
        if (!ensureNet(pJob->level)) {
            if (pJob->level == StemCache::kBest && ensureNet(StemCache::kBalanced)) {
                pJob->level = StemCache::kBalanced;
            } else if (pJob->level == StemCache::kBalanced && ensureNet(StemCache::kLight)) {
                // No htdemucs on this phone: the light quality instead
                kLogger.warning() << "Using the light stem quality";
                pJob->level = StemCache::kLight;
            } else {
                pJob->finished = true;
                std::lock_guard<std::mutex> lock(m_mutex);
                m_jobs.erase(std::remove(m_jobs.begin(), m_jobs.end(), pJob), m_jobs.end());
                continue;
            }
        }
        if (segment < 0) {
            if (!prepareJob(pJob.get())) {
                pJob->finished = true;
                std::lock_guard<std::mutex> lock(m_mutex);
                m_jobs.erase(std::remove(m_jobs.begin(), m_jobs.end(), pJob), m_jobs.end());
            }
            continue;
        }
        const auto start = std::chrono::steady_clock::now();
        StemCache* pCache = pJob->pCache.get();
        const StemCache::Level level = pJob->level;
        // The audio dropout check is only about the separations that run
        // while decks may play
        // Only one job writes into a deck's cache at a time: the background CPU stage of the
        // previous job ends before a segment of another job starts
        if (pLastJob && pLastJob != pJob && pLastJob->pSeparator) {
            pLastJob->pSeparator->flush();
        }
        pLastJob = pJob;
        m_busy.store(!pJob->idle, std::memory_order_relaxed);
        const bool ok = pJob->pSeparator->processSegment(segment,
                [pCache, level](long first, long count, const float* stems) {
                    pCache->write(first, count, stems, level);
                });
        m_busy.store(false, std::memory_order_relaxed);
        const double seconds = std::chrono::duration<double>(
                std::chrono::steady_clock::now() - start)
                                       .count();
        kLogger.debug() << pJob->group << "segment" << segment << "in" << seconds << "s";
        if (const auto t = pJob->pSeparator->lastSegmentTimes(); t.netMs > 0 && pJob->pSeparator->doneCount() <= 6) {
            // CPU before / network / CPU after, in ms (with the pipeline the CPU after runs in the background during the next segment)
            kLogger.info() << pJob->group << "segment" << segment << "level" << int(level)
                           << "pre" << int(t.preMs) << "ms, net" << int(t.netMs) << "ms, post (of the previous)"
                           << int(t.postMs) << "ms, total" << int(seconds * 1000) << "ms";
        }
        if (ok && seconds > 0 && !pJob->idle) {
            const double speed = pJob->pSeparator->segmentSeconds() / seconds;
            const double previous = m_speed.load(std::memory_order_relaxed);
            m_speed.store(previous > 0 ? 0.6 * previous + 0.4 * speed : speed,
                    std::memory_order_relaxed);
            // Only while the deck plays: then the separation must keep up
            const bool playing = pJob->pPlay && pJob->pPlay->get() > 0;
            if (!playing) {
                // keep the count: a pause does not make the phone faster
            } else if (speed < kMinSpeed) {
                m_slowSegments.fetch_add(1, std::memory_order_relaxed);
            } else {
                m_slowSegments.store(0, std::memory_order_relaxed);
            }
        }
        const bool finished = pJob->pSeparator->doneCount() == pJob->pSeparator->segmentCount();
        if (!ok || finished) {
            if (!ok) {
                kLogger.warning() << pJob->group << "Separation failed at level" << level
                                  << QString::fromStdString(level == StemCache::kLight
                                                     ? m_pLightNet->error()
                                                     : (level == StemCache::kBest
                                                                       ? m_pBestNet->error()
                                                                       : m_pNet->error()));
            } else {
                kLogger.info() << pJob->group << "Stems complete at level" << level
                               << (pJob->idle ? "(while no deck played)" : "")
                               << pJob->pTrack->getLocation();
                // Next to the track, for the next time it is loaded
                m_pStore->separationComplete(pJob->pTrack, pJob->pCache);
            }
            // The decoded track and the segments are not needed any more
            pJob->finished = true;
            pJob->pSeparator.reset();
            std::lock_guard<std::mutex> lock(m_mutex);
            m_jobs.erase(std::remove(m_jobs.begin(), m_jobs.end(), pJob), m_jobs.end());
        }
    }
}

} // namespace stems
} // namespace mixxx
