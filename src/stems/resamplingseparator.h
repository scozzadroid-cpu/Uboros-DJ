#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "stems/rationalresampler.h"
#include "stems/separator.h"

namespace mixxx {
namespace stems {

/// Separates a track that is not at 44.1 kHz, the rate of the networks: the input is resampled
/// to 44.1 kHz for the inner separator, drums and vocals come back to the rate of the track and
/// bass + melody is the track minus the two. With all the stems at 100 % the deck plays exactly
/// the track (as with the kept .mxflac stems), the resampling only touches the isolated stems.
///
/// Everything is computed by position, so the segments can come in any order. A block of the
/// track is output once the inner separator gave all it needs: at the border of two segments,
/// when both are done. The track is given in blocks (begin(), append(), finish()): it is never
/// held as float at its own rate.
class ResamplingSeparator : public Separator {
  public:
    static constexpr int kNetworkRate = 44100;
    /// Frames of the track per output block: the chunks of the stem cache
    static constexpr long kBlock = 8192;

    ResamplingSeparator(std::unique_ptr<Separator> pInner, int sampleRate);
    ~ResamplingSeparator() override;

    void begin(long frames);
    /// The next interleaved stereo frames of the track, at its rate
    void append(const float* interleaved, long count);
    /// What was not appended is silence
    void finish();

    void setTrack(std::vector<float> interleaved) override;
    long frames() const override {
        return m_frames;
    }
    int segmentCount() const override {
        return m_pInner->segmentCount();
    }
    bool isSegmentDone(int segment) const override {
        return m_pInner->isSegmentDone(segment);
    }
    int doneCount() const override {
        return m_pInner->doneCount();
    }
    int segmentAt(long frame) const override;
    bool processSegment(int segment, const Output& output) override;
    double segmentSeconds() const override {
        return m_pInner->segmentSeconds();
    }
    void segmentRange(int segment, long* pStart, long* pEnd) const override;
    void flush() override {
        m_pInner->flush();
    }
    SegmentTimes lastSegmentTimes() const override {
        return m_pInner->lastSegmentTimes();
    }

  private:
    /// Frames of the network rate kept per page of drums and vocals
    static constexpr long kPage = 16384;
    struct Page {
        std::vector<float> data; // drums L R, vocals L R
        long filled = 0;
    };

    void convert(long upTo);
    void receive(long start, long count, const float* stems, const Output& output);
    long blockCount() const {
        return (m_frames + kBlock - 1) / kBlock;
    }
    /// The frames of the network rate that a block of the track needs
    void blockSupport(long block, long* pFirst, long* pEnd) const;
    bool isBlockReady(long block) const;
    void emitBlock(long block, const Output& output);
    void releasePages(long first, long end);

    const int m_rate;
    const RationalResampler m_down; // rate -> network
    const RationalResampler m_up;   // network -> rate
    long m_frames = 0;
    long m_innerFrames = 0;

    // the input
    std::vector<int16_t> m_original; // the track, for bass + melody (16384 = full scale)
    std::vector<float> m_input;      // resampled, until finish()
    std::vector<float> m_pending;    // the frames of the track the next output still needs
    long m_pendingStart = 0;
    long m_appended = 0;
    long m_converted = 0;

    // the output, from the threads of the inner separator
    std::mutex m_mutex;
    std::vector<std::unique_ptr<Page>> m_pages;
    std::vector<bool> m_blockDone;
    std::vector<float> m_window, m_upsampled, m_out;

    /// Reset first by the destructor: its background stage may still be giving output
    std::unique_ptr<Separator> m_pInner;
};

} // namespace stems
} // namespace mixxx
