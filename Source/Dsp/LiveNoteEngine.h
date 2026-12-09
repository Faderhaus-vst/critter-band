#pragma once

/*
    Live-Modus: Stimme rein -> MIDI-Noten raus, mit möglichst wenig Verzögerung.

      LivePitchTracker   YIN auf ~16 kHz, neues Ergebnis alle 2 ms. Das Analysefenster ist so kurz wie die
                         Stimmlage erlaubt (2 Perioden des tiefsten Tons).
      LiveNoteEngine     macht daraus Note-On/Off: Pegel-Gate, kurze Stabilitätsprüfung vor dem Note-On,
                         Median gegen Oktavsprünge, Hysterese gegen Flattern (Vibrato bleibt eine Note),
                         kurze Haltezeit vor dem Note-Off (Konsonanten reißen die Note nicht ab).
                         Optional Pitch-Bend (±2 Halbtöne) für Glides, Einrasten auf eine Tonart.

    Alles ist echtzeitfest: Speicher wird nur in prepare() angelegt.
*/

#include <juce_audio_basics/juce_audio_basics.h>
#include "Yin.h"
#include "../Model/Scales.h"
#include <atomic>

namespace hb
{
struct PitchFrame
{
    float frequency = 0.0f;   // 0 = keine Tonhöhe
    float aperiodicity = 1.0f; // d'(tau) von YIN: 0 = perfekt periodisch, 1 = Rauschen
    float levelDb = -140.0f;
};

//==============================================================================
class LivePitchTracker
{
public:
    static constexpr float lowestSupportedFrequency = 50.0f;
    static constexpr float highestFrequency = 1400.0f;

    /** Legt Speicher an (für die tiefste unterstützte Stimmlage), danach ist setMinFrequency echtzeitfest. */
    void prepare (double sampleRate, float minFrequency);
    void setMinFrequency (float minFrequency) noexcept;
    void reset() noexcept;

    /** Schiebt Eingangssamples durch; ruft onFrame (frame, sampleIndex) für jede Analyse auf.
        sampleIndex = Position im Block, an der das Ergebnis vorliegt. */
    template <typename Callback>
    void process (const float* input, int numSamples, Callback&& onFrame)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            float y;
            if (! decimator.push (input[i], y))
                continue;

            ring[(size_t) writePos] = y;
            ring[(size_t) (writePos + capacity)] = y;
            writePos = (writePos + 1) % capacity;
            filled = std::min (filled + 1, capacity);

            if (++hopCounter >= hop)
            {
                hopCounter = 0;
                PitchFrame frame;
                analyse (frame);
                onFrame (frame, i + 1);
            }
        }
    }

    double getHopSeconds() const noexcept      { return hop / decimator.getOutputRate(); }
    double getSpanSeconds() const noexcept     { return (maxLag * (1.0 + windowRatio)) / decimator.getOutputRate(); }
    int getInputSamplesPerHop() const noexcept { return hop * decimator.getFactor(); }

private:
    void analyse (PitchFrame&) noexcept;

    Decimator decimator;
    std::vector<float> ring, diff;
    int capacity = 0, writePos = 0, filled = 0, hopCounter = 0;
    int hop = 32, window = 0, maxLag = 0, minLag = 0;
    float windowRatio = 0.5f;   // Integrationsfenster relativ zum Lag (kürzer = schneller, aber unruhiger)
public:
    void setWindowRatio (float r) noexcept { windowRatio = r; }
private:
    double sampleRate = 48000.0;
};

//==============================================================================
struct LiveSettings
{
    float minFrequency = 80.0f;    // Stimmlage: tiefster erwarteter Ton
    float gateDb = -45.0f;         // darunter = Stille
    float stability = 0.5f;        // 0 = sofort/zappelig, 1 = ruhig/träge
    bool pitchBend = false;        // feine Tonhöhe als Pitch-Bend (±2 Halbtöne)
    bool dynamicVelocity = true;   // Anschlagstärke aus dem Pegel
    int octave = 0;                // Transponieren in Oktaven
    int root = 0, scale = 0;       // Tonart zum Einrasten (scale 0 = chromatisch = aus)
    float retuneMs = 0.0f;         // nur mit Tonart: 0 = harte Noten ohne Pitch-Bend, mehr = Stimme gleitet per
                                   // Pitch-Bend in dieser Zeit auf den Ton der Tonart (wie Auto-Tune, Vibrato bleibt teils)
    int channel = 1;
};

class LiveNoteEngine
{
public:
    void prepare (double sampleRate, const LiveSettings&);
    void setSettings (const LiveSettings&) noexcept;
    void reset() noexcept;

    /** Analysiert einen Block (mono) und hängt die MIDI-Ereignisse an 'out' an (Positionen im Block). */
    void process (const float* mono, int numSamples, juce::MidiBuffer& out);

    /** Laufende Note beenden (z.B. Live-Modus aus). */
    void releaseNote (juce::MidiBuffer& out, int samplePosition);

    /** Ungefähre Erkennungszeit (Fenster + Stabilitätsprüfung) für die Anzeige. */
    double getEstimatedLatencySeconds() const noexcept;

    // Für die Oberfläche (von jedem Thread lesbar)
    std::atomic<float> displayFrequency { 0.0f }, displayLevelDb { -140.0f };
    std::atomic<int> displayNote { -1 };   // klingende Note (inkl. Oktave), -1 = keine

private:
    void handleFrame (const PitchFrame&, int samplePosition, juce::MidiBuffer& out);
    int chooseNote (float midi) const noexcept;
    int velocityFor (float levelDb) const noexcept;
    void startNote (int note, float levelDb, juce::MidiBuffer& out, int pos);
    void stopNote (juce::MidiBuffer& out, int pos);
    void sendBend (float offsetSemitones, juce::MidiBuffer& out, int pos, bool force);
    bool bendActive() const noexcept;
    float bendOffset (float deviation, bool noteStart) noexcept;
    float medianOfHistory() const noexcept;

    LivePitchTracker tracker;
    LiveSettings settings;
    double sampleRate = 48000.0;

    // abgeleitet aus stability
    int onFrames = 3, changeFrames = 8, offFrames = 20;
    float hysteresis = 0.3f;

    static constexpr int historySize = 5;
    float history[historySize] {};
    int historyCount = 0, historyPos = 0;

    int activeNote = -1;        // ohne Oktave (Rohwert, für die Hysterese)
    int soundingNote = -1;      // tatsächlich gesendete Note
    int onCounter = 0, changeCounter = 0, offCounter = 0, changeCandidate = -1;
    float smoothedMidi = 0.0f;
    int lastBend = 8192;
    float retuneCorrection = 0.0f;   // langsamer Anteil der Abweichung, der weggezogen wird (Retune)
};
}
