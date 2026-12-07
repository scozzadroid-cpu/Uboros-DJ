#pragma once

// Polyphase FIR resampler for a rational ratio with random access: an output frame is a
// function of its position only, so blocks computed in any order are identical (the segments
// of the stem separation arrive in any order). Kaiser-windowed sinc, about 80 dB of stopband.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>

namespace mixxx {
namespace stems {

class RationalResampler {
  public:
    RationalResampler(int inRate, int outRate, int tapsAtUnity = 64) {
        const int g = std::gcd(inRate, outRate);
        m_up = outRate / g;
        m_down = inRate / g;
        // Cutoff relative to the input Nyquist; going down it follows the output one, and the
        // filter is longer by the same factor to keep the transition narrow
        const double ratio = std::min(1.0, static_cast<double>(outRate) / inRate);
        const double cutoff = 0.945 * ratio;
        m_taps = (static_cast<int>(std::ceil(tapsAtUnity / ratio)) + 3) / 4 * 4;
        m_half = m_taps / 2;
        const double beta = 8.0;
        const double pi = 3.14159265358979323846;
        m_coefficients.resize(static_cast<size_t>(m_up) * m_taps);
        for (int phase = 0; phase < m_up; ++phase) {
            float* h = &m_coefficients[static_cast<size_t>(phase) * m_taps];
            double sum = 0;
            std::vector<double> raw(m_taps);
            for (int k = 0; k < m_taps; ++k) {
                // Distance of tap k from the exact input position of this phase
                const double x = (k - m_half + 1) - static_cast<double>(phase) / m_up;
                const double s = x == 0 ? 1.0 : std::sin(pi * cutoff * x) / (pi * cutoff * x);
                const double r = x / m_half;
                const double w = std::abs(r) >= 1.0 ? 0.0
                                                    : bessel0(beta * std::sqrt(1.0 - r * r)) /
                                bessel0(beta);
                raw[k] = cutoff * s * w;
                sum += raw[k];
            }
            for (int k = 0; k < m_taps; ++k) {
                h[k] = static_cast<float>(raw[k] / sum); // unity gain at DC, every phase
            }
        }
    }

    int taps() const {
        return m_taps;
    }
    long outputFrames(long inFrames) const {
        return static_cast<long>((static_cast<int64_t>(inFrames) * m_up + m_down - 1) / m_down);
    }
    /// How many output frames, from the first, need nothing past the first inFrames input ones
    long completeFrames(long inFrames) const {
        const int64_t usable = static_cast<int64_t>(inFrames) - m_half;
        return usable <= 0 ? 0 : static_cast<long>((usable * m_up + m_down - 1) / m_down);
    }
    /// Input frames [*pFirst, *pEnd) used by the output frames [start, start + count)
    void inputRange(long start, long count, long* pFirst, long* pEnd) const {
        *pFirst = position(start) - m_half + 1;
        *pEnd = position(start + count - 1) + m_half + 1;
    }

    /// Output frames [start, start + count), interleaved. in holds the input frames
    /// [inStart, inStart + inCount); the ones outside of it count as silence.
    template<int Channels>
    void process(const float* in, long inStart, long inCount, long start, long count, float* out) const {
        for (long i = 0; i < count; ++i) {
            const int64_t t = static_cast<int64_t>(start + i) * m_down;
            const long first = static_cast<long>(t / m_up) - m_half + 1 - inStart;
            const float* h = &m_coefficients[static_cast<size_t>(t % m_up) * m_taps];
            float acc[Channels] = {};
            const long a = std::max(0L, -first);
            const long b = std::min<long>(m_taps, inCount - first);
            const float* x = in + (first + a) * Channels;
            for (long k = a; k < b; ++k, x += Channels) {
                for (int c = 0; c < Channels; ++c) {
                    acc[c] += h[k] * x[c];
                }
            }
            for (int c = 0; c < Channels; ++c) {
                out[i * Channels + c] = acc[c];
            }
        }
    }

  private:
    long position(long frame) const {
        return static_cast<long>(static_cast<int64_t>(frame) * m_down / m_up);
    }
    static double bessel0(double x) {
        double sum = 1, term = 1;
        for (int k = 1; k < 50; ++k) {
            term *= (x / (2 * k)) * (x / (2 * k));
            sum += term;
        }
        return sum;
    }

    int m_up = 1;
    int m_down = 1;
    int m_taps = 0;
    int m_half = 0;
    std::vector<float> m_coefficients; // m_up phases x m_taps
};

} // namespace stems
} // namespace mixxx
