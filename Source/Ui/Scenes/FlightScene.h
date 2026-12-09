#pragma once

/*
    Critter Band, Hummingbird · Live: Szene "Flug" (Design-Handoff §5.1, Main.dc.html).
    Nur das innere Szenenfeld; Kartenrahmen, Titel und Latenz-Chip malt die Seite.
*/

#include <juce_gui_basics/juce_gui_basics.h>
#include <array>
#include "PitchWindow.h"

namespace cb
{
/** Hummingbird · Live: Tonhöhen-Bahn über anderthalb Oktaven, die dem Gesang weich folgt (PitchWindow), Hilfslinie
    je Halbton, Tonart-Zeilen zart blau hinterlegt, C-Labels links (wandern mit), Kolibri auf Höhe der gesungenen Note (ease-out 160 ms, Neigung -12°/+10° je Richtung),
    Flügel 70 ms (singt) / 450 ms (Ruhe), "bob" ±3 px 1.6 s, Notenschild (#16181B, weiß 12/700) rechts am Kolibri,
    Spur aus kurzen Strichen (8x6, alle 7 px nach links, ~62 Schritte, Blau #1E88E5 -> Violett rgb(142,79,224), ausblendend),
    Blume rechts unten (150x120). Hintergrund linear-gradient(#F5FBF9, #EEF4FB 70%, #ECF1F8), Radius 12.
    Nur das innere Szenenfeld; Kartenrahmen, Titel "Flug" und Latenz-Chip malt die Seite. */
class FlightScene : public juce::Component
{
public:
    FlightScene();

    void setKey (int root, int scaleType);
    /** Gesungene (ggf. eingerastete) Note für die Anzeige, -1 = Stille. Wird mit ~60 Hz gesetzt. */
    void setNote (int midiNote);
    /** ~60 Hz: Animation + Spur (ein Spur-Schritt alle 95 ms wie im Entwurf, dazwischen gleitend). */
    void tick (double timeSeconds);
    void paint (juce::Graphics&) override;

    /** Sichtbarer Tonbereich (folgt dem Gesang; "Fest" = setFollow (false)). */
    PitchWindow& pitchWindow() noexcept          { return window; }
    const PitchWindow& pitchWindow() const noexcept { return window; }

private:
    PitchWindow window { 19.0f, 3.0f, 60.0f };
    static constexpr int trailLength = 62;
    static constexpr double stepSeconds = 0.095;

    float laneY (float note) const;           // Bahn-Mitte in px (Entwurf: 3.4 % + (hi-n)/(hi-lo) * 83 %)
    float targetYFraction() const;            // Ziel in Anteilen der Höhe
    void startMove (double now);

    int root = 0, scale = 1;
    int note = -1;
    int shownNote = -1;       // letzter gesungener Ton (Schild blendet mit ihm aus)
    float tiltTarget = 0.0f;
    double tiltSince = 0.0;

    // Höhe (Anteil der Höhe), ease-out 160 ms
    double moveStart = 0.0;
    float yFrom = 0.0f, yTo = 0.0f, yNow = 0.0f;
    bool yInit = false;

    // Spur: Ringpuffer der Noten (-1 = Stille), neuester zuletzt
    std::array<int, trailLength> hist {};
    int histCount = 0, histHead = 0;
    double lastStep = 0.0;
    float stepFrac = 0.0f;

    double lastTime = -1.0, now = 0.0;
    float wingPhase = 0.0f;   // 0..2 (hin und zurück)
    float tilt = 0.0f, tagAlpha = 0.0f;

    int histAt (int age) const;   // age 0 = neuester Eintrag

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FlightScene)
};
}
