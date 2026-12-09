#pragma once

/*
    Akkorde aus dem gesungenen Ton.

    Die LiveNoteEngine liefert die Melodie (Note-On/Off, Pitch-Bend auf Kanal 1). Der ChordEngine macht daraus:
      - die Melodie auf dem Melodie-Kanal (abschaltbar),
      - zu jedem gesungenen Ton einen Akkord auf dem Akkord-Kanal.

    Akkord-Typen:
      "aus der Tonart" = Stufenakkord: der gesungene Ton ist der Grundton, die übrigen Töne kommen aus der Tonart
      (Dreiklang oder Vierklang). Chromatisch gilt wie Dur, Pentatonik wie ihr Dur/Moll.
      Feste Typen: Dur, Moll, 7, maj7, m7, sus2, sus4, Power (Grundton + Quinte + Oktave).

    Lage:
      Melodie oben  die Akkordtöne liegen direkt unter dem gesungenen Ton (der Ton ist die Oberstimme)
      Eng           Grundstellung eine Oktave unter dem gesungenen Ton
      Weit          Grundton und Quinte tief, Terz (und Septime) eine Oktave höher

    Echtzeitfest: keine Speicheranforderung in process().
*/

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>

namespace hb
{
namespace chords
{
    enum Type { diatonicTriad = 0, diatonicSeventh, major, minor, dominant7, major7, minor7, sus2, sus4, power, numTypes };
    enum Voicing { melodyOnTop = 0, close, open, numVoicings };

    /** Wörterbuch-Schlüssel (Source/Strings.cpp); Reihenfolge = gespeicherter Index, nie ändern. */
    const char* const* typeNames();
    const char* const* voicingNames();

    struct Chord
    {
        std::array<int, 6> notes {};   // MIDI-Noten, aufsteigend
        int count = 0;
        int root = -1;                 // Grundton (MIDI, wie gesungen bzw. auf die Tonart gerückt)
        int quality = 0;               // Index in qualitySuffixes()
    };

    struct Settings
    {
        int type = diatonicTriad;
        int voicing = melodyOnTop;
        int octave = 0;          // Akkord zusätzlich in Oktaven verschieben (-2 .. +1)
        bool bass = false;       // Grundton zwei Oktaven unter dem gesungenen Ton dazu
        int root = 0, scale = 0; // Tonart (hb::scales)
    };

    /** Akkord zum gesungenen Ton (ohne den gesungenen Ton selbst, wenn er schon die Melodie ist). */
    Chord build (int sungNote, const Settings&);

    /** Endungen der Akkordnamen: "", "m", "dim", "aug", "7", "maj7", "m7", "m7b5", "dim7", "sus2", "sus4", "5". */
    const char* const* qualitySuffixes();
    constexpr int numQualities = 27;

    int pitchClass_ (int midiNote);

    /** Halbtöne über dem Grundton für eine Akkord-Art (Index in qualitySuffixes). */
    juce::Array<int> intervalsOf (int quality);

    /** Stufenakkord der Tonart auf einer Tonklasse (Grundton der Tonart + Tonleiter, chromatisch = Dur):
        Grundton-Tonklasse und Akkord-Art. */
    std::pair<int, int> diatonicChord (int pitchClass, int keyRoot, int scale, bool seventh);

    /** Name wie "Am7" oder "F#" (german: H statt B). */
    juce::String name (const Chord&, bool german = false);
}

//==============================================================================
struct ChordEngineSettings
{
    bool melody = true;          // Melodie mitsenden
    bool chords = false;         // Akkorde spielen
    int melodyChannel = 1, chordChannel = 2;
    float chordVelocity = 0.85f; // Anschlag der Akkorde relativ zur Melodie
    /** Gleiten (Legato, ohne Absetzen): der Akkord wechselt erst, wenn der neue Ton so lange liegt (Samples);
        Durchgangstöne beim Gleiten lösen keinen Wechsel aus. 0 = sofort. Neueinsätze wechseln immer sofort. */
    int slideHoldSamples = 0;
    /** Hummingbird: auch die Melodie wartet beim Gleiten auf die Landung (Bee: nur die Akkorde, die Melodie folgt). */
    bool melodyWaits = false;
    chords::Settings chord;
};

class ChordEngine
{
public:
    void setSettings (const ChordEngineSettings&) noexcept;

    /** in: Melodie-Ereignisse der LiveNoteEngine (Kanal egal). out: Melodie und Akkorde (wird angehängt). */
    void process (const juce::MidiBuffer& in, juce::MidiBuffer& out);
    /** Nach process, jeden Block: Uhr weiterzählen und einen abgewarteten Akkordwechsel (Gleiten) ausführen. */
    void advance (int numSamples, juce::MidiBuffer& out);

    /** Alle klingenden Akkord- und Melodietöne beenden. */
    void releaseAll (juce::MidiBuffer& out, int samplePosition);

    /** Akkord aus der Palette (Bee · Live) wählen bzw. halten (Message-Thread): Grundton-Tonklasse und Typ
        (hb::harmony), rootPc < 0 = keiner. Er klingt sofort und überschreibt die Akkorde zur Melodie. */
    void setPaletteChord (int rootPc, int type) noexcept;
    int getPaletteChord() const noexcept   { return paletteRequest.load(); }
    /** Audio-Thread, jeden Block: Wechsel der Palette ausführen. */
    void processPalette (juce::MidiBuffer& out, int velocity = 90);

    // Anzeige (von jedem Thread lesbar): Grundton (MIDI), Art und die klingenden Töne inkl. Melodie
    std::atomic<int> displayRoot { -1 }, displayQuality { 0 };
    std::array<std::atomic<int>, 8> displayNotes {};
    std::atomic<int> displayCount { 0 };
    /** Ausgegebene Melodienote (-1 = keine): der Kolibri folgt ihr, nicht jedem Zwischenton. */
    std::atomic<int> outputMelody { -1 };

private:
    void startChord (int note, int velocity, juce::MidiBuffer& out, int pos);
    void stopChord (juce::MidiBuffer& out, int pos);
    void publishDisplay (int melody) noexcept;

    std::atomic<int> paletteRequest { -1 };
    int paletteActive = -1;

    ChordEngineSettings settings;
    std::array<int, 6> sounding {};
    int soundingCount = 0, soundingChannel = 2;
    int melodyNote = -1, melodyNoteChannel = 1;
    int chordNote = -1;   // gesungener Ton, der den klingenden Akkord gestartet hat
    int currentSung = -1; // zuletzt angesetzter gesungener Ton (nur sein Note-Off beendet den Akkord)
    int pendingNote = -1, pendingVelocity = 100;   // Gleiten: Zielton, dessen Akkord noch abgewartet wird
    juce::int64 clock = 0, pendingAt = 0;          // Samples
    void startMelody (int note, int velocity, juce::MidiBuffer& out, int pos);
};
}
