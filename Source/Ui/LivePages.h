#pragma once

/* Critter Band · Live (HANDOFF §5): je Tier Szene (links, flexibel) + rechte Spalte 300 px, darunter drei Karten. */

#include "../PluginProcessor.h"
#include "Controls.h"
#include "Scenes/FlightScene.h"
#include "Scenes/SwarmScene.h"
#include "Scenes/PondScene.h"

namespace cb
{
/** Taste "● Live  [Schalter]" oben in der rechten Spalte. */
class LiveKey : public Clickable
{
public:
    LiveKey();
    void attach (juce::RangedAudioParameter&);
    bool isOn() const noexcept                   { return on; }
    juce::Colour ledColour { colour::live };
    void paint (juce::Graphics&) override;

private:
    bool on = true;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

/** Flacher waagrechter Schieber (Retune): Spur 4 px, Wert in der Akzentfarbe, weißer Knopf mit Rand. */
class FlatSlider : public juce::Slider
{
public:
    FlatSlider();
    void setAnimal (Animal a)                    { animal = a; repaint(); }
    void paint (juce::Graphics&) override;
private:
    Animal animal = Animal::hummingbird;
};

/** Tonart-Karte (Hummingbird und Bee gleich): Einrasten, Grundton, Tonleiter, Retune. Liegt im Kartenkörper. */
class KeyCardContent : public juce::Component
{
public:
    KeyCardContent (juce::AudioProcessorValueTreeState&, Animal);
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    Toggle snap { "cb.key.snap" };
    RootPicker root;
    ScalePicker scale;
    FlatSlider retune;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> retuneAttachment;
};

/** Basis der Live-Seiten: zeichnet Karten (Rahmen, Titel, Nummernkreise). */
class LivePageBase : public juce::Component
{
public:
    explicit LivePageBase (HummingbirdProcessor& p, Animal a) : processor (p), animal (a) {}
    virtual void tick (double timeSeconds) = 0;
    /** Nur für Bildschirmfotos (HB_DEMO): fester Zustand wie im Entwurf. */
    bool demo = false;
    void paint (juce::Graphics&) override;
    void resized() override;

protected:
    /** Bereiche: Szenen-Karte, rechte Spalte, drei Karten. cardHeight = feste Höhe der unteren Karten. */
    /** Karten firstCard .. firstCard+count-1 unten; sideFull: rechter Rahmen über die volle Höhe, die Karten nur
        unter der Szene (Hummingbird und Bee: gleiches Grundraster). */
    void layout (int cardHeight, int firstCard = 0, int count = 3, bool sideFull = false);
    virtual void layoutContent() = 0;
    virtual juce::String sceneTitle() const = 0;
    virtual void paintSceneChip (juce::Graphics&, juce::Rectangle<float> chipArea) = 0;
    virtual juce::String cardTitle (int index) const = 0;

    HummingbirdProcessor& processor;
    Animal animal;
    juce::Rectangle<int> sceneCard, sideCard, cards[3];
    int cardHeight = 198, firstCard = 0, cardCount = 3;
    juce::Rectangle<int> inner (juce::Rectangle<int> card) const { return card.reduced (14, 12); }
    juce::Rectangle<int> sceneArea() const;   // Feld unter dem Kartentitel
    juce::Rectangle<int> cardBody (int i) const { return inner (cards[i]).withTrimmedTop (34); }

    /** Knopf "Folgen | Fest" neben dem Szenentitel (Hummingbird, Bee): der Tonbereich folgt dem Gesang oder bleibt
        stehen. Gilt für beide Tiere und die Piano-Roll (uiState "pitchFollow"). */
    void addFollowButton (PitchWindow&);
    /** Jedes Bild: Schalter aus dem uiState übernehmen. */
    void syncFollow();
    Button followButton { {}, Button::Style::soft };
    PitchWindow* followWindow = nullptr;
};

//==============================================================================
class HummingbirdLive : public LivePageBase
{
public:
    explicit HummingbirdLive (HummingbirdProcessor&);
    void tick (double) override;
    void paint (juce::Graphics&) override;

private:
    void layoutContent() override;
    juce::String sceneTitle() const override;
    void paintSceneChip (juce::Graphics&, juce::Rectangle<float>) override;
    juce::String cardTitle (int index) const override;

    FlightScene scene;
    LiveKey liveKey;
    Segmented react { { "choice.react.fast", "choice.react.medium", "choice.react.calm" } };   // Gleiten: Reaktion
    std::unique_ptr<juce::ParameterAttachment> reactAttachment;
    KeyCardContent keyCard { processor.params, Animal::hummingbird };
    Toggle dynamic { "cb.sound.dynamics" }, bend { "cb.sound.bend" };
    Stepper octave;

    int shownNote = -1, latencyMs = 0;
    double demoClock = 100.0;
    float cents = 0.0f, shownCents = 0.0f;
};

//==============================================================================
class BeeLive : public LivePageBase
{
public:
    explicit BeeLive (HummingbirdProcessor&);
    void tick (double) override;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override  { hoverCell = -1; repaint(); }

private:
    void layoutContent() override;
    juce::String sceneTitle() const override;
    void paintSceneChip (juce::Graphics&, juce::Rectangle<float>) override;
    juce::String cardTitle (int index) const override;
    juce::Rectangle<int> chordBox() const;
    juce::Rectangle<int> paletteArea() const;
    juce::Rectangle<int> soundArea() const;   // Klang (Bass, Melodie) unten im rechten Rahmen
    juce::Rectangle<int> sungArea() const;    // gesungene Note unter der Akkord-Box
    juce::Rectangle<float> paletteCell (int i) const;
    int paletteCellAt (juce::Point<float>) const;
    void pickPalette (int rootPc, int type);
    void stepVoicing (int delta);

    SwarmScene scene;
    LiveKey liveKey;
    Segmented paletteMode { { "cb.bee.palKey", "cb.bee.palAll" } };
    KeyCardContent keyCard { processor.params, Animal::bee };
    Segmented notes { { "3", "4" } };
    Button voicingPrev, voicingNext;
    Stepper octave;
    Toggle bass { "cb.bee.bass" }, melody { "cb.bee.melody" };
    Segmented react { { "choice.react.fast", "choice.react.medium", "choice.react.calm" } };   // Gleiten: Akkord-Reaktion
    std::unique_ptr<juce::ParameterAttachment> voicingAttachment, typeAttachment, reactAttachment;

    // gezeigter Akkord (hält den letzten)
    int currentSung = -1;   // gerade gesungen (-1 = Stille), groß unter dem Akkord
    int chordRoot = 0, chordType = 0, sungNote = -1, freeRoot = 9, freeType = 1, hoverCell = -1;
    std::vector<int> tones;
};

//==============================================================================
class FrogLive : public LivePageBase
{
public:
    explicit FrogLive (HummingbirdProcessor&);
    void tick (double) override;
    void paint (juce::Graphics&) override;

private:
    void layoutContent() override;
    juce::String sceneTitle() const override;
    void paintSceneChip (juce::Graphics&, juce::Rectangle<float>) override;
    juce::String cardTitle (int index) const override;
    void startLearning (int sound);

    PondScene scene;
    DrumPads pads;
    LiveKey liveKey;
    Button learn[3];
    Stepper notes[3];
    int lastHit = 0, learning = -1, learnedAtStart = 0;
    double learnStarted = 0.0, now = 0.0;
};
}
