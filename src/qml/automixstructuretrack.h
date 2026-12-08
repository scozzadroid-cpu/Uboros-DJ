#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "audio/frame.h"
#include "audio/types.h"
#include "qml/automixstructure.h"
#include "track/beats.h"
#include "track/track.h"
#include "track/track_decl.h"
#include "waveform/waveform.h"

namespace mixxx {
namespace qml {

/// The only link between AutoMixStructure and Mixxx: reads a track's beat grid
/// and main waveform into the plain vectors the detector takes.
///
/// - beats: `Track::getBeats()`, every beat from the first one (`Beats::firstBeat()`,
///   so index 0 = firstBeat) up to the end of the waveform, in seconds
///   (frame position / the beats' sample rate);
/// - bands: `Track::getWaveform()` (the main waveform, not the summary), frame f =
///   `data()[2 f + channel].filtered.{all,low,mid,high}`, the larger of the left and
///   right channel, `framesPerSecond` = track sample rate / `getAudioVisualRatio()`
///   (441 for the main waveform, see AnalyzerWaveform).
///
/// Returns nullopt if the track has no beats, no complete waveform (analysis not
/// finished: `getCompletion() < getDataSize()`) or an unusable sample rate. The
/// beat list is the beat list of the result: `phrase16`, `mixIn`, ... count in it.
/// Costs a copy of the waveform (4 bytes per 1/441 s, ~0.6 MB for 6 minutes); safe
/// to call from any thread that may use the track.
inline std::optional<AutoMixStructure::Input> fromTrack(const TrackPointer& pTrack) {
    // Far beyond any real track (a 3 hour set at 200 BPM has 36000 beats): a
    // corrupt tempo must not fill the memory
    constexpr std::size_t kMaxBeats = 100000;

    if (!pTrack) {
        return std::nullopt;
    }
    const BeatsPointer pBeats = pTrack->getBeats();
    const ConstWaveformPointer pWaveform = pTrack->getWaveform();
    const audio::SampleRate trackRate = pTrack->getSampleRate();
    if (!pBeats || !pWaveform || !trackRate.isValid()) {
        return std::nullopt;
    }
    const audio::SampleRate beatsRate = pBeats->getSampleRate();
    const int dataSize = pWaveform->getDataSize();
    const double audioVisualRatio = pWaveform->getAudioVisualRatio();
    if (!beatsRate.isValid() || audioVisualRatio <= 0 || dataSize < ::ChannelCount ||
            pWaveform->getCompletion() < dataSize) {
        return std::nullopt;
    }

    AutoMixStructure::Input input;
    input.framesPerSecond = trackRate.toDouble() / audioVisualRatio;

    // Two channels per waveform frame
    const std::size_t frames = static_cast<std::size_t>(dataSize / ::ChannelCount);
    const WaveformData* pData = pWaveform->data();
    input.bands.resize(frames * 4);
    std::uint8_t* pBand = input.bands.data();
    for (std::size_t frame = 0; frame < frames; ++frame, pBand += 4) {
        const WaveformFilteredData& left = pData[::ChannelCount * frame + ::Left].filtered;
        const WaveformFilteredData& right = pData[::ChannelCount * frame + ::Right].filtered;
        pBand[0] = std::max(left.all, right.all);
        pBand[1] = std::max(left.low, right.low);
        pBand[2] = std::max(left.mid, right.mid);
        pBand[3] = std::max(left.high, right.high);
    }

    // Beats up to the end of the waveform, as seconds
    const double endFrame = static_cast<double>(frames) / input.framesPerSecond * beatsRate.toDouble();
    for (auto it = pBeats->iteratorFrom(audio::kStartFramePos); it != pBeats->cend(); ++it) {
        const audio::FramePos position = *it;
        if (!position.isValid() || position.value() >= endFrame) {
            break;
        }
        if (input.beats.size() >= kMaxBeats) {
            return std::nullopt;
        }
        input.beats.push_back(position.value() / beatsRate.toDouble());
    }
    return input;
}

} // namespace qml
} // namespace mixxx
