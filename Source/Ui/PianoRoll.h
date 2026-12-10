#pragma once

/*
    Piano-Roll (Hummingbird und Bee, HANDOFF §6): Noten ansehen und bearbeiten.
      Klick auf leere Stelle  Note setzen (am Raster), dabei nach rechts ziehen = Länge (Edit Mode)
      Klick auf Note       Note wählen (Umschalt = hinzufügen); Umschalt/Strg + Ziehen im Leeren = Rahmen
      Ziehen               verschieben (Zeit am Raster, Tonhöhe in Halbtönen)
      rechter Rand ziehen  Länge ändern
      Doppelklick          Note löschen
      Rechte Taste ziehen  Radiergummi: löscht jede Note, über die man fährt (ein Undo-Schritt)
      Rechtsklick / Entf   löschen
      Pfeil hoch/runter    transponieren (Umschalt = Oktave)
      Strg+A / Strg+Z / Strg+Y
      Mausrad              hoch/runter, Umschalt = seitlich, Strg = Zoom, Alt = Zeilenhöhe
      Lineal anklicken     Startpunkt fürs Abspielen
    Bee (Modus chords): Akkordleiste über der Roll (ein Block pro Note), Akkordtöne gelb unter der Melodie;
    ein Klick auf einen Block oder Akkordton wählt den Akkord (noch einmal = abwählen); einen gelben Akkordton
    hoch/runter ziehen verschiebt ihn einzeln (rastet in die Tonart ein), die Akkordleiste nennt den neuen Akkord.
*/

#include "../PluginProcessor.h"
#include "Critter.h"

class PianoRoll : public juce::Component,
                  private juce::ScrollBar::Listener
{
public:
    enum class Mode { melody, chords };
    PianoRoll (HummingbirdProcessor&, Mode);
    ~PianoRoll() override;

    void refresh();
    void zoomToFit();

    void setGrid (double beats)                 { grid = beats; }
    double getGrid() const noexcept             { return grid; }
    /** Schlag an einer Stelle (Komponenten-Koordinaten), -1 außerhalb der Notenfläche (MIDI ablegen). */
    double beatAtPoint (juce::Point<float> p) const noexcept   { return rollArea().contains (p) ? juce::jmax (0.0, beatForX (p.x)) : -1.0; }
    /** Ablage-Marke: x eines Schlags und die Notenfläche (Komponenten-Koordinaten). */
    float xAtBeat (double beat) const noexcept   { return xForBeat (beat); }
    juce::Rectangle<float> noteArea() const noexcept { return rollArea(); }
    double getStartBeat() const noexcept        { return startBeat; }
    void setPlayhead (double beat, bool visible);
    void setRecording (bool active, double headBeat, double seconds);
    void pushRecordingPoint (double beat, float midi);   // midi <= 0 = Pause
    /** Zeit für die Animation des Kolibris am Abspielkopf. */
    void setTime (double seconds);   // ~60 Hz: Animation, Tonbereich folgt beim Aufnehmen weich (0,35 s)
    /** Oberster sichtbarer Ton (für Tests). */
    double getTopPitch() const noexcept         { return topPitch; }
    double getVisibleRows() const;

    std::vector<int> getSelectedOrAll() const;
    bool hasSelection() const;

    // Akkorde (Bee)
    std::vector<int> getSelectedChords() const  { return selectedChords; }
    void setSelectedChords (std::vector<int>);
    std::function<void()> onChordSelectionChanged;
    std::function<void()> onGenerate;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    std::function<void()> onSelectionChanged;

    static constexpr int keyboardWidth = 56, rulerHeight = 24, stripHeight = 28, scrollSize = 10;
    static constexpr int lowestPitch = 24, highestPitch = 108;

private:
    enum class Drag { none, move, resize, select, ruler, create, erase, chordTone, scrollPitch };
    int headerHeight() const noexcept           { return rulerHeight + (mode == Mode::chords ? stripHeight : 0); }
    float xForBeat (double beat) const noexcept;
    double beatForX (float x) const noexcept;
    float yForPitch (int pitch) const noexcept;
    int pitchForY (float y) const noexcept;
    juce::Rectangle<float> noteBounds (const hb::Note&) const noexcept;
    juce::Rectangle<float> noteBounds (int pitch, double start, double length) const noexcept;
    juce::Rectangle<float> rollArea() const noexcept;
    juce::Rectangle<float> stripArea() const noexcept;
    juce::Rectangle<float> chordBlock (const hb::ChordEvent&) const noexcept;
    juce::Rectangle<float> generateHint() const noexcept;
    int noteAt (juce::Point<float>, bool& onRightEdge) const;
    int chordAt (juce::Point<float>) const;      // Block in der Leiste oder Akkordton in der Roll
    int chordToneAt (juce::Point<float>, int& pitch) const;   // nur Akkordtöne in der Roll
    int dragChord = -1, dragTonePitch = -1;
    std::vector<int> dragToneOrigin;
    double snap (double beat) const noexcept;
    int snapPitch (int pitch) const;
    void commit (const juce::String& actionName);
    void toggleChord (int index);
    void updateScrollBars();
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    void clampView();
    double barLength() const;

    void paintRows (juce::Graphics&, juce::Rectangle<float> area, int keyRoot, int keyScale);
    void paintKeyboard (juce::Graphics&, int keyRoot, int keyScale, const std::array<int, 128>& sounding);
    void paintRuler (juce::Graphics&, int keyRoot, int keyScale);
    void paintStrip (juce::Graphics&);
    void paintNote (juce::Graphics&, const hb::Note&, bool selected, bool hovered, bool active);

    HummingbirdProcessor& processor;
    Mode mode;
    /** Spur dieses Rolls: Melodie = Hummingbird (0), Akkorde = Bee (1). */
    int track() const noexcept                  { return mode == Mode::chords ? 1 : 0; }
    hb::NoteSequence working;
    std::vector<bool> selected;
    std::vector<int> selectedChords;
    double pixelsPerBeat = 60.0, scrollBeat = 0.0;
    float rowHeight = 20.0f;
    double topPitch = 72.0;
    /** Beim Aufnehmen folgt der Tonbereich dem Gesang (uiState "pitchFollow"): Ziel-Oberkante, < 0 = keins. */
    double followTop = -1.0, followTime = -1.0, dragTopStart = 0.0;
    double grid = 0.25;
    double startBeat = 0.0, playhead = 0.0, time = 0.0;
    bool playheadVisible = false;
    bool recordingActive = false;
    double recordHead = 0.0, recordSeconds = 0.0;
    std::vector<juce::Point<float>> recordTrail;
    int hoverNote = -1, hoverChord = -1, createdNote = -1;
    void eraseAlong (juce::Point<float> from, juce::Point<float> to);
    std::vector<juce::Rectangle<float>> erasedRects;   // Hervorhebung, was der Radiergummi gerade löscht
    juce::Point<float> lastErasePos;
    Drag drag = Drag::none;
    juce::Point<float> dragStart;
    std::vector<hb::Note> dragOrigin;
    juce::Rectangle<float> selectionRect;
    double dragBeatOffset = 0.0;
    bool dragChanged = false, fitOnResize = true;
    juce::ScrollBar horizontal { false }, vertical { true };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRoll)
};
