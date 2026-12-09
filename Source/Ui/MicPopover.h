#pragma once

/*
    Mikrofon (Knopf in der Kopfzeile, gilt für alle Tiere): Pegel, kurzes Kalibrieren und die Mikro-Einstellungen,
    die früher in Karte ① von Hummingbird und Frog lagen.

    Kalibrieren: 2 s still sein (Grundrauschen), dann 3 s singen oder beatboxen. Daraus werden die Empfindlichkeit
    für Singen ("gate") und Beatbox ("beatGate") und die Stimmlage ("range", aus der tiefsten gesungenen Tonhöhe)
    gesetzt. Es sind normale Parameter: sie werden mit den Einstellungen gespeichert.
*/

#include "../PluginProcessor.h"
#include "Controls.h"

namespace cb
{
/** Ergebnis einer Kalibrierung (rein rechnerisch, testbar). */
struct MicCalibration
{
    bool ok = false;
    float gateDb = -45.0f, beatGateDb = -40.0f;
    int range = -1;   // -1 = keine Tonhöhe erkannt, Stimmlage bleibt
    float noiseDb = -140.0f, voiceDb = -140.0f;

    /** levels in dB (Stille, dann Stimme), freqs in Hz (nur erkannte, > 0). */
    static MicCalibration compute (std::vector<float> quietLevels, std::vector<float> voiceLevels, std::vector<float> freqs);
};

/** Mikro-Knopf in der Kopfzeile: Mikro-Symbol und kleine LED (grün = über der Schwelle). */
class MicButton : public Clickable
{
public:
    void setLevel (float db, float gateDb);
    void setOpen (bool o)                        { open = o; repaint(); }
    void paint (juce::Graphics&) override;

private:
    float level = -140.0f, gate = -45.0f;
    bool open = false;
};

class MicPopover : public PopoverPanel,
                   private juce::Timer
{
public:
    MicPopover (HummingbirdProcessor&, Animal);
    ~MicPopover() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    enum class Step { idle, quiet, voice, done, failed };
    void timerCallback() override;
    void start();
    void finish();
    void setParam (const char* id, float value);
    juce::Rectangle<float> meterArea() const;

    HummingbirdProcessor& processor;
    Animal animal;
    Button calibrate { "cb.mic.calibrate", Button::Style::ink };
    Segmented range { { "hb.range.low", "hb.range.mid", "hb.range.high" } };
    Knob gate { "hb.knob.gate" }, steady { "cb.knob.steady" }, beatGate { "cb.mic.beatGate" };
    Toggle beatDynamic { "cb.mic.beatDynamic", true };

    Step step = Step::idle;
    double stepStart = 0.0;
    float shownLevel = -140.0f;
    std::vector<float> quietLevels, voiceLevels, freqs;
    MicCalibration result;
    int calibrateTop = 0, manualTop = 0;
};
}
