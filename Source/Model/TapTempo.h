#pragma once

/*
    Tap-Tempo: aus getippten Schlägen das Tempo erkennen.

    - ab dem zweiten Tipp gibt es ein Tempo
    - Pause länger als 2 s = neu anfangen
    - die letzten 8 Abstände zählen; Ausreißer (mehr als 30 % vom Median weg) werden ignoriert
    - ein Doppeltipp (weniger als halber Abstand) wird verworfen, ein verpatzter Tipp verdirbt das Tempo also nicht
    - Ergebnis auf 0,1 BPM gerundet, 30 ... 300 BPM
*/

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace hb
{
class TapTempo
{
public:
    static constexpr double resetSeconds = 2.0, minBpm = 30.0, maxBpm = 300.0;
    static constexpr size_t maxIntervals = 8;

    /** Ein Tipp zur Zeit 'seconds' (beliebiger, steigender Zeitbezug). Liefert das erkannte Tempo, sobald es eins gibt. */
    std::optional<double> tap (double seconds)
    {
        if (lastTap.has_value())
        {
            const double gap = seconds - *lastTap;
            if (gap <= 0.0 || gap > resetSeconds)
                intervals.clear();
            else if (! intervals.empty() && gap < 0.5 * median())
                return current();   // Doppeltipp: viel zu früh -> ignorieren, der nächste Abstand zählt vom letzten guten Tipp
            else
            {
                intervals.push_back (gap);
                if (intervals.size() > maxIntervals)
                    intervals.erase (intervals.begin());
            }
        }

        lastTap = seconds;
        return current();
    }

    /** Erkanntes Tempo (ohne neuen Tipp). */
    std::optional<double> current() const
    {
        if (intervals.empty())
            return std::nullopt;

        const double median = this->median();

        double sum = 0.0;
        int count = 0;
        for (double i : intervals)
        {
            if (std::abs (i - median) <= median * 0.3)
            {
                sum += i;
                ++count;
            }
        }

        const double interval = count > 0 ? sum / count : median;
        const double bpm = std::clamp (60.0 / interval, minBpm, maxBpm);
        return std::round (bpm * 10.0) / 10.0;
    }

    int getNumTaps() const noexcept { return lastTap.has_value() ? (int) intervals.size() + 1 : 0; }

    void reset()
    {
        intervals.clear();
        lastTap.reset();
    }

private:
    double median() const
    {
        auto sorted = intervals;
        std::sort (sorted.begin(), sorted.end());
        return sorted[sorted.size() / 2];
    }

    std::vector<double> intervals;
    std::optional<double> lastTap;
};
}
