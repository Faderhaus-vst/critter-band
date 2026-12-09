#pragma once

/*
    Critter Band, Frog · Live: Teich-Szene "Band" und die dunklen Drum-Pads (Design-Handoff §5.3 und §8, Frog.dc.html).
    Alles als Vektor gezeichnet (Pfade, Verläufe), keine Bitmaps. Ein Schlag-Tick = 60 ms.
*/

#include "../Critter.h"
#include <array>

namespace cb
{
/** Teich-Szene "Band": Himmel, Sonne, Wolken, Vögel, Baumreihe, Hügel, Ufer, Wasser, Rohrkolben, Seerosen,
    drei Frösche (Kick, Snare, Hi-Hat) mittig auf je eigenem Seerosenblatt mit ihrem Instrument.
    Nur das innere, abgerundete Szenenfeld (Radius 12, clipt selbst); Kartenrahmen und Titel malt die Seite.
    Horizontal relativ zur Breite, vertikal relativ zur Höhe (Ufer bei 30 %), Frösche skalieren mit der Höhe. */
class PondScene : public juce::Component
{
public:
    PondScene();

    /** Instrument getroffen: 0 Kick, 1 Snare, 2 Hi-Hat; velocity 0..1. Frosch schlägt (Pose ~4 Ticks), Augen zu "^ ^",
        Maul rund offen, Fell/Becken blitzt, Blatt vibriert ~6..12 Ticks (seitlich wackeln, stauchen, ausklingen),
        weißer Ring im Wasser. Frösche springen NIE. */
    void hit (int instrument, float velocity);
    /** ~60 Hz vom Editor (nur wenn sichtbar, nicht minimiert). timeSeconds läuft monoton. Animationen (Wolken ±14 px
        in 20–26 s, Glanzlinien ±12 px in 4–5 s, Schlag-Ticks à ~60 ms) daraus ableiten, dann repaint(). */
    void tick (double timeSeconds);
    /** Live aus: Szene ruhig (keine Schläge), sonst gleich. */
    void setActive (bool on);
    void paint (juce::Graphics&) override;

    /** Schlag-Animation (auch für Tests): jeder Treffer startet einen neuen Schlag. strikeAmount 1 = Arm auf dem
        Instrument, 0 = ausgeholt/Ruhe; die Schlagdauer passt sich dem Abstand zum vorigen Treffer an. */
    int strikeCount (int instrument) const noexcept     { return hits[(size_t) juce::jlimit (0, 2, instrument)].count; }
    float strikeAmount (int instrument) const noexcept;
    /** Augen zu: beim Schlag und solange eine schnelle Folge läuft. */
    bool eyesClosed (int instrument) const noexcept;

private:
    struct Hit
    {
        double time = -1.0e9;
        float velocity = 1.0f;
        double duration = 0.24;   // Dauer dieses Schlags (s): kürzer bei schneller Folge
        double interval = 1.0e9;  // Abstand zum vorigen Treffer (s)
        int count = 0;            // Schläge insgesamt (Snare: Arme abwechselnd)
    };

    /** Alter des letzten Schlags in Ticks (60 ms), groß wenn keiner. */
    double ageTicks (int instrument) const;
    void paintBackground (juce::Graphics&, float w, float h) const;
    void paintFrog (juce::Graphics&, int idx, juce::AffineTransform) const;

    std::array<Hit, 3> hits;
    double now = 0.0;
    bool active = true;
};

/** Dunkle Drum-Pads (rechte Spalte): Kick über 2 Spalten oben, Snare und Hi-Hat darunter. Pad #1F2328, Name + "36 · C3",
    LED oben rechts (#454B54 aus). Treffer: radiales Aufleuchten in der Instrumentfarbe (Kick #E5445F, Snare #1E88E5,
    Hi-Hat #E0A526) ~4 Ticks mit 80-ms-Übergang, Pad sinkt 2 px ein. Siehe Frog.dc.html und Referenzbild.
    Wichtig fürs Layout: Der Leuchtschein ragt wie im Entwurf über die Pads hinaus. Die Pads liegen deshalb um
    glowMargin (10 px) eingerückt in der Komponente: Bounds = Pad-Raster + 10 px ringsum geben. */
class DrumPads : public juce::Component
{
public:
    void hit (int instrument, float velocity);
    void tick (double timeSeconds);
    void setNotes (int kickNote, int snareNote, int hatNote);   // Anzeige "36 · C3" via cb::noteName
    std::function<void (int instrument)> onPadPressed;          // Klick auf ein Pad (Vorhören/Auslösen)
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    static constexpr float glowMargin = 10.0f;

    juce::Rectangle<float> padBounds (int instrument) const;
    int padAt (juce::Point<float>) const;
    float level (int instrument) const;   // 0..1 Aufleuchten (Rampe 80 ms rein, 4 Ticks halten, 80 ms raus)

    std::array<double, 3> hitTime { -1.0e9, -1.0e9, -1.0e9 };
    std::array<int, 3> notes { 36, 38, 42 };
    double now = 0.0;
    int pressed = -1;
};
}
