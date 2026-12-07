#include "stems/resamplingseparator.h"

#include <algorithm>
#include <cmath>

namespace mixxx {
namespace stems {

namespace {
// The scale of the stem cache and of the kept stems: int16 with 6 dB of headroom
constexpr float kScale = 16384.0f;

int16_t toInt16(float value) {
    return static_cast<int16_t>(std::clamp(std::lrint(value * kScale), -32768L, 32767L));
}
} // namespace

ResamplingSeparator::ResamplingSeparator(std::unique_ptr<Separator> pInner, int sampleRate)
        : m_rate(sampleRate),
          m_down(sampleRate, kNetworkRate),
          m_up(kNetworkRate, sampleRate),
          m_pInner(std::move(pInner)) {
}

ResamplingSeparator::~ResamplingSeparator() {
    // Its background stage calls receive(): gone before anything it uses
    m_pInner.reset();
}

void ResamplingSeparator::setTrack(std::vector<float> interleaved) {
    const long frames = static_cast<long>(interleaved.size() / 2);
    begin(frames);
    append(interleaved.data(), frames);
    std::vector<float>().swap(interleaved);
    finish();
}

void ResamplingSeparator::begin(long frames) {
    m_frames = frames;
    m_innerFrames = m_down.outputFrames(frames);
    m_original.assign(static_cast<size_t>(frames) * 2, 0);
    m_input.assign(static_cast<size_t>(m_innerFrames) * 2, 0.0f);
    m_pending.clear();
    m_pendingStart = 0;
    m_appended = 0;
    m_converted = 0;
}

void ResamplingSeparator::append(const float* interleaved, long count) {
    count = std::min(count, m_frames - m_appended);
    if (count <= 0) {
        return;
    }
    for (long i = 0; i < count * 2; ++i) {
        m_original[static_cast<size_t>(m_appended) * 2 + i] = toInt16(interleaved[i]);
    }
    m_pending.insert(m_pending.end(), interleaved, interleaved + count * 2);
    m_appended += count;
    convert(std::min(m_down.completeFrames(m_appended), m_innerFrames));
}

/// Resamples up to the frame upTo of the network rate, and drops what is not needed any more
void ResamplingSeparator::convert(long upTo) {
    if (upTo <= m_converted) {
        return;
    }
    m_down.process<2>(m_pending.data(),
            m_pendingStart,
            static_cast<long>(m_pending.size() / 2),
            m_converted,
            upTo - m_converted,
            m_input.data() + m_converted * 2);
    m_converted = upTo;
    if (m_converted >= m_innerFrames) {
        return;
    }
    long first = 0;
    long end = 0;
    m_down.inputRange(m_converted, 1, &first, &end);
    const long drop = std::min(first - m_pendingStart, static_cast<long>(m_pending.size() / 2));
    if (drop > 0) {
        m_pending.erase(m_pending.begin(), m_pending.begin() + drop * 2);
        m_pendingStart += drop;
    }
}

void ResamplingSeparator::finish() {
    // The frames past the appended ones are silence for the resampler too
    convert(m_innerFrames);
    m_appended = m_frames;
    std::vector<float>().swap(m_pending);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_pages.clear();
        m_pages.resize(static_cast<size_t>((m_innerFrames + kPage - 1) / kPage));
        m_blockDone.assign(static_cast<size_t>(blockCount()), false);
    }
    m_pInner->setTrack(std::move(m_input));
    m_input = std::vector<float>();
}

int ResamplingSeparator::segmentAt(long frame) const {
    const long inner = static_cast<long>(static_cast<int64_t>(std::max(0L, frame)) *
            kNetworkRate / m_rate);
    return m_pInner->segmentAt(inner);
}

void ResamplingSeparator::segmentRange(int segment, long* pStart, long* pEnd) const {
    long start = 0;
    long end = 0;
    m_pInner->segmentRange(segment, &start, &end);
    *pStart = static_cast<long>(static_cast<int64_t>(start) * m_rate / kNetworkRate);
    *pEnd = std::min(m_frames,
            static_cast<long>((static_cast<int64_t>(end) * m_rate + kNetworkRate - 1) /
                    kNetworkRate));
}

bool ResamplingSeparator::processSegment(int segment, const Output& output) {
    // The inner separator may finish a segment on its own thread, later: the output is kept
    return m_pInner->processSegment(
            segment, [this, output](long start, long count, const float* stems) {
                receive(start, count, stems, output);
            });
}

void ResamplingSeparator::receive(
        long start, long count, const float* stems, const Output& output) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const long from = std::max(0L, start);
    const long to = std::min(m_innerFrames, start + count);
    if (from >= to) {
        return;
    }
    for (long frame = from; frame < to;) {
        const long index = frame / kPage;
        std::unique_ptr<Page>& pPage = m_pages[static_cast<size_t>(index)];
        if (!pPage) {
            pPage = std::make_unique<Page>();
            pPage->data.assign(kPage * 4, 0.0f);
        }
        const long end = std::min(to, (index + 1) * kPage);
        for (long f = frame; f < end; ++f) {
            const float* in = stems + (f - start) * 6;
            float* out = pPage->data.data() + (f - index * kPage) * 4;
            out[0] = in[0]; // drums
            out[1] = in[1];
            out[2] = in[4]; // vocals
            out[3] = in[5];
        }
        pPage->filled += end - frame;
        frame = end;
    }
    // The blocks of the track that may be complete now: around these frames, a page further
    const long margin = kPage + m_up.taps();
    const long firstFrame = static_cast<long>(
            static_cast<int64_t>(std::max(0L, from - margin)) * m_rate / kNetworkRate);
    const long lastFrame = static_cast<long>(
            static_cast<int64_t>(to + margin) * m_rate / kNetworkRate);
    const long lastBlock = std::min(blockCount() - 1, lastFrame / kBlock);
    for (long block = firstFrame / kBlock; block <= lastBlock; ++block) {
        if (!m_blockDone[static_cast<size_t>(block)] && isBlockReady(block)) {
            emitBlock(block, output);
        }
    }
}

void ResamplingSeparator::blockSupport(long block, long* pFirst, long* pEnd) const {
    const long start = block * kBlock;
    m_up.inputRange(start, std::min(kBlock, m_frames - start), pFirst, pEnd);
    *pFirst = std::max(0L, *pFirst);
    *pEnd = std::min(m_innerFrames, *pEnd);
}

bool ResamplingSeparator::isBlockReady(long block) const {
    long first = 0;
    long end = 0;
    blockSupport(block, &first, &end);
    for (long index = first / kPage; index * kPage < end; ++index) {
        const Page* pPage = m_pages[static_cast<size_t>(index)].get();
        if (pPage == nullptr || pPage->filled < std::min(kPage, m_innerFrames - index * kPage)) {
            return false;
        }
    }
    return true;
}

void ResamplingSeparator::emitBlock(long block, const Output& output) {
    const long start = block * kBlock;
    const long length = std::min(kBlock, m_frames - start);
    long first = 0;
    long end = 0;
    blockSupport(block, &first, &end);
    m_window.resize(static_cast<size_t>(std::max(0L, end - first)) * 4);
    for (long frame = first; frame < end;) {
        const long index = frame / kPage;
        const long stop = std::min(end, (index + 1) * kPage);
        const float* in = m_pages[static_cast<size_t>(index)]->data.data() +
                (frame - index * kPage) * 4;
        std::copy(in, in + (stop - frame) * 4, m_window.data() + (frame - first) * 4);
        frame = stop;
    }
    m_upsampled.resize(static_cast<size_t>(length) * 4);
    m_up.process<4>(m_window.data(), first, end - first, start, length, m_upsampled.data());
    m_out.resize(static_cast<size_t>(length) * 6);
    for (long i = 0; i < length; ++i) {
        for (int c = 0; c < 2; ++c) {
            const int drums = toInt16(m_upsampled[i * 4 + c]);
            const int vocals = toInt16(m_upsampled[i * 4 + 2 + c]);
            const int mix = m_original[static_cast<size_t>(start + i) * 2 + c];
            const int rest = std::clamp(mix - drums - vocals, -32768, 32767);
            // Multiples of 1/16384: the cache stores exactly these numbers
            m_out[i * 6 + c] = drums / kScale;
            m_out[i * 6 + 2 + c] = rest / kScale;
            m_out[i * 6 + 4 + c] = vocals / kScale;
        }
    }
    m_blockDone[static_cast<size_t>(block)] = true;
    releasePages(first, end);
    output(start, length, m_out.data());
}

/// A page goes once every block that reads from it was output
void ResamplingSeparator::releasePages(long first, long end) {
    for (long index = first / kPage; index * kPage < end; ++index) {
        std::unique_ptr<Page>& pPage = m_pages[static_cast<size_t>(index)];
        if (!pPage) {
            continue;
        }
        const long taps = m_up.taps();
        const long fromFrame = static_cast<long>(static_cast<int64_t>(
                std::max(0L, index * kPage - taps)) * m_rate / kNetworkRate);
        const long toFrame = static_cast<long>(static_cast<int64_t>(
                (index + 1) * kPage + taps) * m_rate / kNetworkRate);
        bool needed = false;
        const long lastBlock = std::min(blockCount() - 1, toFrame / kBlock);
        for (long block = fromFrame / kBlock; block <= lastBlock && !needed; ++block) {
            if (m_blockDone[static_cast<size_t>(block)]) {
                continue;
            }
            long a = 0;
            long b = 0;
            blockSupport(block, &a, &b);
            needed = a < (index + 1) * kPage && b > index * kPage;
        }
        if (!needed) {
            pPage.reset();
        }
    }
}

} // namespace stems
} // namespace mixxx
