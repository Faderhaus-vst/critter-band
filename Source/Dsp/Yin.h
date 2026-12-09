#pragma once

/*
    Gemeinsame Bausteine der Tonhöhenerkennung (live und offline):

      - Biquad-Filter (Tiefpass gegen Aliasing, Hochpass gegen Rumpeln)
      - Herunterrechnen auf ca. 16 kHz (die Grundtöne einer Stimme liegen unter 1,5 kHz)
      - YIN: kumulierte normierte Differenzfunktion (de Cheveigné & Kawahara 2002)
*/

#include <cmath>
#include <vector>
#include <algorithm>

namespace hb
{
inline float frequencyToMidi (float hz)   { return 69.0f + 12.0f * std::log2 (hz / 440.0f); }
inline float midiToFrequency (float midi) { return 440.0f * std::pow (2.0f, (midi - 69.0f) / 12.0f); }

inline float gainToDb (float g)           { return g > 1.0e-7f ? 20.0f * std::log10 (g) : -140.0f; }

//==============================================================================
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;

    void reset() noexcept { z1 = z2 = 0; }

    inline float process (float x) noexcept
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return (float) y;
    }

    static Biquad lowpass (double sampleRate, double frequency, double q)
    {
        const double w = 2.0 * 3.14159265358979323846 * frequency / sampleRate;
        const double alpha = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + alpha;
        Biquad f;
        f.b0 = (1.0 - c) * 0.5 / a0;
        f.b1 = (1.0 - c) / a0;
        f.b2 = f.b0;
        f.a1 = -2.0 * c / a0;
        f.a2 = (1.0 - alpha) / a0;
        return f;
    }

    static Biquad highpass (double sampleRate, double frequency, double q)
    {
        const double w = 2.0 * 3.14159265358979323846 * frequency / sampleRate;
        const double alpha = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1.0 + alpha;
        Biquad f;
        f.b0 = (1.0 + c) * 0.5 / a0;
        f.b1 = -(1.0 + c) / a0;
        f.b2 = f.b0;
        f.a1 = -2.0 * c / a0;
        f.a2 = (1.0 - alpha) / a0;
        return f;
    }
};

//==============================================================================
/** Vorfilter + Dezimierung auf ca. 16 kHz (Faktor ganzzahlig). */
class Decimator
{
public:
    static constexpr double targetRate = 16000.0;

    void prepare (double sampleRate)
    {
        factor = std::max (1, (int) std::lround (sampleRate / targetRate));
        outputRate = sampleRate / factor;

        // 4. Ordnung Butterworth (2 x Biquad) unter der neuen Nyquist-Grenze, dazu 2. Ordnung Hochpass
        const double cutoff = std::min (0.36 * outputRate, 0.45 * sampleRate);
        filters[0] = Biquad::lowpass (sampleRate, cutoff, 0.5412);
        filters[1] = Biquad::lowpass (sampleRate, cutoff, 1.3066);
        filters[2] = Biquad::highpass (sampleRate, 45.0, 0.7071);
        reset();
    }

    void reset()
    {
        for (auto& f : filters)
            f.reset();
        phase = 0;
    }

    /** Ein Eingangssample; liefert true, wenn ein Ausgangssample (out) fertig ist. */
    inline bool push (float x, float& out) noexcept
    {
        for (auto& f : filters)
            x = f.process (x);

        if (++phase >= factor)
        {
            phase = 0;
            out = x;
            return true;
        }

        return false;
    }

    int getFactor() const noexcept       { return factor; }
    double getOutputRate() const noexcept { return outputRate; }

private:
    Biquad filters[3];
    int factor = 1, phase = 0;
    double outputRate = targetRate;
};

//==============================================================================
namespace yin
{
    /** Kumulierte normierte Differenzfunktion d'(tau), tau = 0 ... maxLag.
        x muss window + maxLag Samples haben. */
    inline void cmndf (const float* x, int window, int maxLag, float* out)
    {
        out[0] = 1.0f;
        double running = 0.0;

        for (int tau = 1; tau <= maxLag; ++tau)
        {
            float sum = 0.0f;
            const float* a = x;
            const float* b = x + tau;

            for (int j = 0; j < window; ++j)
            {
                const float d = a[j] - b[j];
                sum += d * d;
            }

            running += sum;
            out[tau] = running > 0.0 ? (float) (sum * tau / running) : 1.0f;
        }
    }

    /** Parabolische Interpolation um das Minimum bei tau. */
    inline float refine (const float* d, int tau, int maxLag)
    {
        if (tau <= 0 || tau >= maxLag)
            return (float) tau;

        const float a = d[tau - 1], b = d[tau], c = d[tau + 1];
        const float denom = a - 2.0f * b + c;

        if (std::abs (denom) < 1.0e-9f)
            return (float) tau;

        return (float) tau + 0.5f * (a - c) / denom;
    }

    /** Klassische YIN-Wahl: erstes tau unter der Schwelle (bis ins Minimum hinein), sonst globales Minimum.
        Liefert tau (interpoliert) und den Wert d'(tau). */
    inline float pick (const float* d, int minLag, int maxLag, float threshold, float& value)
    {
        int best = -1;

        for (int tau = minLag; tau < maxLag; ++tau)
        {
            if (d[tau] < threshold)
            {
                while (tau + 1 < maxLag && d[tau + 1] < d[tau])
                    ++tau;
                best = tau;
                break;
            }
        }

        if (best < 0)
        {
            best = minLag;
            for (int tau = minLag + 1; tau < maxLag; ++tau)
                if (d[tau] < d[best])
                    best = tau;
        }

        value = d[best];
        return refine (d, best, maxLag);
    }
}
}
