#pragma once

/*
    Akkord-Logik der Critter Band (HANDOFF §7, verbindlich wie das JS in Bee.dc.html):

      Typen          12 Akkord-Arten; der Index ist zugleich die Akkord-Art der Akkordspur (hb::chords::qualitySuffixes,
                     0 Dur, 1 Moll, 2 vermindert, 3 übermäßig, 4 7, 5 maj7, 6 m7, 7 m7b5, 8 dim7, 9 sus2, 10 sus4, 11 Power)
      Stufenakkorde  je Stufe der (Akkord-)Tonleiter die Töne 1-3-5 bzw. 1-3-5-7 terzweise geschichtet, erkannt als Typ,
                     sonst Dur (Vierklang: sonst der Dreiklang)
      Generieren     ein Akkord pro gesungener Note: Grundton = Stufe der Melodienote (außerhalb der Tonart die nächst-
                     tiefere Stufe); Akkordtöne liegen unter der Melodie (Grundton, Terz, Septime, Quinte), die Tonklasse
                     der Melodie wird nicht verdoppelt, Anzahl inklusive Melodie (3 oder 4)

    Nur Ganzzahl-Rechnung, keine Speicheranforderung außer in den Funktionen mit std::vector (nicht im Audio-Thread).
*/

#include <juce_core/juce_core.h>
#include "../Model/Scales.h"
#include <array>
#include <vector>

namespace hb::harmony
{
constexpr int numTypes = 12;
enum Quality { qualityMajor = 0, qualityMinor = 1, qualityDiminished = 2 };

struct TypeInfo
{
    std::array<int, 4> iv;   // Halbtöne über dem Grundton
    int count;
    int quality;             // Farbe/Tanz der Bienen: Dur, Moll, vermindert
};

inline const TypeInfo& type (int t)
{
    static const TypeInfo types[numTypes] = {
        { { 0, 4, 7, 0 }, 3, qualityMajor },        // Dur
        { { 0, 3, 7, 0 }, 3, qualityMinor },        // Moll
        { { 0, 3, 6, 0 }, 3, qualityDiminished },   // vermindert
        { { 0, 4, 8, 0 }, 3, qualityMajor },        // übermäßig
        { { 0, 4, 7, 10 }, 4, qualityMajor },       // 7
        { { 0, 4, 7, 11 }, 4, qualityMajor },       // maj7
        { { 0, 3, 7, 10 }, 4, qualityMinor },       // m7
        { { 0, 3, 6, 10 }, 4, qualityDiminished },  // m7b5
        { { 0, 3, 6, 9 }, 4, qualityDiminished },   // dim7
        { { 0, 2, 7, 0 }, 3, qualityMajor },        // sus2
        { { 0, 5, 7, 0 }, 3, qualityMajor },        // sus4
        { { 0, 7, 0, 0 }, 2, qualityMajor },        // Power
    };
    return types[(t >= 0 && t < numTypes) ? t : 0];
}

/** Farbe/Tanz einer Akkord-Art der Akkordspur (auch der erweiterten Arten 12..26). */
inline int qualityOf (int t)
{
    if (t >= 0 && t < numTypes)
        return type (t).quality;
    switch (t)
    {
        case 13: case 15: case 18: case 20: case 26: return qualityMinor;
        default:                                     return qualityMajor;
    }
}

inline int pc (int n) { return ((n % 12) + 12) % 12; }

/** Typ zu einer Menge von Tonklassen über einem Grundton, -1 wenn keiner passt. */
inline int identify (int root, const int* pcs, int count)
{
    int mask = 0;
    for (int i = 0; i < count; ++i)
        mask |= 1 << pc (pcs[i] - root);
    for (int t = 0; t < numTypes; ++t)
    {
        const auto& ti = type (t);
        int m = 0;
        for (int k = 0; k < ti.count; ++k)
            m |= 1 << ti.iv[(size_t) k];
        if (m == mask && ti.count == count)
            return t;
    }
    return -1;
}

struct DegreeChord
{
    int root = 0;      // Tonklasse
    int triad = 0;     // Typ (Dreiklang)
    int seventh = 0;   // Typ (Vierklang)
    int degree = 0;    // 0..6
};

/** Die sieben Stufenakkorde zu Grundton und Tonleiter (Akkord-Tonleiter: Pentatonik wie Dur/Moll, chromatisch wie Dur). */
inline std::array<DegreeChord, 7> degreeChords (int keyRoot, int scaleType)
{
    const auto iv = scales::intervals (scales::chordScale (scaleType));
    std::array<int, 7> deg {};
    for (int i = 0; i < 7; ++i)
        deg[(size_t) i] = pc (keyRoot + iv[(size_t) (i % (int) iv.size())]);

    std::array<DegreeChord, 7> out {};
    for (int i = 0; i < 7; ++i)
    {
        const int r = deg[(size_t) i];
        const int tri[3] = { r, deg[(size_t) ((i + 2) % 7)], deg[(size_t) ((i + 4) % 7)] };
        const int sev[4] = { r, deg[(size_t) ((i + 2) % 7)], deg[(size_t) ((i + 4) % 7)], deg[(size_t) ((i + 6) % 7)] };
        int t3 = identify (r, tri, 3);
        if (t3 < 0) t3 = 0;
        int t4 = identify (r, sev, 4);
        if (t4 < 0) t4 = t3;
        out[(size_t) i] = { r, t3, t4, i };
    }
    return out;
}

/** Stufe einer Tonklasse: die Stufe selbst oder die nächsttiefere. */
inline int degreeOf (int pitchClass, int keyRoot, int scaleType)
{
    const auto chords = degreeChords (keyRoot, scaleType);
    for (int d = 0; d < 12; ++d)
        for (int i = 0; i < 7; ++i)
            if (chords[(size_t) i].root == pc (pitchClass - d))
                return i;
    return 0;
}

/** Römische Stufe: Moll/vermindert klein, vermindert mit °, übermäßig mit +. */
inline juce::String degreeLabel (int degree, int t)
{
    static const char* roman[] = { "I", "II", "III", "IV", "V", "VI", "VII" };
    juce::String d (roman[degree % 7]);
    if (type (t).quality != qualityMajor)
        d = d.toLowerCase();
    if (t == 2) d << juce::String::fromUTF8 ("\xc2\xb0");
    if (t == 3) d << "+";
    return d;
}

/** Alle Töne des Akkords liegen in der Tonart. */
inline bool fitsKey (int rootPc, int t, int keyRoot, int scaleType)
{
    const auto& ti = type (t);
    for (int k = 0; k < ti.count; ++k)
        if (! scales::contains (rootPc + ti.iv[(size_t) k], keyRoot, scaleType))
            return false;
    return true;
}

/** Akkordtöne unter der Melodie (Anzahl inklusive Melodie: 3 oder 4). Ergebnis in der Reihenfolge Grundton, Terz,
    Septime, Quinte (ohne die Tonklasse der Melodie), jeweils der nächste passende Ton darunter. */
inline int voiceUnder (int rootPc, int t, int melody, int totalNotes, int* out)
{
    const auto& ti = type (t);
    static const int pri4[4] = { 0, 1, 3, 2 };
    static const int pri3[3] = { 0, 1, 2 };
    const int* pri = ti.count > 3 ? pri4 : pri3;
    const int priCount = ti.count > 3 ? 4 : 3;
    const int need = totalNotes - 1;

    int n = 0;
    for (int i = 0; i < priCount && n < need; ++i)
    {
        const int k = pri[i];
        if (k >= ti.count)
            continue;
        const int p = pc (rootPc + ti.iv[(size_t) k]);
        if (p == pc (melody))
            continue;
        int down = pc (pc (melody) - p);
        if (down == 0) down = 12;
        out[n++] = melody - down;
    }
    return n;
}

/** Akkord pro gesungener Note (Generieren): Grundton-Tonklasse und Typ. */
inline std::pair<int, int> chordForMelody (int melody, int keyRoot, int scaleType, bool four)
{
    const auto chords = degreeChords (keyRoot, scaleType);
    const auto& c = chords[(size_t) degreeOf (pc (melody), keyRoot, scaleType)];
    return { c.root, four ? c.seventh : c.triad };
}

/** Akkord ohne Melodie (Palette), enge Lage um C5: Grundton 60..67, Töne unter D5 eine Oktave höher (wie im Entwurf). */
inline int voiceFree (int rootPc, int t, int* out)
{
    const auto& ti = type (t);
    const int base = 60 + rootPc + (rootPc > 7 ? -12 : 0);
    for (int k = 0; k < ti.count; ++k)
    {
        const int n = base + ti.iv[(size_t) k];
        out[k] = n + (n < 62 ? 12 : 0);
    }
    return ti.count;
}
}
