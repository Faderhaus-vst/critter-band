#pragma once

/* Tonarten zum Einrasten (live und im Editor). Grundton (0..11) und Tonleiter gelten für alle Tiere (Parameter
   "root" und "scale"). Die gespeicherten Indizes der ersten fünf Tonleitern bleiben, neue hängen hinten an; die
   Reihenfolge in der Auswahl (Critter Band, HANDOFF §7.1) steht in displayOrder(). */

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace hb::scales
{
enum Type { chromatic = 0, major, minor, majorPentatonic, minorPentatonic,
            dorian, phrygian, lydian, mixolydian, harmonicMinor, numTypes };

inline const char* const* typeNames()
{
    // Schlüssel des Wörterbuchs (Source/Strings.cpp); Reihenfolge = gespeicherter Index, nie ändern
    static const char* names[] = { "choice.scale.chromatic", "choice.scale.major", "choice.scale.minor",
                                   "choice.scale.majorPentatonic", "choice.scale.minorPentatonic",
                                   "choice.scale.dorian", "choice.scale.phrygian", "choice.scale.lydian",
                                   "choice.scale.mixolydian", "choice.scale.harmonicMinor" };
    return names;
}

/** Reihenfolge in der Tonleiter-Auswahl: Dur, Moll, Dorisch, Phrygisch, Lydisch, Mixolydisch, Harm. Moll,
    Dur-Pentatonik, Moll-Pentatonik, Chromatisch. */
inline const int* displayOrder()
{
    static const int order[numTypes] = { major, minor, dorian, phrygian, lydian, mixolydian, harmonicMinor,
                                         majorPentatonic, minorPentatonic, chromatic };
    return order;
}

/** Grundtöne, englisch (B). Deutsch heißt der letzte H (rootNamesGerman). */
inline const char* const* rootNames()
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return names;
}

inline const char* const* rootNamesGerman()
{
    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "H" };
    return names;
}

/** Bitmaske der erlaubten Stufen (Bit 0 = Grundton). */
inline int mask (int type)
{
    switch (type)
    {
        case major:            return 0b101010110101;   // 0 2 4 5 7 9 11
        case minor:            return 0b010110101101;   // 0 2 3 5 7 8 10
        case majorPentatonic:  return 0b001010010101;   // 0 2 4 7 9
        case minorPentatonic:  return 0b010010101001;   // 0 3 5 7 10
        case dorian:           return 0b011010101101;   // 0 2 3 5 7 9 10
        case phrygian:         return 0b010110101011;   // 0 1 3 5 7 8 10
        case lydian:           return 0b101011010101;   // 0 2 4 6 7 9 11
        case mixolydian:       return 0b011010110101;   // 0 2 4 5 7 9 10
        case harmonicMinor:    return 0b100110101101;   // 0 2 3 5 7 8 11
        default:               return 0b111111111111;
    }
}

/** Tonleiter, aus der die Stufenakkorde kommen: Pentatonik wie ihr Dur/Moll, chromatisch wie Dur. */
inline int chordScale (int type)
{
    switch (type)
    {
        case majorPentatonic: return major;
        case minorPentatonic: return minor;
        case chromatic:       return major;
        default:              return type;
    }
}

/** Halbtöne der Tonleiter ab dem Grundton, aufsteigend. */
inline std::vector<int> intervals (int type)
{
    std::vector<int> iv;
    const int m = mask (type);
    for (int i = 0; i < 12; ++i)
        if ((m >> i) & 1)
            iv.push_back (i);
    return iv;
}

inline bool contains (int pitch, int root, int type)
{
    const int degree = ((pitch - root) % 12 + 12) % 12;
    return (mask (type) >> degree) & 1;
}

/** Nächster erlaubter Ton zu einer (gebrochenen) MIDI-Tonhöhe; bei Gleichstand der tiefere. */
inline int nearest (float midi, int root, int type)
{
    const int rounded = (int) std::lround (midi);

    if (type == chromatic)
        return rounded;

    int best = rounded;
    float bestDistance = 1.0e9f;

    for (int candidate = rounded - 3; candidate <= rounded + 3; ++candidate)
    {
        const float distance = std::abs ((float) candidate - midi);
        if (contains (candidate, root, type) && distance < bestDistance)
        {
            best = candidate;
            bestDistance = distance;
        }
    }

    return best;
}

/** Ganze Note auf die nächste Tonart-Note rücken, bei Gleichstand gewinnt der tiefere Ton (HANDOFF §7.2). */
inline int snap (int note, int root, int type)
{
    for (int d = 0; d < 7; ++d)
    {
        if (contains (note - d, root, type)) return note - d;
        if (contains (note + d, root, type)) return note + d;
    }
    return note;
}

/** Notenname wie "A3" (german: H statt B), MIDI-Konvention 60 = C4 (für Dateien und Tests). */
inline void noteName (int pitch, char* out, int size, bool german = false)
{
    if (pitch < 0)
    {
        if (size > 0) out[0] = 0;
        return;
    }

    std::snprintf (out, (size_t) size, "%s%d", (german ? rootNamesGerman() : rootNames())[pitch % 12], pitch / 12 - 1);
}
}
