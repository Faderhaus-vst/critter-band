#pragma once

/* Erzeugte Testsignale: Sinus und gesangsaehnliche Stimme (fuer PitchTest und HostTest). */

#include <juce_core/juce_core.h>
#include <random>
#include <vector>
#include <cmath>

namespace testsignals
{
// Testsignale

struct SungNote
{
    float midi;
    double start, duration;
    float vibratoCents = 0.0f;
    bool legatoFromPrevious = false;   // gleitet vom vorigen Ton (Portamento 40 ms)
    float gainDb = -12.0f;
};

inline float formantGain (float f)
{
    const auto bump = [f] (float centre, float width) { return std::exp (-((f - centre) / width) * ((f - centre) / width)); };
    return 0.4f + 3.0f * bump (700.0f, 160.0f) + 2.0f * bump (1150.0f, 220.0f) + 1.2f * bump (2600.0f, 320.0f);
}

/** Gesangsähnlich: Obertonreihe durch Formanten, Vibrato (5,5 Hz, setzt nach 150 ms ein), leichtes Zittern,
    Atemrauschen. sine = true -> reiner Sinus. detuneCents verstimmt alles. */
inline std::vector<float> render (const std::vector<SungNote>& notes, double sr, double totalSeconds, bool sine,
                           float detuneCents = 0.0f, float noiseDb = -60.0f, unsigned seed = 1)
{
    std::vector<float> out ((size_t) (totalSeconds * sr), 0.0f);
    std::mt19937 rng (seed);
    std::normal_distribution<float> gauss (0.0f, 1.0f);

    double phase = 0.0;
    float jitter = 0.0f;

    for (size_t i = 0; i < notes.size(); ++i)
    {
        const auto& n = notes[i];
        const int s0 = (int) (n.start * sr), s1 = std::min ((int) out.size(), (int) ((n.start + n.duration) * sr));
        const float previous = (n.legatoFromPrevious && i > 0) ? notes[i - 1].midi : n.midi;
        const float amp = std::pow (10.0f, n.gainDb / 20.0f);

        if (! n.legatoFromPrevious)
            phase = 0.0;

        for (int s = s0; s < s1; ++s)
        {
            const double t = (s - s0) / sr;
            const double left = (s1 - s) / sr;

            float midi = n.midi + detuneCents / 100.0f;
            if (n.legatoFromPrevious && t < 0.04)
                midi = previous + (n.midi - previous) * (float) (t / 0.04) + detuneCents / 100.0f;

            if (t > 0.15)
                midi += n.vibratoCents / 100.0f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * (t - 0.15))
                        * (float) std::min (1.0, (t - 0.15) / 0.2);

            if (! sine)
            {
                jitter = jitter * 0.999f + gauss (rng) * 0.02f;
                midi += jitter * 0.05f;
            }

            const double f = 440.0 * std::pow (2.0, (midi - 69.0) / 12.0);
            phase += 2.0 * juce::MathConstants<double>::pi * f / sr;

            // Hüllkurve: Legato-Noten ohne neuen Einsatz
            const float attack = n.legatoFromPrevious ? 1.0f : (float) std::min (1.0, t / 0.02);
            const bool legatoNext = i + 1 < notes.size() && notes[i + 1].legatoFromPrevious;
            const float release = legatoNext ? 1.0f : (float) std::min (1.0, left / 0.03);
            const float env = attack * release * amp;

            float v = 0.0f;
            if (sine)
                v = (float) std::sin (phase);
            else
            {
                float norm = 0.0f;
                for (int h = 1; h * f < 6000.0; ++h)
                {
                    const float a = formantGain ((float) (h * f)) / (float) h;
                    v += a * (float) std::sin (h * phase);
                    norm += a;
                }
                v /= std::max (1.0f, norm * 0.5f);
            }

            out[(size_t) s] += env * v;
        }

        if (! n.legatoFromPrevious)
            phase = 0.0;
    }

    const float noiseAmp = std::pow (10.0f, noiseDb / 20.0f);
    for (auto& v : out)
        v += noiseAmp * gauss (rng);

    return out;
}

inline void addNoiseBurst (std::vector<float>& audio, double sr, double start, double duration, float db, unsigned seed)
{
    std::mt19937 rng (seed);
    std::normal_distribution<float> gauss (0.0f, 1.0f);
    const float amp = std::pow (10.0f, db / 20.0f);
    for (int s = (int) (start * sr); s < (int) ((start + duration) * sr) && s < (int) audio.size(); ++s)
        audio[(size_t) s] += amp * gauss (rng);
}

}
