#pragma once

/*
    Beatbox -> Drum-MIDI.

      Einsatz      schnelle gegen langsame Hüllkurve (+9 dB Sprung über dem Pegel-Gate), danach 70 ms Sperre
      Merkmale     die ersten 14 ms nach dem Einsatz: Energie in drei Bändern (tief < 200 Hz, mitte 300-3000 Hz,
                   hoch > 5 kHz) und Nulldurchgänge
      Einordnung   ohne Einlernen feste Regeln (hoch -> Hi-Hat, tief -> Kick, sonst Snare); nach dem Einlernen
                   (jeder Laut ein paar Mal) der nächste gelernte Mittelpunkt
      Ausgabe      Note-On mit Anschlag aus dem Spitzenpegel, Note-Off nach 60 ms

    Latenz: Einsatz + 14 ms Merkmalsfenster. Echtzeitfest: Speicher nur in prepare().
*/

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <atomic>

namespace hb
{
namespace beatbox
{
    enum Sound { kick = 0, snare, hihat, numSounds };

    /** Wörterbuch-Schlüssel der Laute (Source/Strings.cpp). */
    const char* const* soundNames();

    constexpr int numFeatures = 4;
    using Features = std::array<float, numFeatures>;

    /** Gelernte Mittelpunkte (einer je Laut); count = Anzahl der Beispiele. */
    struct Profile
    {
        std::array<Features, numSounds> centre {};
        std::array<int, numSounds> count {};
        bool isComplete() const noexcept { return count[0] > 0 && count[1] > 0 && count[2] > 0; }
        juce::String toString() const;
        static Profile fromString (const juce::String&);
    };
}

struct BeatboxSettings
{
    float gateDb = -45.0f;               // darunter löst nichts aus
    int channel = 10;
    std::array<int, beatbox::numSounds> notes { 36, 38, 42 };   // GM: Kick, Snare, geschlossene Hi-Hat
    bool dynamicVelocity = true;
};

class BeatboxDetector
{
public:
    void prepare (double sampleRate);
    void setSettings (const BeatboxSettings&) noexcept;
    void reset() noexcept;

    /** Analysiert einen Block (mono) und hängt die Drum-Noten an 'out' an. */
    void process (const float* mono, int numSamples, juce::MidiBuffer& out);

    /** Klingende Drum-Noten sofort beenden. */
    void releaseAll (juce::MidiBuffer& out, int samplePosition);

    // Einlernen: solange learnSound >= 0, wird jeder Treffer diesem Laut zugeordnet und in das Profil gemittelt.
    void setLearning (int sound) noexcept           { learnSound = sound; }
    int getLearning() const noexcept                { return learnSound; }
    void setProfile (const beatbox::Profile& p);
    beatbox::Profile getProfile() const;
    void clearProfile();

    /** Einordnung eines Merkmalsvektors (für Tests und die Anzeige). */
    int classify (const beatbox::Features&) const noexcept;

    double getLatencySeconds() const noexcept       { return windowSeconds; }

    // Anzeige (von jedem Thread lesbar): letzter Treffer
    std::atomic<int> lastSound { -1 }, hitCounter { 0 }, learnedHits { 0 };
    std::atomic<float> lastVelocity { 0.0f }, displayLevelDb { -140.0f };

private:
    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        float process (float x) noexcept
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void reset() noexcept { z1 = z2 = 0.0f; }
        void setLowPass (double sr, double f, double q);
        void setHighPass (double sr, double f, double q);
    };

    void finishHit (int samplePosition, juce::MidiBuffer& out);

    double sampleRate = 48000.0, windowSeconds = 0.014;
    BeatboxSettings settings;

    Biquad dcBlock, lowLp, midHp, midLp, highHp;
    float fastEnv = 0.0f, slowEnv = 0.0f, fastAttack = 0, fastRelease = 0, slowCoeff = 0;
    int refractory = 0, refractorySamples = 0;

    // laufendes Merkmalsfenster
    bool collecting = false;
    int windowLeft = 0, windowSamples = 0;
    double eLow = 0, eMid = 0, eHigh = 0, eAll = 0;
    int zeroCrossings = 0;
    float lastSample = 0.0f, peak = 0.0f;

    // klingende Note
    int noteOffLeft = 0, soundingNote = -1, noteLengthSamples = 0;
    float levelDisplay = 0.0f;

    int learnSound = -1;
    beatbox::Profile profile;
    juce::SpinLock profileLock;
};
}
