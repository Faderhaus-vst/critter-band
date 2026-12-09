#pragma once

/*
    Critter Band: sichtbarer Tonbereich, der dem Gesang folgt (Hummingbird- und Bee-Szene, Piano-Roll beim Aufnehmen).

    - Singt man (oder klingen Töne), rollt der Bereich weich mit (Zeitkonstante ~0,35 s), sodass alle Töne mit etwas
      Rand oben und unten sichtbar sind.
    - Bei Stille bleibt er stehen und kehrt erst nach einer Weile (3 s) langsam (~1,5 s) zur Mitte des zuletzt
      gesungenen Bereichs zurück.
    - "Fest": folgt nicht, bleibt, wo er ist.
*/

#include <juce_core/juce_core.h>
#include <cmath>

namespace cb
{
class PitchWindow
{
public:
    PitchWindow (float visibleSemitones, float marginSemitones, float startCentre)
        : span (visibleSemitones), margin (marginSemitones), centre (startCentre), target (startCentre) {}

    float low() const noexcept        { return centre - span * 0.5f; }
    float high() const noexcept       { return centre + span * 0.5f; }
    float getCentre() const noexcept  { return centre; }
    float getSpan() const noexcept    { return span; }

    void setFollow (bool on) noexcept { follow = on; }
    bool isFollowing() const noexcept { return follow; }
    /** Sofort springen (ohne Glätten), z.B. beim ersten Bild. */
    void jumpTo (float c) noexcept    { centre = target = clampCentre (c); }

    /** Klingende/gesungene Töne dieses Bilds (lowest/highest, beide < 0 = Stille), Zeit in s. */
    void update (float lowest, float highest, double t)
    {
        const float dt = lastTime < 0.0 ? 0.0f : (float) juce::jlimit (0.0, 0.2, t - lastTime);
        lastTime = t;
        if (! follow)
            return;

        const bool sounding = lowest >= 0.0f && highest >= 0.0f;
        float tau = 0.35f;
        if (sounding)
        {
            if (! inPhrase || t - lastSung > returnAfter)
            {
                phraseLow = lowest;
                phraseHigh = highest;
                inPhrase = true;
            }
            phraseLow = juce::jmin (phraseLow, lowest);
            phraseHigh = juce::jmax (phraseHigh, highest);
            lastSung = t;

            // Ziel nur so weit verschieben, dass die Töne mit Rand hineinpassen (kein Zittern bei kleinen Wechseln)
            const float half = span * 0.5f - margin;
            if (highest - lowest > 2.0f * half)
                target = 0.5f * (lowest + highest);
            else if (lowest < target - half)
                target = lowest + half;
            else if (highest > target + half)
                target = highest - half;
        }
        else if (inPhrase && t - lastSung > returnAfter)
        {
            target = 0.5f * (phraseLow + phraseHigh);   // langsam zur Mitte des zuletzt gesungenen Bereichs
            tau = 1.5f;
        }

        target = clampCentre (target);
        centre += (target - centre) * (1.0f - std::exp (-dt / tau));
    }

    static constexpr double returnAfter = 3.0;

private:
    float clampCentre (float c) const noexcept { return juce::jlimit (12.0f + span * 0.5f, 120.0f - span * 0.5f, c); }

    float span, margin, centre, target;
    bool follow = true, inPhrase = false;
    float phraseLow = 0.0f, phraseHigh = 0.0f;
    double lastSung = -100.0, lastTime = -1.0;
};
}
