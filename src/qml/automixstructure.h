#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mixxx {
namespace qml {

/// Song-structure detector for Auto Mix: beat times + Mixxx's filtered waveform
/// in, bar/phrase phase, sections, two mix points and a confidence out.
///
/// A pure function of its input: no Mixxx or Qt types, no files, no audio
/// decoding, no machine learning, no downbeat input. It is a line-by-line port
/// of the Python prototype (detector.py) and gives the same output on the same
/// input (floor division, percentiles, ties and rounding are ported exactly).
/// Cost: a few hundred microseconds per track, one pass over the waveform plus
/// a few vectors of the size of the beat list.
///
/// Positions in the result are indices into the beat list given as input.
class AutoMixStructure {
  public:
    /// Every threshold is relative to the track's own levels. The defaults are
    /// the tuned values of the prototype.
    struct Params {
        double refPercentile = 90; // per channel: the track's own "loud" level
        double silent = 0.15;      // a beat quieter than this (all / ref) is lead-in or tail
        double clip = 1.5;         // channels are clipped here after normalising
        // Grid snap: one shift for the whole grid onto the low-band onsets
        double snapNominal = 0.010; // s, where the low band rises most on a grid on the beat
        double snapReach = 0.080;   // s, largest correction; more could lock onto an off-beat
        // Kick attack: rise of the low band at the beat, windows in seconds around it
        double attackPeakFrom = -0.06;
        double attackPeakTo = 0.12;
        double attackFloorFrom = -0.18;
        double attackFloorTo = -0.08;
        double minKick = 0.12; // kick ref below this * low ref: the track has no kick to follow
        // Phrase offset
        int windows[2] = {8, 16}; // beats compared on each side of a boundary
        // all, low, mid, high, kick
        double channelWeight[5] = {1.0, 2.0, 0.5, 0.5, 2.0};
        int peakRadius = 3;     // a change point is the largest change within +-3 beats
        int medianRadius = 16;  // its weight is the height above the local median ...
        double weightCap = 1.0; // ... capped, then squared
        double wBackbeat = 0.5; // claps/snares on 2 and 4
        double wAccent = 1.0;   // the one tends to carry the strongest kick
        double wStart4 = 0.15;  // prior: tracks tend to start on the one ...
        double wStart16 = 0.25; // ... and on a phrase line
        // Bars
        double kickOn = 0.5;    // kick/bass present: (kick + low) / 2 >= kickOn ...
        double kickMin = 0.2;   // ... and kick >= kickMin (a held bass alone is a break) ...
        double lowMin = 0.3;    // ... and low >= lowMin (so is a bare kick)
        double fullLow = 0.6;   // full (drop/chorus): present, low >= fullLow ...
        // ... and (mid + high) / 2 >= fullUpper. The prototype asks for mids and
        // highs too; 0 counts a drum-and-bass-only groove as full and moves
        // mix_in earlier (141 of 334 test tracks, median 32 beats).
        double fullUpper = 0.5;
        double buildRise = 0.12; // build: (mid + high) / 2 rises by this before a full part
        int mixBeats = 32;       // the app's transition: mixOut leaves at least this much music
        // Confidence
        double marginScale = 0.4;    // a winning margin of this size counts as certain
        double contrastFloor = 0.12; // full vs the rest, in band levels: no structure below this ...
        double contrastSpan = 0.25;  // ... certain at floor + span
    };

    /// What the detector needs from a track.
    struct Input {
        /// Beat times in seconds, ascending: the whole grid from the first beat.
        std::vector<double> beats;
        /// The main waveform, 4 values per frame: all, low, mid, high (0..255, the
        /// larger of left and right), `framesPerSecond` frames per second.
        std::vector<std::uint8_t> bands;
        double framesPerSecond = 441.0;

        std::size_t frames() const {
            return bands.size() / 4;
        }
    };

    enum class Label {
        Intro,
        Full,
        Break,
        Build,
        Outro,
    };

    /// `[start, end)` in beat indices.
    struct Section {
        int start;
        int end;
        Label label;
    };

    struct Result {
        /// A beat index that starts a 16-beat (32-beat) phrase: lines are
        /// phrase16 + 16 k (phrase32 + 32 k), also for negative k.
        int phrase16 = 0;
        int phrase32 = 0;
        /// Empty when there is no full part.
        std::vector<Section> sections;
        /// Start of the first full part, on a phrase line; -1 if none.
        int mixIn = -1;
        /// Where to start mixing out, on a phrase line after mixIn with at least
        /// Params::mixBeats of music left; -1 if none.
        int mixOut = -1;
        double phraseConfidence = 0.0;    // 0..1
        double structureConfidence = 0.0; // 0..1
        double confidence = 0.0;          // min of the two
        /// First beat that is audible and one past the last one (beat indices).
        /// Both 0 when nothing was detected.
        int first = 0;
        int end = 0;
        /// False if the track has no usable kick (the kick channel then follows
        /// the low band and the structure confidence is halved).
        bool hasKick = false;

        /// False if the input was too short or silent: nothing was detected and
        /// the confidence is 0.
        bool valid() const {
            return end > first;
        }
    };

    AutoMixStructure() = default;
    explicit AutoMixStructure(const Params& params)
            : m_params(params) {
    }

    const Params& params() const {
        return m_params;
    }

    /// Empty result (confidence 0, no sections, no mix points) if there are
    /// fewer than 64 beats, no beat is audible, or fewer than 64 beats between
    /// the first and the last audible one.
    Result analyze(const Input& input) const {
        return analyze(input.beats, input.bands.data(), input.frames(), input.framesPerSecond);
    }

    /// Same, on a waveform that is not copied: `bands` points to `frames` * 4
    /// values (all, low, mid, high per frame).
    Result analyze(const std::vector<double>& beats,
            const std::uint8_t* bands,
            std::size_t frames,
            double framesPerSecond = 441.0) const;

    static const char* labelName(Label label);

  private:
    Params m_params;
};

} // namespace qml
} // namespace mixxx
