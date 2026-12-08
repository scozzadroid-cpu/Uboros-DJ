#include "qml/automixstructure.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

// The output must not depend on the compiler fusing a * b + c: values that sit
// on a rounding boundary (floor(t * 441 + 0.5)) would move by one frame. The
// prototype's numbers (and every thresholded decision) were produced without
// fused operations, and so was the C++ test that checks this port against them.
#if defined(__clang__)
#pragma clang fp contract(off)
#elif defined(__GNUC__)
#pragma GCC optimize("fp-contract=off")
#endif

namespace mixxx {
namespace qml {

namespace {

using Params = AutoMixStructure::Params;
using Section = AutoMixStructure::Section;
using Label = AutoMixStructure::Label;

// Channels of the waveform ...
constexpr int kAll = 0;
constexpr int kLow = 1;
constexpr int kMid = 2;
constexpr int kHigh = 3;
constexpr int kBands = 4;
// ... and of the per-beat features: the same four plus the kick attack
constexpr int kKick = 4;
constexpr int kChannels = 5;

constexpr int kMinBeats = 64;
constexpr int kMinAudibleBeats = 64;
// Backbeat: windows around the beat (seconds)
constexpr double kBackbeatAfterFrom = -0.01;
constexpr double kBackbeatAfterTo = 0.06;
constexpr double kBackbeatBeforeFrom = -0.08;
constexpr double kBackbeatBeforeTo = -0.02;
constexpr int kBackbeatMinBeats = 16; // per parity of the beat index
constexpr int kAccentMinBeats = 8;    // per position in the bar
// Builds: longest first, in bars
constexpr int kBuildBars[] = {8, 4, 2};

/// Floor division: C++ `/` truncates toward zero, which is wrong for a < 0.
int fdiv(int a, int b) {
    int q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) {
        --q;
    }
    return q;
}

/// Sort ascending, return `s[min(len - 1, floor(q / 100 * len))]`. Reorders
/// `values`. Not empty.
double percentile(std::vector<double>* pValues, double q) {
    const std::size_t size = pValues->size();
    const std::size_t index = std::min(size - 1,
            static_cast<std::size_t>(q / 100.0 * static_cast<double>(size)));
    std::nth_element(pValues->begin(), pValues->begin() + index, pValues->end());
    return (*pValues)[index];
}

/// The waveform: 4 values per frame, all/low/mid/high.
struct Waveform {
    const std::uint8_t* data;
    std::int64_t frames;
    double fps;

    /// Frames from `floor(a * fps + 0.5)` up to but excluding `floor(b * fps + 0.5)`,
    /// clipped to 0..frames. May be empty.
    struct Span {
        std::int64_t from;
        std::int64_t to;
        bool empty() const {
            return to <= from;
        }
    };

    std::int64_t frameAt(double t) const {
        const double x = std::floor(t * fps + 0.5);
        if (!(x > 0)) {
            return 0;
        }
        if (x >= static_cast<double>(frames)) {
            return frames;
        }
        return static_cast<std::int64_t>(x);
    }

    Span span(double t0, double t1) const {
        return {frameAt(t0), frameAt(t1)};
    }

    int at(std::int64_t frame, int band) const {
        return data[frame * kBands + band];
    }

    /// Not empty.
    double mean(int band, Span s) const {
        std::uint64_t sum = 0;
        for (std::int64_t i = s.from; i < s.to; ++i) {
            sum += at(i, band);
        }
        return static_cast<double>(sum) / static_cast<double>(s.to - s.from);
    }

    /// Not empty.
    int max(int band, Span s) const {
        int m = 0;
        for (std::int64_t i = s.from; i < s.to; ++i) {
            m = std::max(m, at(i, band));
        }
        return m;
    }
};

/// Seconds to add to every beat so that the grid sits on the kick (at most
/// +-snapReach): the lag at which the low band rises most at the beats.
///     rise[n]  = max(0, low[n] - low[n-5])        (0 for n < 5)
///     total(k) = sum over beats of rise[clamp(floor(t*fps+0.5) + k, 0, N-1)]
double gridShift(const std::vector<double>& t, const Waveform& w, const Params& p) {
    const int lagFrom = static_cast<int>(std::floor((p.snapNominal - p.snapReach) * w.fps + 0.5));
    const int lagTo = static_cast<int>(std::floor((p.snapNominal + p.snapReach) * w.fps + 0.5));
    std::vector<std::int64_t> frames(t.size());
    for (std::size_t i = 0; i < t.size(); ++i) {
        frames[i] = static_cast<std::int64_t>(std::floor(t[i] * w.fps + 0.5));
    }
    const std::int64_t lastFrame = w.frames - 1;
    std::int64_t bestTotal = 0;
    int bestLag = 0;
    for (int lag = lagFrom; lag <= lagTo; ++lag) {
        std::int64_t total = 0;
        for (const std::int64_t frame : frames) {
            const std::int64_t n = std::min(std::max(frame + lag, std::int64_t{0}), lastFrame);
            if (n >= 5) {
                total += std::max(w.at(n, kLow) - w.at(n - 5, kLow), 0);
            }
        }
        // The first lag with the largest total wins; all zero: no shift
        if (total > bestTotal) {
            bestTotal = total;
            bestLag = lag;
        }
    }
    if (bestTotal <= 0) {
        return 0.0;
    }
    return static_cast<double>(bestLag) / w.fps - p.snapNominal;
}

/// (n, 5) row-major: the mean of all/low/mid/high over each beat, plus the kick
/// attack at its start.
std::vector<double> beatFeatures(const std::vector<double>& t, const Waveform& w, const Params& p) {
    const int n = static_cast<int>(t.size());
    std::vector<double> intervals(n - 1);
    for (int i = 0; i + 1 < n; ++i) {
        intervals[i] = t[i + 1] - t[i];
    }
    const double period = percentile(&intervals, 50);

    std::vector<double> feat(static_cast<std::size_t>(n) * kChannels, 0.0);
    for (int i = 0; i < n; ++i) {
        const double t0 = t[i];
        const double t1 = i + 1 < n ? t[i + 1] : t0 + period;
        double* row = &feat[static_cast<std::size_t>(i) * kChannels];
        const Waveform::Span beat = w.span(t0, t1);
        if (!beat.empty()) {
            // One pass over the beat, four sums (plain pointer loop: stays fast at -O2)
            std::uint64_t sums[kBands] = {0, 0, 0, 0};
            const std::uint8_t* q = w.data + beat.from * kBands;
            for (std::int64_t j = beat.from; j < beat.to; ++j, q += kBands) {
                sums[kAll] += q[kAll];
                sums[kLow] += q[kLow];
                sums[kMid] += q[kMid];
                sums[kHigh] += q[kHigh];
            }
            const double count = static_cast<double>(beat.to - beat.from);
            for (int k = 0; k < kBands; ++k) {
                row[k] = static_cast<double>(sums[k]) / count;
            }
        }
        const Waveform::Span peak = w.span(t0 + p.attackPeakFrom, t0 + p.attackPeakTo);
        const Waveform::Span floor = w.span(t0 + p.attackFloorFrom, t0 + p.attackFloorTo);
        if (!peak.empty()) {
            const double base = floor.empty() ? 0.0 : w.mean(kLow, floor);
            row[kKick] = std::max(0.0, static_cast<double>(w.max(kLow, peak)) - base);
        }
    }
    return feat;
}

/// Mean of rows [from, to) of an (n, 5) matrix; to > from.
void meanRows(const std::vector<double>& m, int from, int to, double* out) {
    for (int c = 0; c < kChannels; ++c) {
        double sum = m[static_cast<std::size_t>(from) * kChannels + c];
        for (int i = from + 1; i < to; ++i) {
            sum += m[static_cast<std::size_t>(i) * kChannels + c];
        }
        out[c] = sum / static_cast<double>(to - from);
    }
}

/// Channels relative to the track's loud level, in place (the features become
/// `f`). Finds the first and the last audible beat. False if no beat is audible.
bool normalise(std::vector<double>* pFeat,
        const Params& p,
        int* pFirst,
        int* pEnd,
        bool* pHasKick) {
    std::vector<double>& feat = *pFeat;
    const int n = static_cast<int>(feat.size() / kChannels);
    std::vector<double> scratch(n);
    for (int i = 0; i < n; ++i) {
        scratch[i] = feat[static_cast<std::size_t>(i) * kChannels + kAll];
    }
    const double loud = std::max(percentile(&scratch, p.refPercentile), 1.0);
    int first = -1;
    int last = -1;
    for (int i = 0; i < n; ++i) {
        if (feat[static_cast<std::size_t>(i) * kChannels + kAll] >= p.silent * loud) {
            if (first < 0) {
                first = i;
            }
            last = i;
        }
    }
    if (first < 0) {
        return false;
    }
    const int end = last + 1;
    double ref[kChannels];
    for (int c = 0; c < kChannels; ++c) {
        scratch.resize(end - first);
        for (int i = first; i < end; ++i) {
            scratch[i - first] = feat[static_cast<std::size_t>(i) * kChannels + c];
        }
        ref[c] = std::max(percentile(&scratch, p.refPercentile), 1.0);
    }
    for (int i = 0; i < n; ++i) {
        for (int c = 0; c < kChannels; ++c) {
            double& v = feat[static_cast<std::size_t>(i) * kChannels + c];
            v = std::min(v / ref[c], p.clip);
        }
    }
    const bool hasKick = ref[kKick] >= p.minKick * ref[kLow];
    if (!hasKick) {
        for (int i = 0; i < n; ++i) {
            feat[static_cast<std::size_t>(i) * kChannels + kKick] =
                    feat[static_cast<std::size_t>(i) * kChannels + kLow];
        }
    }
    *pFirst = first;
    *pEnd = end;
    *pHasKick = hasKick;
    return true;
}

/// How much the five channels differ across each beat boundary b (beat b starts
/// a new part). Zero outside first + 2 .. end - 2.
std::vector<double> changeCurve(const std::vector<double>& f, int first, int end, const Params& p) {
    const int n = static_cast<int>(f.size() / kChannels);
    std::vector<double> d(n, 0.0);
    double after[kChannels];
    double before[kChannels];
    for (int b = first + 2; b < end - 1; ++b) {
        double total = 0.0;
        for (const int w : p.windows) {
            const int lo = std::max(first, b - w);
            const int hi = std::min(end, b + w);
            meanRows(f, b, hi, after);
            meanRows(f, lo, b, before);
            double sum = 0.0;
            for (int c = 0; c < kChannels; ++c) {
                sum += std::abs(after[c] - before[c]) * p.channelWeight[c];
            }
            total += sum;
        }
        d[b] = total / 2; // two windows
    }
    return d;
}

struct ChangePoint {
    int beat;
    double weight;
};

/// Local maxima of the change curve that stand above their surroundings.
std::vector<ChangePoint> changePoints(const std::vector<double>& d, int first, int end, const Params& p) {
    const int n = static_cast<int>(d.size());
    std::vector<ChangePoint> points;
    std::vector<double> around;
    // The start and the final cut are not phrase changes
    for (int b = first + 4; b < end - 7; ++b) {
        const int lo = std::max(0, b - p.peakRadius);
        const int hi = std::min(n, b + p.peakRadius + 1);
        if (d[b] <= 0 || d[b] < *std::max_element(d.begin() + lo, d.begin() + hi) ||
                (b > lo && d[b] <= *std::max_element(d.begin() + lo, d.begin() + b))) {
            continue;
        }
        around.assign(d.begin() + std::max(0, b - p.medianRadius),
                d.begin() + std::min(n, b + p.medianRadius + 1));
        const double weight = std::min(d[b] - percentile(&around, 50), p.weightCap);
        if (weight > 0) {
            points.push_back({b, weight * weight});
        }
    }
    return points;
}

/// -1..1: > 0 when claps/snares sit on odd beat indices, < 0 on even ones.
double backbeat(const Waveform& w,
        const std::vector<double>& t,
        const std::vector<double>& f,
        int first,
        int end,
        const Params& p) {
    double sums[2] = {0.0, 0.0};
    int counts[2] = {0, 0};
    for (int i = first; i < end; ++i) {
        if (f[static_cast<std::size_t>(i) * kChannels + kKick] < p.kickMin) {
            continue;
        }
        double rise = 0.0;
        for (const int k : {kMid, kHigh}) {
            const Waveform::Span after = w.span(t[i] + kBackbeatAfterFrom, t[i] + kBackbeatAfterTo);
            const Waveform::Span before = w.span(t[i] + kBackbeatBeforeFrom, t[i] + kBackbeatBeforeTo);
            if (!after.empty() && !before.empty()) {
                rise += w.mean(k, after) - w.mean(k, before);
            }
        }
        sums[i % 2] += std::max(0.0, rise);
        counts[i % 2]++;
    }
    if (std::min(counts[0], counts[1]) < kBackbeatMinBeats) {
        return 0.0;
    }
    const double even = sums[0] / counts[0];
    const double odd = sums[1] / counts[1];
    return (odd - even) / (odd + even + 1e-9);
}

/// Per position r = beat index mod 4: how much stronger the kick is there than
/// on average. All zero if a position has too few beats.
void kickAccent(const std::vector<double>& f, int first, int end, const Params& p, double* out) {
    double sums[4] = {0.0, 0.0, 0.0, 0.0};
    int counts[4] = {0, 0, 0, 0};
    for (int i = first; i < end; ++i) {
        const double kick = f[static_cast<std::size_t>(i) * kChannels + kKick];
        if (kick >= p.kickMin) {
            sums[i % 4] += kick;
            counts[i % 4]++;
        }
    }
    for (int r = 0; r < 4; ++r) {
        out[r] = 0.0;
    }
    if (*std::min_element(counts, counts + 4) < kAccentMinBeats) {
        return;
    }
    const double sumOfSums = sums[0] + sums[1] + sums[2] + sums[3];
    const int sumOfCounts = counts[0] + counts[1] + counts[2] + counts[3];
    const double mean = sumOfSums / sumOfCounts;
    for (int r = 0; r < 4; ++r) {
        out[r] = sums[r] / counts[r] / mean - 1.0;
    }
}

struct Phase {
    int bar;   // beat index mod 4 that starts bars
    int p16;   // mod 16
    int p32;   // mod 32
    double margin4;
    double margin16;
};

/// Index of the highest score (the lowest index wins a tie) and its margin over
/// the second.
int bestOf(const double* scores, int count, double* pMargin) {
    int best = 0;
    for (int i = 1; i < count; ++i) {
        if (scores[i] > scores[best]) {
            best = i;
        }
    }
    double second = 0.0;
    bool hasSecond = false;
    for (int i = 0; i < count; ++i) {
        if (i != best && (!hasSecond || scores[i] > second)) {
            second = scores[i];
            hasSecond = true;
        }
    }
    *pMargin = scores[best] - second;
    return best;
}

/// Beat index mod 4 / 16 / 32 that starts bars and phrases, with the winning margins.
Phase phrasePhase(const std::vector<ChangePoint>& points,
        int first,
        double bb,
        const double* accent,
        const Params& p) {
    double v32[32] = {};
    for (const ChangePoint& point : points) {
        v32[point.beat % 32] += point.weight;
    }
    double v16[16];
    for (int i = 0; i < 16; ++i) {
        v16[i] = v32[i] + v32[i + 16];
    }
    double v4[4];
    for (int r = 0; r < 4; ++r) {
        v4[r] = v16[r] + v16[r + 4] + v16[r + 8] + v16[r + 12];
    }
    double total = 0.0;
    for (int r = 0; r < 4; ++r) {
        total += v4[r];
    }

    Phase phase{};
    double score4[4];
    for (int r = 0; r < 4; ++r) {
        double s = total > 0 ? v4[r] / total : 0.0;            // changes land on the one
        s += p.wBackbeat * bb * (r % 2 == 0 ? 0.5 : -0.5);     // claps on 2 and 4
        s += p.wAccent * accent[r];                            // the one carries the kick
        s += r == first % 4 ? p.wStart4 : 0.0;
        score4[r] = s;
    }
    const int r = bestOf(score4, 4, &phase.margin4);
    phase.bar = r;

    const double inside = v4[r];
    double score16[4];
    for (int k = 0; k < 4; ++k) {
        score16[k] = (inside > 0 ? v16[r + 4 * k] / inside : 0.0) +
                (r + 4 * k == first % 16 ? p.wStart16 : 0.0);
    }
    phase.p16 = r + 4 * bestOf(score16, 4, &phase.margin16);

    const double both = v16[phase.p16];
    double score32[2];
    for (int k = 0; k < 2; ++k) {
        score32[k] = (both > 0 ? v32[phase.p16 + 16 * k] / both : 0.5) +
                (phase.p16 + 16 * k == first % 32 ? p.wStart16 / 2 : 0.0);
    }
    double margin32;
    phase.p32 = phase.p16 + 16 * bestOf(score32, 2, &margin32);
    return phase;
}

/// Which bars are 'full'. They lie between the first and the last pair of strict
/// bars. Inside, two bars without kick/bass open a break and two bars with it at
/// full level close it, so a one-bar drop-out is a fill and a half-hearted return
/// stays part of the break.
std::vector<char> fullBars(const std::vector<char>& present,
        const std::vector<char>& bass,
        const std::vector<char>& strict) {
    const int n = static_cast<int>(strict.size());
    std::vector<char> full(n, 0);
    int firstPair = -1;
    int lastPair = -1;
    for (int j = 0; j + 1 < n; ++j) {
        if (strict[j] && strict[j + 1]) {
            if (firstPair < 0) {
                firstPair = j;
            }
            lastPair = j;
        }
    }
    if (firstPair < 0) {
        return full;
    }
    bool state = true;
    int stop = lastPair + 2;
    while (stop < n && strict[stop]) {
        ++stop;
    }
    for (int j = firstPair; j < stop; ++j) {
        const int next = std::min(j + 1, stop - 1);
        if (state && !present[j] && !present[next]) {
            state = false;
        } else if (!state && bass[j] && bass[next]) {
            state = true;
        }
        full[j] = state;
    }
    return full;
}

/// Split off the rising bars at the end of an intro or break that leads into a
/// full part.
std::vector<Section> addBuilds(const std::vector<Section>& sections,
        const std::vector<double>& upper,
        int firstBarStart,
        const Params& p) {
    std::vector<Section> out;
    const int bars = static_cast<int>(upper.size());
    for (std::size_t k = 0; k < sections.size(); ++k) {
        const int a = sections[k].start;
        const int b = sections[k].end;
        const Label label = sections[k].label;
        int build = -1;
        bool hasBuild = false;
        if ((label == Label::Intro || label == Label::Break) && k + 1 < sections.size() &&
                sections[k + 1].label == Label::Full) {
            const int ja = std::max(0, fdiv(a - firstBarStart + 2, 4));
            const int jb = std::min(bars, fdiv(b - firstBarStart + 2, 4));
            for (const int len : kBuildBars) { // never more than half of the intro or break
                if (jb - ja >= 2 * len) {
                    double early = 0.0;
                    for (int j = jb - len; j < jb - len / 2; ++j) {
                        early += upper[j];
                    }
                    early /= len / 2;
                    double late = 0.0;
                    for (int j = jb - len / 2; j < jb; ++j) {
                        late += upper[j];
                    }
                    late /= len / 2;
                    if (late - early >= p.buildRise) {
                        build = std::max(a, b - 4 * len);
                        hasBuild = true;
                        break;
                    }
                }
            }
        }
        if (!hasBuild) {
            out.push_back({a, b, label});
        } else {
            if (build > a) {
                out.push_back({a, build, label});
            }
            out.push_back({build, b, Label::Build});
        }
    }
    return out;
}

} // namespace

const char* AutoMixStructure::labelName(Label label) {
    switch (label) {
    case Label::Intro:
        return "intro";
    case Label::Full:
        return "full";
    case Label::Break:
        return "break";
    case Label::Build:
        return "build";
    case Label::Outro:
        return "outro";
    }
    return "";
}

AutoMixStructure::Result AutoMixStructure::analyze(const std::vector<double>& beats,
        const std::uint8_t* bands,
        std::size_t frames,
        double framesPerSecond) const {
    const Params& p = m_params;
    Result result;
    const int n = static_cast<int>(beats.size());
    if (n < kMinBeats || bands == nullptr || frames == 0 || !(framesPerSecond > 0)) {
        return result;
    }
    const Waveform w{bands, static_cast<std::int64_t>(frames), framesPerSecond};

    // 0. Put the grid on the kick: one shift for the whole grid (indices do not change)
    std::vector<double> t(beats);
    const double shift = gridShift(t, w, p);
    for (double& x : t) {
        x += shift;
    }

    // 1. Five channels per beat, 2. normalised to the track's own levels
    std::vector<double> f = beatFeatures(t, w, p);
    int first = 0;
    int end = 0;
    bool hasKick = false;
    if (!normalise(&f, p, &first, &end, &hasKick) || end - first < kMinAudibleBeats) {
        return result;
    }

    // 3. Change points, 4. cues for the bar phase, 5. phrase offset
    const std::vector<ChangePoint> points = changePoints(changeCurve(f, first, end, p), first, end, p);
    const double bb = backbeat(w, t, f, first, end, p);
    double accent[4];
    kickAccent(f, first, end, p, accent);
    const Phase phase = phrasePhase(points, first, bb, accent, p);
    const int r = phase.bar;
    const int p16 = phase.p16;

    // 6. Bars: they start at r + 4k, the first one holds the first audible beat
    std::vector<int> starts;
    for (int b = r + 4 * fdiv(first - r, 4); b < end; b += 4) {
        if (b + 2 <= end) {
            starts.push_back(b);
        }
    }
    const int bars = static_cast<int>(starts.size());
    std::vector<double> level(static_cast<std::size_t>(bars) * kChannels);
    std::vector<double> upper(bars);
    std::vector<char> present(bars);
    std::vector<char> bass(bars);
    std::vector<char> strict(bars);
    for (int j = 0; j < bars; ++j) {
        double* v = &level[static_cast<std::size_t>(j) * kChannels];
        meanRows(f, std::max(starts[j], first), std::min(starts[j] + 4, end), v);
        upper[j] = (v[kMid] + v[kHigh]) / 2;
        present[j] = v[kKick] >= p.kickMin && v[kLow] >= p.lowMin && (v[kKick] + v[kLow]) / 2 >= p.kickOn;
        bass[j] = present[j] && v[kLow] >= p.fullLow;
        strict[j] = bass[j] && upper[j] >= p.fullUpper;
    }
    const std::vector<char> full = fullBars(present, bass, strict);

    // 7. Sections, with boundaries one bar off a phrase line moved onto it
    const auto snap = [&](int j) {
        if (j <= 0) {
            return first;
        }
        if (j >= bars) {
            return end;
        }
        const int line = p16 + 16 * fdiv(starts[j] - p16 + 8, 16);
        return std::abs(line - starts[j]) <= 4 && first < line && line < end ? line : starts[j];
    };
    struct Range {
        int start;
        int end;
    };
    std::vector<Range> fulls;
    for (int j = 0; j < bars;) {
        int e = j;
        while (e < bars && full[e] == full[j]) {
            ++e;
        }
        if (full[j] && snap(e) > snap(j)) {
            if (!fulls.empty() && snap(j) <= fulls.back().end) {
                fulls.back().end = snap(e);
            } else {
                fulls.push_back({snap(j), snap(e)});
            }
        }
        j = e;
    }
    std::vector<Section> sections;
    int pos = first;
    for (const Range& range : fulls) {
        if (range.start > pos) {
            sections.push_back({pos, range.start, sections.empty() ? Label::Intro : Label::Break});
        }
        sections.push_back({range.start, range.end, Label::Full});
        pos = range.end;
    }
    if (!fulls.empty() && pos < end) { // no full part at all: no sections, the caller falls back
        sections.push_back({pos, end, Label::Outro});
    }
    sections = addBuilds(sections, upper, starts[0], p);

    // 8. Mix points, both on phrase lines
    int mixIn = -1;
    int mixOut = -1;
    if (!fulls.empty()) {
        const auto lineBefore = [&](int b) {
            return p16 + 16 * fdiv(b - p16, 16);
        };
        mixIn = p16 + 16 * fdiv(fulls.front().start - p16 + 8, 16); // nearest line, a tie goes later
        if (mixIn < first - 3) {
            mixIn += 16;
        }
        mixOut = p16 + 16 * fdiv(fulls.back().end - p16 + 7, 16); // nearest line, a tie goes earlier
        if (end - mixOut < p.mixBeats || mixOut <= mixIn) {         // outro too short for the transition
            mixOut = lineBefore(end - p.mixBeats);
        }
        if (mixOut <= mixIn) {
            mixOut = -1;
        }
    }

    // 9. Confidence
    const double phraseConfidence = 0.6 * std::min(1.0, phase.margin4 / p.marginScale) +
            0.4 * std::min(1.0, phase.margin16 / p.marginScale);
    double structureConfidence = 0.0;
    double insideSum = 0.0;
    double outsideSum = 0.0;
    int insideCount = 0;
    int outsideCount = 0;
    for (int j = 0; j < bars; ++j) {
        const double* v = &level[static_cast<std::size_t>(j) * kChannels];
        const double energy = (v[kKick] + v[kLow] + upper[j]) / 3;
        if (full[j]) {
            insideSum += energy;
            insideCount++;
        } else {
            outsideSum += energy;
            outsideCount++;
        }
    }
    if (insideCount > 0 && outsideCount > 0) {
        const double contrast = insideSum / insideCount - outsideSum / outsideCount;
        structureConfidence = std::min(1.0, std::max(0.0, (contrast - p.contrastFloor) / p.contrastSpan));
        if (!hasKick) {
            structureConfidence *= 0.5;
        }
    }

    result.phrase16 = p16;
    result.phrase32 = phase.p32;
    result.sections = std::move(sections);
    result.mixIn = mixIn;
    result.mixOut = mixOut;
    result.phraseConfidence = phraseConfidence;
    result.structureConfidence = structureConfidence;
    result.confidence = std::min(phraseConfidence, structureConfidence);
    result.first = first;
    result.end = end;
    result.hasKick = hasKick;
    return result;
}

} // namespace qml
} // namespace mixxx
