#include "OfflineTranscriber.h"
#include "Yin.h"
#include <array>
#include <cstdint>
#include <limits>

namespace hb
{
namespace
{
    struct Candidate { float midi; float prob; };

    constexpr int maxCandidates = 8;
    constexpr int binsPerSemitone = 5;     // 20 Cent
    constexpr int maxJumpBins = 12;        // pro 5-ms-Schritt höchstens ±2,4 Halbtöne
    constexpr float yinTrust = 0.5f;       // wie pYIN

    struct Frame
    {
        std::array<Candidate, maxCandidates> candidates {};
        int numCandidates = 0;
        float levelDb = -140.0f;
    };

    /** Beta(2, 18)-Verteilung über die YIN-Schwellen 0,01 ... 1 (pYIN). */
    std::array<float, 100> thresholdWeights()
    {
        std::array<float, 100> w {};
        double sum = 0.0;

        for (int i = 0; i < 100; ++i)
        {
            const double t = 0.01 * (i + 1);
            const double pdf = t * std::pow (1.0 - t, 17.0);   // t^(a-1) (1-t)^(b-1)
            w[(size_t) i] = (float) pdf;
            sum += pdf;
        }

        for (auto& v : w)
            v = (float) (v / sum);

        return w;
    }

    float median (std::vector<float> v)
    {
        if (v.empty())
            return 0.0f;

        const auto mid = v.begin() + (std::ptrdiff_t) (v.size() / 2);
        std::nth_element (v.begin(), mid, v.end());
        return *mid;
    }
}

TranscribeResult transcribe (const float* audio, int numSamples, double sampleRate, const TranscribeSettings& s,
                             const std::function<bool (float)>& progress)
{
    TranscribeResult result;

    if (audio == nullptr || numSamples <= 0 || sampleRate <= 0.0)
        return result;

    const auto report = [&progress, &result] (float p)
    {
        if (progress && ! progress (p))
            result.cancelled = true;
        return ! result.cancelled;
    };

    //==========================================================================
    // 1. Vorfiltern ohne Phasenversatz, herunterrechnen
    const int factor = std::max (1, (int) std::lround (sampleRate / Decimator::targetRate));
    const double outRate = sampleRate / factor;

    std::vector<float> filtered (audio, audio + numSamples);
    {
        const double cutoff = std::min (0.36 * outRate, 0.45 * sampleRate);
        Biquad chain[3] = { Biquad::lowpass (sampleRate, cutoff, 0.5412), Biquad::lowpass (sampleRate, cutoff, 1.3066),
                            Biquad::highpass (sampleRate, 45.0, 0.7071) };

        for (auto& f : chain)
        {
            f.reset();
            for (auto& v : filtered) v = f.process (v);
            f.reset();
            for (auto it = filtered.rbegin(); it != filtered.rend(); ++it) *it = f.process (*it);
        }
    }

    std::vector<float> x ((size_t) (numSamples + factor - 1) / (size_t) factor);
    for (size_t k = 0; k < x.size(); ++k)
        x[k] = filtered[k * (size_t) factor];

    filtered = {};

    //==========================================================================
    // 2. YIN-Kandidaten mit Wahrscheinlichkeiten
    const int hop = std::max (1, (int) std::lround (outRate * 0.005));
    const double hopSeconds = hop / outRate;
    const int maxLag = (int) std::ceil (outRate / s.minFrequency) + 1;
    const int window = maxLag;
    const int span = window + maxLag;
    const int minLag = std::max (2, (int) std::floor (outRate / s.maxFrequency));
    const int numFrames = (int) x.size() / hop + 1;

    const auto weights = thresholdWeights();
    std::vector<Frame> frames ((size_t) numFrames);
    std::vector<float> segment ((size_t) span), d ((size_t) maxLag + 2);
    std::vector<int> troughs;

    for (int k = 0; k < numFrames; ++k)
    {
        if (k % 256 == 0 && ! report (0.6f * (float) k / (float) numFrames))
            return result;

        auto& frame = frames[(size_t) k];
        const int center = k * hop;
        const int start = center - span / 2;

        for (int j = 0; j < span; ++j)
        {
            const int idx = start + j;
            segment[(size_t) j] = (idx >= 0 && idx < (int) x.size()) ? x[(size_t) idx] : 0.0f;
        }

        double energy = 0.0;
        for (int j = span / 2 - window / 2; j < span / 2 + window / 2; ++j)
            energy += (double) segment[(size_t) j] * segment[(size_t) j];

        frame.levelDb = gainToDb ((float) std::sqrt (energy / std::max (1, window)));

        if (frame.levelDb < s.gateDb)
            continue;

        yin::cmndf (segment.data(), window, maxLag, d.data());

        troughs.clear();
        int globalMin = minLag;
        for (int tau = minLag; tau < maxLag; ++tau)
        {
            if (d[(size_t) tau] < d[(size_t) globalMin])
                globalMin = tau;

            if (d[(size_t) tau] < 1.0f && d[(size_t) tau] <= d[(size_t) tau - 1] && d[(size_t) tau] <= d[(size_t) tau + 1])
                troughs.push_back (tau);
        }

        // ganz ohne Periodizität (Rauschen, Konsonanten): stimmlos
        if (troughs.empty() || d[(size_t) globalMin] > 0.45f)
            continue;

        std::array<float, 64> probs {};
        const int numTroughs = std::min ((int) troughs.size(), 64);

        for (int i = 0; i < 100; ++i)
        {
            const float threshold = 0.01f * (float) (i + 1);
            bool found = false;

            for (int t = 0; t < numTroughs; ++t)
            {
                if (d[(size_t) troughs[(size_t) t]] < threshold)
                {
                    probs[(size_t) t] += weights[(size_t) i];
                    found = true;
                    break;
                }
            }

            if (! found)
                for (int t = 0; t < numTroughs; ++t)
                    if (troughs[(size_t) t] == globalMin)
                        probs[(size_t) t] += weights[(size_t) i] * 0.01f;
        }

        for (int t = 0; t < numTroughs && frame.numCandidates < maxCandidates; ++t)
        {
            if (probs[(size_t) t] <= 1.0e-4f)
                continue;

            const float tau = yin::refine (d.data(), troughs[(size_t) t], maxLag);
            const float midi = frequencyToMidi ((float) (outRate / tau));
            frame.candidates[(size_t) frame.numCandidates++] = { midi, probs[(size_t) t] };
        }
    }

    //==========================================================================
    // 3. HMM + Viterbi
    const int lowMidi = (int) std::floor (frequencyToMidi (s.minFrequency));
    const int highMidi = (int) std::ceil (frequencyToMidi (s.maxFrequency));
    const int nBins = (highMidi - lowMidi) * binsPerSemitone + 1;
    const int nStates = 2 * nBins;   // 0 .. nBins-1 stimmhaft, nBins .. 2nBins-1 stimmlos

    const auto binOf = [lowMidi, nBins] (float midi)
    {
        return std::clamp ((int) std::lround ((midi - (float) lowMidi) * binsPerSemitone), 0, nBins - 1);
    };

    std::array<float, 2 * maxJumpBins + 1> logTransition {};
    {
        double sum = 0.0;
        for (int dlt = -maxJumpBins; dlt <= maxJumpBins; ++dlt)
            sum += maxJumpBins + 1 - std::abs (dlt);
        for (int dlt = -maxJumpBins; dlt <= maxJumpBins; ++dlt)
            logTransition[(size_t) (dlt + maxJumpBins)] = (float) std::log ((maxJumpBins + 1 - std::abs (dlt)) / sum);
    }

    const float logStay = std::log (0.99f), logSwitch = std::log (0.01f);
    constexpr float minusInf = -1.0e30f;

    std::vector<float> obs ((size_t) nStates), prev ((size_t) nStates), cur ((size_t) nStates);
    std::vector<float> bestFrom[2] = { std::vector<float> ((size_t) nBins), std::vector<float> ((size_t) nBins) };
    std::vector<int> argFrom[2] = { std::vector<int> ((size_t) nBins), std::vector<int> ((size_t) nBins) };
    std::vector<std::uint16_t> back ((size_t) numFrames * (size_t) nStates);

    const auto computeObs = [&] (const Frame& f)
    {
        std::fill (obs.begin(), obs.end(), 0.0f);
        float pitched = 0.0f;

        for (int c = 0; c < f.numCandidates; ++c)
        {
            obs[(size_t) binOf (f.candidates[(size_t) c].midi)] += f.candidates[(size_t) c].prob;
            pitched += f.candidates[(size_t) c].prob;
        }

        const float reallyPitched = yinTrust * pitched;
        const float scale = pitched > 0.0f ? reallyPitched / pitched : 0.0f;
        const float unvoiced = (1.0f - reallyPitched) / (float) nBins;

        for (int b = 0; b < nBins; ++b)
        {
            obs[(size_t) b] = std::log (std::max (obs[(size_t) b] * scale, 1.0e-12f));
            obs[(size_t) (b + nBins)] = std::log (std::max (unvoiced, 1.0e-12f));
        }
    };

    computeObs (frames[0]);
    for (int st = 0; st < nStates; ++st)
        prev[(size_t) st] = obs[(size_t) st] - std::log ((float) nStates);

    for (int t = 1; t < numFrames; ++t)
    {
        if (t % 512 == 0 && ! report (0.6f + 0.35f * (float) t / (float) numFrames))
            return result;

        computeObs (frames[(size_t) t]);

        // bestes Vorgänger-Bin je Ziel-Bin, getrennt nach stimmhaft/stimmlos
        for (int v = 0; v < 2; ++v)
        {
            const float* p = prev.data() + v * nBins;
            for (int b = 0; b < nBins; ++b)
            {
                float best = minusInf;
                int arg = b;
                const int lo = std::max (0, b - maxJumpBins), hi = std::min (nBins - 1, b + maxJumpBins);

                for (int src = lo; src <= hi; ++src)
                {
                    const float value = p[src] + logTransition[(size_t) (b - src + maxJumpBins)];
                    if (value > best) { best = value; arg = src; }
                }

                bestFrom[v][(size_t) b] = best;
                argFrom[v][(size_t) b] = arg + v * nBins;
            }
        }

        auto* bp = back.data() + (size_t) t * (size_t) nStates;
        float maxValue = minusInf;

        for (int v = 0; v < 2; ++v)
        {
            for (int b = 0; b < nBins; ++b)
            {
                const float same = bestFrom[v][(size_t) b] + logStay;
                const float other = bestFrom[1 - v][(size_t) b] + logSwitch;
                const int st = b + v * nBins;

                if (same >= other)
                {
                    cur[(size_t) st] = same + obs[(size_t) st];
                    bp[st] = (std::uint16_t) argFrom[v][(size_t) b];
                }
                else
                {
                    cur[(size_t) st] = other + obs[(size_t) st];
                    bp[st] = (std::uint16_t) argFrom[1 - v][(size_t) b];
                }

                maxValue = std::max (maxValue, cur[(size_t) st]);
            }
        }

        // normieren gegen Unterlauf
        for (int st = 0; st < nStates; ++st)
            prev[(size_t) st] = cur[(size_t) st] - maxValue;
    }

    std::vector<int> path ((size_t) numFrames);
    path.back() = (int) (std::max_element (prev.begin(), prev.end()) - prev.begin());
    for (int t = numFrames - 1; t > 0; --t)
        path[(size_t) t - 1] = back[(size_t) t * (size_t) nStates + (size_t) path[(size_t) t]];

    back = {};

    //==========================================================================
    // Tonhöhenkurve (fein: exakter Kandidat statt Rasterwert)
    std::vector<float> midi ((size_t) numFrames, -1.0f);
    std::vector<float> level ((size_t) numFrames);

    for (int t = 0; t < numFrames; ++t)
    {
        const auto& f = frames[(size_t) t];
        level[(size_t) t] = f.levelDb;

        if (path[(size_t) t] >= nBins || f.numCandidates == 0)
            continue;

        const float binMidi = (float) lowMidi + (float) path[(size_t) t] / binsPerSemitone;
        float best = binMidi, bestDistance = 0.3f;

        for (int c = 0; c < f.numCandidates; ++c)
        {
            const float distance = std::abs (f.candidates[(size_t) c].midi - binMidi);
            if (distance < bestDistance) { best = f.candidates[(size_t) c].midi; bestDistance = distance; }
        }

        midi[(size_t) t] = best;
    }

    frames = {};

    for (int t = 0; t < numFrames; ++t)
        result.curve.push_back ({ t * hopSeconds, midi[(size_t) t], level[(size_t) t] });

    //==========================================================================
    // 4. Stimmungsausgleich (Kreismittel der Abweichungen vom Halbton)
    float tuning = 0.0f;
    {
        double sumC = 0.0, sumS = 0.0;
        int n = 0;

        for (auto m : midi)
        {
            if (m < 0.0f) continue;
            const double angle = 2.0 * 3.14159265358979323846 * (m - std::round (m));
            sumC += std::cos (angle);
            sumS += std::sin (angle);
            ++n;
        }

        if (n > 0 && s.compensateTuning && std::sqrt (sumC * sumC + sumS * sumS) / n > 0.25)
            tuning = (float) (std::atan2 (sumS, sumC) / (2.0 * 3.14159265358979323846));
    }

    result.tuningCents = tuning * 100.0f;

    //==========================================================================
    // 5. Segmentierung
    std::vector<float> m ((size_t) numFrames, -1.0f);
    for (int t = 0; t < numFrames; ++t)
        if (midi[(size_t) t] >= 0.0f)
            m[(size_t) t] = midi[(size_t) t] - tuning;

    // kurze Aussetzer (bis 10 ms) überbrücken, wenn die Tonhöhe drumherum gleich bleibt
    for (int t = 1; t < numFrames; ++t)
    {
        if (m[(size_t) t] >= 0.0f || m[(size_t) t - 1] < 0.0f)
            continue;

        int end = t;
        while (end < numFrames && m[(size_t) end] < 0.0f && end - t < 3)
            ++end;

        if (end < numFrames && end - t <= 2 && m[(size_t) end] >= 0.0f
            && std::abs (m[(size_t) end] - m[(size_t) t - 1]) < 1.0f)
            for (int k = t; k < end; ++k)
                m[(size_t) k] = m[(size_t) t - 1] + (m[(size_t) end] - m[(size_t) t - 1]) * (float) (k - t + 1) / (float) (end - t + 1);
    }

    const int minFrames = std::max (2, (int) std::lround (s.minNoteSeconds / hopSeconds));

    // Pegel leicht geglättet (für Silbentrennung)
    std::vector<float> env ((size_t) numFrames);
    for (int t = 0; t < numFrames; ++t)
    {
        float sum = 0.0f;
        int n = 0;
        for (int k = std::max (0, t - 1); k <= std::min (numFrames - 1, t + 1); ++k) { sum += level[(size_t) k]; ++n; }
        env[(size_t) t] = sum / (float) n;
    }

    struct Segment { int pitch; int start, end; };   // end exklusiv

    for (int a = 0; a < numFrames;)
    {
        if (m[(size_t) a] < 0.0f) { ++a; continue; }

        int b = a;
        while (b < numFrames && m[(size_t) b] >= 0.0f)
            ++b;

        if (b - a >= minFrames)
        {
            // Median-Glättung innerhalb des stimmhaften Abschnitts
            std::vector<float> sm ((size_t) (b - a));
            for (int t = a; t < b; ++t)
            {
                float w[5];
                int n = 0;
                for (int k = std::max (a, t - 2); k <= std::min (b - 1, t + 2); ++k)
                    w[n++] = m[(size_t) k];
                std::sort (w, w + n);
                sm[(size_t) (t - a)] = w[n / 2];
            }

            // Halbtöne mit Hysterese
            std::vector<Segment> segs;
            int current = (int) std::lround (median (std::vector<float> (sm.begin(), sm.begin() + std::min ((int) sm.size(), minFrames))));

            for (int t = a; t < b; ++t)
            {
                const float v = sm[(size_t) (t - a)];
                if (std::abs (v - (float) current) > 0.7f)
                    current = (int) std::lround (v);

                if (segs.empty() || segs.back().pitch != current)
                    segs.push_back ({ current, t, t + 1 });
                else
                    segs.back().end = t + 1;
            }

            // kurze Stücke (Glides, Vibrato-Spitzen) der passendsten Nachbarnote zuschlagen
            for (;;)
            {
                int shortest = -1;
                for (int i = 0; i < (int) segs.size(); ++i)
                    if (segs[(size_t) i].end - segs[(size_t) i].start < minFrames
                        && (shortest < 0 || segs[(size_t) i].end - segs[(size_t) i].start
                                                < segs[(size_t) shortest].end - segs[(size_t) shortest].start))
                        shortest = i;

                if (shortest < 0 || segs.size() < 2)
                    break;

                const auto& sh = segs[(size_t) shortest];
                int target;

                if (shortest == 0)                              target = 1;
                else if (shortest == (int) segs.size() - 1)     target = shortest - 1;
                else
                {
                    const auto& l = segs[(size_t) shortest - 1];
                    const auto& r = segs[(size_t) shortest + 1];
                    const int dl = std::abs (l.pitch - sh.pitch), dr = std::abs (r.pitch - sh.pitch);
                    target = dl < dr ? shortest - 1
                           : dr < dl ? shortest + 1
                           : (l.end - l.start >= r.end - r.start ? shortest - 1 : shortest + 1);
                }

                auto& tg = segs[(size_t) target];
                tg.start = std::min (tg.start, sh.start);
                tg.end = std::max (tg.end, sh.end);
                segs.erase (segs.begin() + shortest);

                // gleiche Nachbarn verschmelzen
                for (size_t i = 1; i < segs.size();)
                {
                    if (segs[i].pitch == segs[i - 1].pitch)
                    {
                        segs[i - 1].end = segs[i].end;
                        segs.erase (segs.begin() + (std::ptrdiff_t) i);
                    }
                    else ++i;
                }
            }

            // neue Silbe auf gleicher Tonhöhe: deutlicher Pegel-Einbruch in der Note
            std::vector<Segment> split;
            for (const auto& sg : segs)
            {
                int begin = sg.start;
                float peakBefore = env[(size_t) begin];

                for (int t = sg.start + 1; t < sg.end - minFrames; ++t)
                {
                    peakBefore = std::max (peakBefore, env[(size_t) t - 1]);

                    if (t - begin < minFrames || env[(size_t) t] > env[(size_t) t - 1] || env[(size_t) t] > env[(size_t) t + 1])
                        continue;

                    float peakAfter = env[(size_t) t];
                    for (int k = t; k < std::min (sg.end, t + 30); ++k)
                        peakAfter = std::max (peakAfter, env[(size_t) k]);

                    if (peakBefore - env[(size_t) t] > s.splitDb && peakAfter - env[(size_t) t] > s.splitDb)
                    {
                        split.push_back ({ sg.pitch, begin, t });
                        begin = t;
                        peakBefore = env[(size_t) t];
                    }
                }

                split.push_back ({ sg.pitch, begin, sg.end });
            }

            for (const auto& sg : split)
            {
                if (sg.end - sg.start < minFrames)
                    continue;

                std::vector<float> values (m.begin() + sg.start, m.begin() + sg.end);
                float peak = -140.0f;
                for (int t = sg.start; t < sg.end; ++t)
                    peak = std::max (peak, level[(size_t) t]);

                TimedNote note;
                note.pitch = std::clamp ((int) std::lround (median (values)), 0, 127);
                note.start = std::max (0.0, (sg.start - 0.5) * hopSeconds);
                note.end = (sg.end - 0.5) * hopSeconds;
                note.velocity = std::clamp ((int) std::lround (30.0f + 97.0f * std::clamp ((peak - s.gateDb) / 45.0f, 0.0f, 1.0f)), 1, 127);
                result.notes.push_back (note);
            }
        }

        a = b;
    }

    std::sort (result.notes.begin(), result.notes.end(), [] (const auto& l, const auto& r) { return l.start < r.start; });
    report (1.0f);
    return result;
}
}
