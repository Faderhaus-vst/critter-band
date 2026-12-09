#pragma once

/* Die MIDI-Spur im Editor: Noten in Schlägen (Viertelnoten), dazu Tempo. */

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_data_structures/juce_data_structures.h>
#include "../Dsp/OfflineTranscriber.h"
#include "Scales.h"

namespace hb
{
struct Note
{
    int pitch = 60;
    double start = 0.0;     // Schläge
    double length = 1.0;    // Schläge
    int velocity = 100;

    double end() const noexcept { return start + length; }
    bool operator== (const Note& o) const noexcept
    {
        return pitch == o.pitch && velocity == o.velocity && std::abs (start - o.start) < 1.0e-9 && std::abs (length - o.length) < 1.0e-9;
    }
};

/** Akkord der Akkordspur (Editor): Tonklasse des Grundtons und Akkord-Art (hb::chords::qualitySuffixes).
    Critter Band: ein Akkord pro gesungener Note (melody = Tonhöhe der Note, Töne liegen darunter, notes = Anzahl
    inklusive Melodie). root < 0 = leerer Slot (Start und Länge bleiben, klingt nicht). */
struct ChordEvent
{
    double start = 0.0, length = 4.0;   // Schläge
    int root = 0;                       // 0..11, -1 = leer
    int quality = 0;
    int melody = -1;                    // Melodienote, über der der Akkord liegt (-1 = enge Lage um C3)
    int notes = 3;                      // Töne inklusive Melodie (3 oder 4)
    std::vector<int> custom;            // von Hand verschobene Akkordtöne (leer = aus Grundton/Art); quality -1 = unbenannt

    double end() const noexcept { return start + length; }
    bool isEmpty() const noexcept { return root < 0; }
    bool operator== (const ChordEvent& o) const noexcept
    {
        return root == o.root && quality == o.quality && melody == o.melody && notes == o.notes && custom == o.custom
            && std::abs (start - o.start) < 1.0e-9 && std::abs (length - o.length) < 1.0e-9;
    }

    /** Klingende Akkordnoten (ohne die Melodie): unter der Melodie, sonst enge Lage, Grundton zwischen C3 und H3. */
    std::vector<int> pitches() const;
};

struct NoteSequence
{
    std::vector<Note> notes;
    std::vector<ChordEvent> chords;   // Akkordspur (MIDI-Kanal 2), kann leer sein
    std::vector<Note> drums;          // Drum-Spur des Froschs (Kanal 10, Tonhöhe = Drum-Note), kann leer sein
    double bpm = 120.0;
    double audioOffset = 0.0;   // Schlag, an dem die Aufnahme beginnt (Taktposition beim Aufnehmen)

    double secondsPerBeat() const noexcept   { return 60.0 / bpm; }
    double lengthInBeats() const noexcept;
    bool operator== (const NoteSequence& o) const noexcept
    {
        return notes == o.notes && chords == o.chords && drums == o.drums && std::abs (bpm - o.bpm) < 1.0e-9 && std::abs (audioOffset - o.audioOffset) < 1.0e-9;
    }

    juce::ValueTree toValueTree() const;
    static NoteSequence fromValueTree (const juce::ValueTree&);
};

namespace sequence
{
    void sort (std::vector<Note>&);

    /** Sekunden (aus der Analyse) in Schläge, beginnend bei offsetBeats. */
    std::vector<Note> fromTimedNotes (const std::vector<TimedNote>&, double bpm, double offsetBeats);

    /** Anfang (und auf Wunsch Länge) aufs Raster ziehen; strength 0..1. */
    void quantize (std::vector<Note>&, double gridBeats, bool lengthsToo, double strength = 1.0);

    /** Jede Note auf den nächsten Ton der Tonart; gibt zurück, wie viele Noten verschoben wurden. */
    int snapToScale (std::vector<Note>&, int root, int scaleType);

    void transpose (std::vector<Note>&, int semitones);

    /** Überlappungen gleicher Tonhöhe auflösen (sonst hängen Noten in manchen Hosts). */
    void removeOverlaps (std::vector<Note>&);

    /** Akkorde zur Melodie (leitereigen): je Abschnitt (segmentBeats, z.B. ein Takt) der Stufenakkord, der die
        Melodietöne darin am besten trifft (Dauer gewichtet, betonter Anfang zählt mehr); gleiche Nachbarn werden
        zusammengefasst, Abschnitte ohne Töne behalten den vorigen Akkord. scale chromatisch = Dur. */
    std::vector<ChordEvent> chordsFromMelody (const std::vector<Note>&, int keyRoot, int scale, double segmentBeats, bool seventh);

    /** Critter Band (HANDOFF §7.4): ein Akkord pro Note, gleicher Start und gleiche Länge; Grundton = Stufe der Note
        (außerhalb der Tonart die nächsttiefere), Stufenakkord als Drei- bzw. Vierklang, Töne unter der Melodie. */
    std::vector<ChordEvent> chordsPerNote (const std::vector<Note>&, int keyRoot, int scale, bool four);

    /** Akkordspur der Melodie folgen lassen (Bee): jede Note hat genau einen Akkord mit gleichem Start und gleicher
        Länge. Vorhandene Akkorde bleiben (auch von Hand geänderte), Akkorde ohne Note fallen weg, neue Noten bekommen
        den Stufenakkord. Akkorde ohne Melodie (ältere Spuren) bleiben unverändert. */
    void syncChords (NoteSequence&, int keyRoot, int scale, bool four);

    /** Name eines frei verschobenen Akkords: Grundton-Tonklasse und Art (qualitySuffixes), Art -1 = keine bekannte. */
    std::pair<int, int> identifyChord (const std::vector<int>& pitches);

    /** Passende Tonarten zu den Noten (nach Dauer gewichtet), beste zuerst; fit = Anteil der Dauer in der Tonart. */
    struct KeySuggestion { int root = 0, scale = 1; float fit = 0.0f; };
    std::vector<KeySuggestion> suggestKeys (const std::vector<Note>&, int maxCount = 5);

    /** Akkorde neu auf ihre Melodienote legen (nach Änderungen an der Tonzahl). */
    void setChordSize (std::vector<ChordEvent>&, bool four);

    struct Channels { int melody = 1, chords = 2, drums = 10; };

    /** Melodie in Spur 1 (Kanal 1), Akkorde in Spur 2 (Kanal 2), Drums in Spur 3 (Kanal 10), falls vorhanden. */
    juce::MidiFile toMidiFile (const NoteSequence&, int ticksPerQuarter = 960, Channels = {});
    bool writeMidiFile (const NoteSequence&, const juce::File&, Channels = {});
    bool readMidiFile (const juce::File&, NoteSequence&);
}
}
