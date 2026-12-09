#pragma once

/*
    Critter Band, Bee · Live: Szene "Schwarm" (Design-Handoff §5.2, Bee.dc.html).
    Nur das innere Szenenfeld; Kartenrahmen, Titel und Qualitäts-Chip malt die Seite.
*/

#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>
#include <array>
#include "PitchWindow.h"

namespace cb
{
/** Bee · Live: Wabenhintergrund (zart, unten rechts Waben), dashed Lanes je C und G im sichtbaren Tonbereich (folgt den
    klingenden Akkordtönen und dem Gesang weich, PitchWindow), pro Akkordton eine
    Biene auf der Höhe ihres Tons mit Label-Pille (rgba(22,24,27,.82), weiß 11/700), gestrichelte Verbindungslinie,
    Körperfarbe + Tanz nach Qualität (Dur kreisen 1.4 s, Moll wiegen 1.8 s, Vermindert zittern 0.22 s; Werte aus den
    @keyframes in Bee.dc.html), Flügel summen (scaleY 1 -> 0.4). 4. Ton (Septime) in #33C8A8.
    Bass an: keine eigene Figur, die Basstaste leuchtet in Honigbraun (unter dem Bereich: Schild unten an der Klaviatur). Chip mit Mini-Kolibri
    und dem gerade geltenden gesungenen Ton. Aus: Bienen ruhen unten (Animation 'rest'), Labels ausgeblendet. */
class SwarmScene : public juce::Component
{
public:
    SwarmScene();

    /** tones: MIDI-Noten aufsteigend (2..4), quality 0 Dur / 1 Moll / 2 Vermindert, bassNote -1 = ohne Bass. */
    void setChord (const std::vector<int>& tones, int quality, int bassNote);
    void setSungNote (int midiNote);   // -1 = Stille (Chip zeigt "–")
    void setActive (bool on);
    /** Tonart für die Klaviatur links (Skalentöne hell). */
    void setKey (int root, int scaleType)        { if (root != keyRoot || scaleType != keyScale) { keyRoot = root; keyScale = scaleType; repaint(); } }
    /** Klingt der Akkord gerade? Nur dann legen die Bienen Notenblöcke ab (Spur wie beim Kolibri). */
    void setSounding (bool on)                   { sounding = on; }
    void tick (double timeSeconds);
    /** Ziel-Höhen der Bienen (Anteil der Höhe), für Tests. */
    std::vector<float> beeTargetHeights() const  { std::vector<float> v; for (const auto& b : bees) v.push_back (b.to.y); return v; }
    void paint (juce::Graphics&) override;

    /** Sichtbarer Tonbereich (folgt Akkord und Gesang; "Fest" = setFollow (false)). */
    PitchWindow& pitchWindow() noexcept          { return window; }
    const PitchWindow& pitchWindow() const noexcept { return window; }

private:
    PitchWindow window { 24.0f, 2.5f, 70.0f };
    float yFraction (float note) const;
    /** Position einer Biene (linke obere Ecke der 64 x 52-Box) in Anteilen von Breite/Höhe, mit Übergang. */
    struct Bee
    {
        int note = 60;
        juce::Point<float> from, to, pos;
        double start = -10.0;
        float alpha = 0.0f;   // Einblenden neuer Bienen
    };

    juce::Point<float> targetFor (int index, int count, int note) const;
    void retarget();
    float laneY (int note) const;   // px

    std::vector<Bee> bees;
    // Spur: je Schritt (95 ms) die klingenden Akkordtöne; wandert nach links und blendet aus
    static constexpr int trailLength = 70;
    static constexpr double trailStep = 0.095;
    std::array<std::array<int, 4>, trailLength> trail {};
    int trailHead = 0;
    double lastTrailTime = -1.0;
    bool sounding = false;
    float columnX() const;   // px: x der Spur-Anker (Bienen-Gruppe)
    std::vector<int> chord { 69, 72, 76 };
    int quality = 1, bass = -1, sung = -1, keyRoot = 0, keyScale = 1;
    bool active = true;
    float labelAlpha = 1.0f, bassAlpha = 0.0f;
    double lastTime = -1.0, now = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SwarmScene)
};
}
