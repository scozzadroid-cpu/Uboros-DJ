#include "sources/audiosourceprogressivestemproxy.h"

#include "engine/engine.h"
#include "stems/stemcache.h"
#include "util/logger.h"

namespace mixxx {

namespace {

const Logger kLogger("AudioSourceProgressiveStemProxy");

audio::SignalInfo stemSignalInfo(const audio::SignalInfo& stereo) {
    return audio::SignalInfo(audio::ChannelCount::stem(), stereo.getSampleRate());
}

} // namespace

AudioSourceProgressiveStemProxy::AudioSourceProgressiveStemProxy(
        AudioSourcePointer pStereoSource,
        std::shared_ptr<stems::StemCache> pCache)
        : AudioSourceProxy(std::move(pStereoSource),
                  stemSignalInfo(pStereoSource->getSignalInfo())),
          m_pCache(std::move(pCache)) {
    DEBUG_ASSERT(m_pAudioSource->getSignalInfo().getChannelCount() ==
            audio::ChannelCount::stereo());
}

ReadableSampleFrames AudioSourceProgressiveStemProxy::readSampleFramesClamped(
        const WritableSampleFrames& sampleFrames) {
    const SINT frames = sampleFrames.frameLength();
    // Every frame asked for has its stems: the track is not decoded (no
    // read from the drive, no MP3/AAC decoding on the reader thread), the
    // stems alone are the audio. A track restored or separated before plays
    // from the phone's cache even if its drive has a hiccup.
    const IndexRange wanted = sampleFrames.frameIndexRange();
    if (frames > 0 && wanted.start() >= 0 && wanted.end() <= m_pCache->frames() &&
            m_pCache->minLevel(wanted.start(), wanted.end()) != stems::StemCache::kNotReady) {
        CSAMPLE* out = sampleFrames.writableData(0);
        m_pCache->readSlots(wanted.start(), frames, nullptr, out);
        return ReadableSampleFrames(wanted, SampleBuffer::ReadableSlice(out, frames * 8));
    }
    if (m_mix.size() < frames * 2) {
        m_mix = SampleBuffer(frames * 2);
    }
    const auto readable = readSampleFramesClampedOn(*m_pAudioSource,
            WritableSampleFrames(sampleFrames.frameIndexRange(),
                    SampleBuffer::WritableSlice(m_mix.data(), frames * 2)));
    const IndexRange range = readable.frameIndexRange();
    if (range.empty()) {
        return ReadableSampleFrames(range);
    }
    const SINT offset = range.start() - sampleFrames.frameIndexRange().start();
    CSAMPLE* out = sampleFrames.writableData(offset * 8);
    m_pCache->readSlots(range.start(), range.length(), readable.readableData(), out);
    return ReadableSampleFrames(range,
            SampleBuffer::ReadableSlice(out, range.length() * 8));
}

} // namespace mixxx
