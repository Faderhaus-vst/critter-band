#pragma once

/* Critter Band · Aufnehmen (HANDOFF §2.2, §5): Werkzeugleiste (Transport | Tempo | Werkzeuge | flex | In die DAW)
   und der Editor des Tiers: Piano-Roll (Hummingbird), Akkordleiste + Roll + Akkord-Editor (Bee), Drum-Spuren (Frog). */

#include "PianoRoll.h"
#include "Controls.h"
#include "../Model/TapTempo.h"

namespace cb
{
/** "In die DAW": ziehen = MIDI-Datei ins Projekt, Klick = speichern. */
class DawButton : public Button
{
public:
    explicit DawButton (HummingbirdProcessor&);
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    static juce::File writeTempFile (HummingbirdProcessor&, int animal);
    /** Zuletzt herausgezogene Datei und ihr Tier (Ablegen auf dasselbe Tier wird ignoriert). */
    static inline juce::File lastDragFile;
    static inline int lastDragAnimal = -1;
    static hb::sequence::Channels channels (HummingbirdProcessor&);

private:
    HummingbirdProcessor& processor;
    bool dragging = false;
};

/** Tempo-Knopf in der Werkzeugleiste: zeigt den Wert ("96 BPM"), ein Klick öffnet das Tempo-Popover.
    Das Tempo gilt für alle Tiere (ein Wert im Prozessor, gespeichert mit den Einstellungen). */
class TempoButton : public Clickable
{
public:
    void setValue (double bpm, bool fromHost);
    void setOpen (bool o)                        { open = o; repaint(); }
    void paint (juce::Graphics&) override;
    static juce::String format (double bpm);

private:
    double value = 120.0;
    bool host = false, open = false;
};

/** Tempo-Popover: Eingabefeld (Enter übernimmt, Esc bricht ab, Pfeiltasten ±1), − / +, Tap-Tempo. */
class TempoPopover : public PopoverPanel,
                     private juce::TextEditor::Listener,
                     private juce::Timer
{
public:
    TempoPopover (HummingbirdProcessor&, Animal, std::function<void (double)> apply);
    ~TempoPopover() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void parentHierarchyChanged() override;
    bool keyPressed (const juce::KeyPress&) override;
    /** Klick daneben: ein gültiger, getippter Wert wird übernommen. */
    void commitTyped();
    /** Für Tests: Eingabefeld und Tap-Knopf. */
    juce::TextEditor& getEditor() noexcept       { return editor; }
    Button& getTapButton() noexcept              { return tap; }

private:
    void textEditorReturnKeyPressed (juce::TextEditor&) override;
    void textEditorEscapeKeyPressed (juce::TextEditor&) override;
    void timerCallback() override;
    void step (double delta);
    void showValue();
    void close();
    HummingbirdProcessor& processor;
    std::function<void (double)> apply;
    struct Editor : juce::TextEditor
    {
        std::function<bool (const juce::KeyPress&)> onKey;
        bool keyPressed (const juce::KeyPress& k) override { return (onKey && onKey (k)) || juce::TextEditor::keyPressed (k); }
    };
    Editor editor;
    Button minus, plus, tap { "cb.rec.tap" };
    hb::TapTempo tapTempo;
    bool typed = false;
};

/** Frog · Edit Mode: drei Spuren (Kick, Snare, Hi-Hat) im Raster, Treffer als Kreise. Klick ins Leere setzt einen Treffer,
    Ziehen verschiebt ihn (am Raster), Rechtsklick oder Doppelklick löscht; rechte Taste ziehen = Radiergummi. */
class DrumLanes : public juce::Component
{
public:
    explicit DrumLanes (HummingbirdProcessor&);
    void refresh();
    void setGrid (double g)                      { grid = g; repaint(); }
    void setPlayhead (double beat, bool visible) { playhead = beat; playing = visible; repaint(); }
    void setRecording (bool active, double beat) { recording = active; recordHead = beat; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void resized() override                      { repaint(); }
    /** Schlag an einer Stelle (Komponenten-Koordinaten), -1 links neben den Spuren (MIDI ablegen). */
    double beatAtPoint (juce::Point<float> p) const   { return p.x >= labelWidth ? juce::jmax (0.0, beatAt (p.x)) : -1.0; }
    float xAtBeat (double beat) const                 { return xForBeat (beat); }

private:
    int laneAt (float y) const;
    juce::Rectangle<float> laneArea (int lane) const;
    float xForBeat (double) const;
    double visibleBeats() const;
    int noteFor (int lane) const;
    int hitAt (juce::Point<float>) const;
    int hitAt (juce::Point<float>, const std::vector<hb::Note>& drums) const;
    void eraseAlong (juce::Point<float> from, juce::Point<float> to);
    bool erasing = false;
    juce::Point<float> lastErasePos;
    std::vector<juce::Rectangle<float>> erasedRects;
    double beatAt (float x) const;
    hb::NoteSequence working;
    int dragIndex = -1;
    bool dragMoved = false;
    HummingbirdProcessor& processor;
    double grid = 0.25, playhead = 0.0, recordHead = 0.0;
    bool playing = false, recording = false;
    static constexpr float labelWidth = 110.0f;
};

/** Bee · Akkord-Editor rechts (300 px). */
class ChordEditor : public juce::Component
{
public:
    ChordEditor (HummingbirdProcessor&, PianoRoll&);
    void selectionChanged();
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hoverType = -1; repaint(); }

private:
    juce::Rectangle<float> typeCell (int t) const;
    void apply (int root, int type);
    void preview();
    HummingbirdProcessor& processor;
    PianoRoll& roll;
    Button all { "cb.bee.all" }, none { "cb.bee.none" }, erase { "cb.bee.delete" };
    Toggle keyOnly { "cb.bee.keyOnly" };
    Segmented notes { { "3", "4" } };   // Töne pro Akkord inklusive Melodie
    std::unique_ptr<juce::ParameterAttachment> typeAttachment;
    int notesTop = 0;
    std::unique_ptr<RootPiano> piano;
    int sameRoot = -1, sameType = -1, firstRoot = -1, firstType = -1, hoverType = -1;
    int typesTop = 0;
};

//==============================================================================
class RecordView : public juce::Component,
                   private juce::ChangeListener
{
public:
    RecordView (HummingbirdProcessor&, Animal);
    ~RecordView() override;
    void tick (double timeSeconds);   // ~30 Hz
    void paint (juce::Graphics&) override;
    void resized() override;
    void languageChanged();
    void showTempoPopover();
    void showKeyFinder();
    /** MIDI ablegen: Schlag unter dem Punkt (Koordinaten dieser Ansicht), -1 außerhalb der Spur; Raster der Spur. */
    double dropBeatAt (juce::Point<int>) const;
    double getGridBeats() const noexcept         { return gridBeats; }
    /** Ablage-Vorschau: senkrechte Marke am Schlag (beat < 0 = aus). */
    void setDropMarker (double beat)             { if (beat != dropMarker) { dropMarker = beat; repaint(); } }
    void paintOverChildren (juce::Graphics&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void updateButtons();
    void applyTempo (double bpm);
    void showGridMenu();
    void showAnalysisSettings();
    void quantize();
    void toKey();

    HummingbirdProcessor& processor;
    Animal animal;
    Button record { "cb.rec.record", Button::Style::record }, play, countIn, metronome;
    TempoButton bpm;
    Field grid { Field::Style::filled };
    Button quantizeButton { "cb.rec.quantize" }, toKeyButton { "cb.rec.toKey" }, findKeyButton { "cb.rec.findKey" };
    DawButton daw;
    Button analysis;
    std::unique_ptr<PianoRoll> roll;
    std::unique_ptr<ChordEditor> chordEditor;
    std::unique_ptr<DrumLanes> lanes;

    juce::Rectangle<int> toolbarCard, editorCard, sideCard, dividers[2];
    double gridBeats = 0.25, time = 0.0;
    size_t lastNoteCount = 0;
    bool lastPreview = false, lastRec = false, fitPending = true;
    double dropMarker = -1.0;
};
}
