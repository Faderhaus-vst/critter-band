#pragma once

/*
    High-Effort-Modus: eine fertige Aufnahme in Ruhe in Noten verwandeln.

      1. Vorfiltern (vorwärts + rückwärts, ohne Phasenversatz) und auf ~16 kHz herunterrechnen
      2. Alle 5 ms YIN mit großem Fenster; statt einer festen Schwelle bekommt jede Mulde eine
         Wahrscheinlichkeit (pYIN, Mauch & Dixon 2014)
      3. Hidden-Markov-Modell über Tonhöhe (20-Cent-Raster) x stimmhaft/stimmlos, Viterbi-Pfad:
         glatte Tonhöhenkurve ohne Oktavsprünge
      4. Stimmungsausgleich: singt man insgesamt etwas zu tief/hoch, wird das herausgerechnet
      5. Segmentierung: Halbtöne mit Hysterese, kurze Ausreißer (Vibrato, Glides) werden der
         Nachbarnote zugeschlagen, neue Silben auf gleicher Tonhöhe über Pegel-Einbrüche getrennt
*/

#include <vector>
#include <functional>

namespace hb
{
struct TimedNote
{
    int pitch = 60;
    double start = 0.0, end = 0.0;   // Sekunden
    int velocity = 100;
};

struct PitchPoint
{
    double time = 0.0;
    float midi = -1.0f;      // < 0 = stimmlos
    float levelDb = -140.0f;
};

struct TranscribeSettings
{
    float minFrequency = 60.0f;
    float maxFrequency = 1400.0f;
    float gateDb = -50.0f;            // leiser = Stille
    float minNoteSeconds = 0.07f;     // kürzere Noten werden zusammengefasst/verworfen
    float splitDb = 7.0f;             // Pegel-Einbruch, der eine neue Silbe markiert
    bool compensateTuning = true;
};

struct TranscribeResult
{
    std::vector<TimedNote> notes;
    std::vector<PitchPoint> curve;   // Tonhöhenkurve (für die Anzeige im Editor)
    float tuningCents = 0.0f;        // erkannte Verstimmung (wurde ausgeglichen)
    bool cancelled = false;
};

/** progress (0..1) liefert false zum Abbrechen. Läuft auf einem Hintergrund-Thread. */
TranscribeResult transcribe (const float* audio, int numSamples, double sampleRate, const TranscribeSettings&,
                             const std::function<bool (float)>& progress = {});
}
