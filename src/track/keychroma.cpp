#include "track/keychroma.h"

#include <dsp/transforms/FFT.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace mixxx {
namespace keychroma {

namespace {

constexpr double kPi = 3.14159265358979323846;
// The prototype: frames of 8192 samples at 22050 Hz, peaks between 80 and 2000 Hz
// above 15 % of the loudest one, frames quieter than 1e-3 skipped
constexpr double kPrototypeFrame = 8192;
constexpr double kPrototypeRate = 22050;
constexpr double kLowHz = 80;
constexpr double kHighHz = 2000;
constexpr double kPeakFraction = 0.15;
constexpr double kSilence = 1e-3;
// 1-cent bins of MIDI notes 0-127
constexpr int kCentBins = 128 * 100;
// Confirmed only with a clear lead in similarity and tunings this close
constexpr double kMinMargin = 0.01;
constexpr double kMaxTuningDifferenceCents = 15;

int frameSizeFor(int sampleRate) {
    const double wanted = kPrototypeFrame * sampleRate / kPrototypeRate;
    int size = 1024;
    while (size * 2 <= wanted * std::sqrt(2.0)) {
        size *= 2;
    }
    return size;
}

// How rough two pitch classes sound together, by their distance in semitones:
// minor second / major seventh, tritone, major second / minor seventh
double roughness(int semitones) {
    switch ((semitones % 12 + 12) % 12) {
    case 1:
    case 11:
        return 1.0;
    case 6:
        return 0.6;
    case 2:
    case 10:
        return 0.25;
    default:
        return 0.0;
    }
}

} // namespace

Accumulator::Accumulator(int sampleRate)
        : m_sampleRate(std::max(1, sampleRate)),
          m_frameSize(frameSizeFor(m_sampleRate)),
          m_pFft(std::make_unique<FFTReal>(m_frameSize)),
          m_window(m_frameSize),
          m_frame(m_frameSize),
          m_windowed(m_frameSize),
          // FFTReal writes the whole spectrum (also the redundant conjugate half)
          m_magnitudes(m_frameSize),
          m_centHistogram(kCentBins) {
    // Hann, as numpy.hanning
    for (int i = 0; i < m_frameSize; ++i) {
        m_window[i] = 0.5 - 0.5 * std::cos(2 * kPi * i / (m_frameSize - 1));
    }
}

Accumulator::~Accumulator() = default;

void Accumulator::process(const float* pMono, int frames) {
    const int hop = m_frameSize / 2;
    while (frames > 0) {
        const int take = std::min(frames, m_frameSize - m_filled);
        for (int i = 0; i < take; ++i) {
            m_frame[m_filled + i] = pMono[i];
        }
        m_filled += take;
        pMono += take;
        frames -= take;
        if (m_filled == m_frameSize) {
            analyzeFrame();
            std::memmove(m_frame.data(), m_frame.data() + hop, (m_frameSize - hop) * sizeof(double));
            m_filled = m_frameSize - hop;
        }
    }
}

void Accumulator::analyzeFrame() {
    for (int i = 0; i < m_frameSize; ++i) {
        m_windowed[i] = m_frame[i] * m_window[i];
    }
    m_pFft->forwardMagnitude(m_windowed.data(), m_magnitudes.data());
    const double binHz = static_cast<double>(m_sampleRate) / m_frameSize;
    // The bins strictly between 80 and 2000 Hz
    const int low = static_cast<int>(std::floor(kLowHz / binHz)) + 1;
    const int high = std::min(static_cast<int>(std::ceil(kHighHz / binHz)) - 1, m_frameSize / 2);
    if (high - low < 2) {
        return;
    }
    double loudest = 0;
    for (int k = low; k <= high; ++k) {
        loudest = std::max(loudest, m_magnitudes[k]);
    }
    // The same gate as the prototype: its magnitudes grow with the frame length
    if (loudest < kSilence * m_frameSize / kPrototypeFrame) {
        return;
    }
    for (int k = low + 1; k < high; ++k) {
        const double a = m_magnitudes[k - 1];
        const double b = m_magnitudes[k];
        const double c = m_magnitudes[k + 1];
        if (!(b > a && b > c && b > kPeakFraction * loudest)) {
            continue;
        }
        // Parabolic interpolation of the peak
        const double d = 0.5 * (a - c) / (a - 2 * b + c + 1e-12);
        const double hz = (k + d) * binHz;
        if (hz <= 0) {
            continue;
        }
        const double midi = 69 + 12 * std::log2(hz / 440.0);
        const double deviation = midi - std::round(midi);
        m_tuningRe += b * std::cos(2 * kPi * deviation);
        m_tuningIm += b * std::sin(2 * kPi * deviation);
        const int bin = static_cast<int>(std::lround(midi * 100));
        if (bin >= 0 && bin < kCentBins) {
            m_centHistogram[bin] += b;
        }
    }
}

Profile Accumulator::finish() {
    Profile profile;
    // Circular mean of the distances from the nearest semitone: the tuning
    const double tuning = std::atan2(m_tuningIm, m_tuningRe) / (2 * kPi);
    profile.tuningCents = tuning * 100;
    std::array<double, 12> chroma{};
    for (int bin = 0; bin < kCentBins; ++bin) {
        const double weight = m_centHistogram[bin];
        if (weight <= 0) {
            continue;
        }
        const int note = static_cast<int>(std::lround(bin / 100.0 - tuning));
        chroma[((note % 12) + 12) % 12] += weight;
    }
    double norm = 0;
    for (double& value : chroma) {
        value = std::sqrt(value);
        norm += value * value;
    }
    norm = std::sqrt(norm);
    if (norm <= 0) {
        return profile;
    }
    for (int i = 0; i < 12; ++i) {
        profile.chroma[i] = chroma[i] / norm;
    }
    profile.valid = true;
    return profile;
}

Verdict judge(const Profile& follower, const Profile& leader, int shift) {
    Verdict verdict;
    if (!follower.valid || !leader.valid) {
        return verdict;
    }
    // -6 .. 5
    shift = ((shift + 6) % 12 + 12) % 12 - 6;
    std::array<double, 12> similarity{};
    std::array<double, 12> rough{};
    for (int s = -6; s < 6; ++s) {
        std::array<double, 12> moved{};
        for (int i = 0; i < 12; ++i) {
            moved[i] = follower.chroma[((i - s) % 12 + 12) % 12];
        }
        double sim = 0;
        double r = 0;
        for (int i = 0; i < 12; ++i) {
            sim += moved[i] * leader.chroma[i];
            for (int j = 0; j < 12; ++j) {
                r += moved[i] * leader.chroma[j] * roughness(j - i);
            }
        }
        similarity[s + 6] = sim;
        rough[s + 6] = r;
    }
    verdict.smoothestShift = static_cast<int>(
                                     std::min_element(rough.begin(), rough.end()) - rough.begin()) -
            6;
    verdict.mostSimilarShift =
            static_cast<int>(std::max_element(similarity.begin(), similarity.end()) -
                    similarity.begin()) -
            6;
    double bestOther = -1;
    for (int s = -6; s < 6; ++s) {
        if (s != shift) {
            bestOther = std::max(bestOther, similarity[s + 6]);
        }
    }
    verdict.margin = similarity[shift + 6] - bestOther;
    verdict.tuningDifferenceCents = std::abs(follower.tuningCents - leader.tuningCents);
    verdict.confirmed = verdict.smoothestShift == shift && verdict.margin >= kMinMargin &&
            verdict.tuningDifferenceCents <= kMaxTuningDifferenceCents;
    return verdict;
}

} // namespace keychroma
} // namespace mixxx
