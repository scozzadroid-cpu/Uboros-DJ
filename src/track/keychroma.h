#pragma once

#include <array>
#include <memory>
#include <vector>

class FFTReal;

namespace mixxx {
namespace keychroma {

/// What a track sounds like harmonically, for Key Sync (17/12/2026): how much of
/// each of the 12 pitch classes it plays (C = 0; from the spectral peaks between
/// 80 and 2000 Hz, square-root compressed, unit length) and how far its tuning is
/// from A = 440 Hz, in cents. The same measure as rc/agents/key-sync-chroma.py,
/// which told the good Key Sync pairs from the bad ones.
struct Profile {
    std::array<double, 12> chroma{};
    double tuningCents = 0;
    bool valid = false;
};

/// Collects a Profile from the mono samples of a whole track, block after block
/// (any block size). Frames of 8192 samples at 22050 Hz in the prototype: here
/// the power of two closest to the same length (0.37 s, 16384 at 44.1/48 kHz),
/// a frame every half frame.
class Accumulator {
  public:
    explicit Accumulator(int sampleRate);
    ~Accumulator();

    void process(const float* pMono, int frames);
    Profile finish();

  private:
    void analyzeFrame();

    const int m_sampleRate;
    const int m_frameSize;
    std::unique_ptr<FFTReal> m_pFft;
    std::vector<double> m_window;
    std::vector<double> m_frame;
    std::vector<double> m_windowed;
    std::vector<double> m_magnitudes;
    int m_filled = 0;
    // The peaks of all frames: their weight in 1-cent bins of the MIDI scale, and
    // the circular mean of their distance from the nearest semitone
    std::vector<double> m_centHistogram;
    double m_tuningRe = 0;
    double m_tuningIm = 0;
};

/// The judgement on two tracks played together by Key Sync: the follower is
/// moved by `shift` semitones against the leader. Confirmed when the audio agrees:
/// of the 12 possible shifts, `shift` is the smoothest (the least rough: semitones,
/// tritones and seconds between the notes of the two) and the most similar by a
/// margin, and the two tunings are close. On the reference pairs: Populous +
/// Eurofiestón and Around the World + Love Inc confirmed, Eurofiestón + Disco
/// Incantato and I Feel Love + Fly Me To The Moon not.
struct Verdict {
    bool confirmed = false;
    int smoothestShift = 0;
    int mostSimilarShift = 0;
    // similarity at `shift` minus the best of the other shifts
    double margin = 0;
    double tuningDifferenceCents = 0;
};

Verdict judge(const Profile& follower, const Profile& leader, int shift);

} // namespace keychroma
} // namespace mixxx
