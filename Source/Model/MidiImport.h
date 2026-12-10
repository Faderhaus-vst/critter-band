#pragma once

/*
    Critter Band: MIDI in eine Spur ziehen (Datei aus dem Explorer, aus FL oder aus Critter Band selbst).

    Je Tier:
      Hummingbird (Melodie)  die oberste Stimme wird zur Melodie (gleichzeitige Töne: der höchste bleibt).
      Bee (Akkorde)          gleichzeitige Töne werden zu einem Akkord: der höchste ist die Melodienote, die übrigen
                             sind die Akkordtöne (frei, wie von Hand verschoben), Name per identifyChord. Enthält die
                             Datei nur einzelne Töne, wird sie harmonisiert: Melodie, Akkorde entstehen automatisch.
                             Aus Critter Band selbst (Akkord-Kanal vorhanden) werden die Akkorde 1:1 übernommen.
      Frog (Drums)           Noten werden Kick, Snare oder Hi-Hat zugeordnet (GM-Noten, sonst nach Tonhöhe).

    Einsätze und Längen rasten auf das Raster ein. Leere ganze Takte am Anfang der Datei fallen weg; der Inhalt beginnt
    an der Ablagestelle (auf das Raster gerundet) und ersetzt dort die Spur des Ziels. Ein Undo-Schritt (setSequence).
*/

#include "NoteSequence.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace hb::midiimport
{
struct ImportedNote
{
    Note note;
    int channel = 1;
};

/** Alle Noten einer MIDI-Datei (Zeit in Schlägen) mit Kanal. False, wenn die Datei nicht lesbar ist. */
bool read (const juce::File&, std::vector<ImportedNote>& out);
bool read (const juce::MidiFile&, std::vector<ImportedNote>& out);

enum class Target { melody = 0, chords = 1, drums = 2 };

struct Options
{
    double grid = 0.25;        // Schläge (1/16)
    double barLength = 4.0;    // Schläge je Takt
    int keyRoot = 0, scale = 1;
    bool four = false;
    int melodyChannel = 1, chordChannel = 2, drumChannel = 10;
    int kick = 36, snare = 38, hat = 42;
};

/** Neue Spur mit dem eingefügten Inhalt (current bleibt unverändert). followMelody: Akkorde folgen der Melodie
    (für HummingbirdProcessor::setSequence). Leerer Inhalt: unverändert. */
NoteSequence apply (const NoteSequence& current, const std::vector<ImportedNote>&, Target, double atBeat,
                    const Options&, bool* followMelody = nullptr);
}
