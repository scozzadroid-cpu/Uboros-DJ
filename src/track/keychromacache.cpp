#include "track/keychromacache.h"

#include <QCoreApplication>
#include <QThread>
#include <algorithm>
#include <vector>
#ifdef __linux__
#include <sys/resource.h>
#endif

#include "moc_keychromacache.cpp"
#include "sources/audiosourcestereoproxy.h"
#include "sources/soundsourceproxy.h"
#include "track/track.h"
#include "util/logger.h"
#include "util/samplebuffer.h"
#include "util/performancetimer.h"

namespace {

const mixxx::Logger kLogger("KeyChromaCache");

constexpr int kMaxProfiles = 64;
constexpr SINT kBlockFrames = 65536;

/// One whole decode of the track, mixed to mono, into a keychroma::Accumulator
mixxx::keychroma::Profile computeProfile(
        const TrackPointer& pTrack, const std::atomic<bool>& stop) {
    mixxx::AudioSource::OpenParams config;
    config.setChannelCount(mixxx::audio::ChannelCount(2));
    const auto pAudioSource = SoundSourceProxy(pTrack).openAudioSource(config);
    if (!pAudioSource) {
        return {};
    }
    const mixxx::IndexRange range = pAudioSource->frameIndexRange();
    const int sampleRate = static_cast<int>(pAudioSource->getSignalInfo().getSampleRate());
    mixxx::AudioSourceStereoProxy stereo(pAudioSource, kBlockFrames);
    mixxx::SampleBuffer buffer(2 * kBlockFrames);
    std::vector<float> mono(kBlockFrames);
    mixxx::keychroma::Accumulator accumulator(sampleRate);
    SINT position = range.start();
    while (position < range.end()) {
        if (stop.load()) {
            return {};
        }
        const auto want = mixxx::IndexRange::forward(
                position, std::min(kBlockFrames, range.end() - position));
        const auto read = stereo.readSampleFrames(mixxx::WritableSampleFrames(
                want, mixxx::SampleBuffer::WritableSlice(buffer)));
        const SINT frames = read.frameLength();
        if (frames <= 0) {
            break;
        }
        const CSAMPLE* pSamples = read.readableData();
        for (SINT i = 0; i < frames; ++i) {
            mono[i] = 0.5f * (pSamples[2 * i] + pSamples[2 * i + 1]);
        }
        accumulator.process(mono.data(), static_cast<int>(frames));
        position = read.frameIndexRange().end();
    }
    return accumulator.finish();
}

} // namespace

KeyChromaCache* KeyChromaCache::instance() {
    // A child of the application: it stops a decode under way when the app closes
    static KeyChromaCache* pInstance = new KeyChromaCache(QCoreApplication::instance());
    return pInstance;
}

KeyChromaCache::KeyChromaCache(QObject* parent)
        : QObject(parent),
          m_pStop(std::make_shared<std::atomic<bool>>(false)) {
    m_pool.setMaxThreadCount(1);
}

KeyChromaCache::~KeyChromaCache() {
    m_pStop->store(true);
    m_pool.waitForDone(2000);
}

std::optional<mixxx::keychroma::Profile> KeyChromaCache::profile(const TrackPointer& pTrack) {
    if (!pTrack) {
        return std::nullopt;
    }
    const QString location = pTrack->getLocation();
    if (location.isEmpty()) {
        return std::nullopt;
    }
    const auto it = m_profiles.constFind(location);
    if (it != m_profiles.constEnd()) {
        return it.value();
    }
    if (m_pending.contains(location)) {
        return std::nullopt;
    }
    m_pending.insert(location);
    const std::shared_ptr<std::atomic<bool>> pStop = m_pStop;
    m_pool.start([this, pTrack, location, pStop]() {
        // Behind playback, the analysis and the stems
        QThread::currentThread()->setPriority(QThread::LowestPriority);
#ifdef __linux__
        // Linux and Android ignore the Qt priority of a SCHED_OTHER thread: nice it
        setpriority(PRIO_PROCESS, 0, 15);
#endif
        PerformanceTimer timer;
        timer.start();
        const mixxx::keychroma::Profile profile = computeProfile(pTrack, *pStop);
        if (pStop->load()) {
            return;
        }
        kLogger.info() << "profile of" << location << (profile.valid ? "ready" : "failed")
                       << "tuning" << profile.tuningCents << "cents in"
                       << timer.elapsed().debugMillisWithUnit();
        QMetaObject::invokeMethod(
                this,
                [this, location, profile]() {
                    store(location, profile);
                },
                Qt::QueuedConnection);
    });
    return std::nullopt;
}

void KeyChromaCache::store(const QString& location, const mixxx::keychroma::Profile& profile) {
    m_pending.remove(location);
    if (!m_profiles.contains(location)) {
        m_order.append(location);
    }
    m_profiles.insert(location, profile);
    while (m_order.size() > kMaxProfiles) {
        m_profiles.remove(m_order.takeFirst());
    }
    emit profileReady(location);
}
