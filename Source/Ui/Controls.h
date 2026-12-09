#pragma once

/*
    Critter Band: Bedienelemente im flachen Look (HANDOFF §3, §4). Alle zeichnen sich selbst; die Tierfarbe (Tinte,
    Akzent, Zartton) bekommen sie über setAnimal().
*/

#include <juce_audio_processors/juce_audio_processors.h>
#include "Critter.h"
#include "PbI18n.h"

namespace cb
{
//==============================================================================
/** Schrift Manrope für alle JUCE-Bauteile (Tooltips, Textfeld, Meldungen) und flache Tooltips. */
class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    /** Farben neu setzen (nach Hell/Dunkel-Wechsel, theme::apply). */
    void refreshColours();
    juce::Typeface::Ptr getTypefaceForFont (const juce::Font&) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
    void fillTextEditorBackground (juce::Graphics&, int, int, juce::TextEditor&) override {}
    void drawTextEditorOutline (juce::Graphics&, int, int, juce::TextEditor&) override {}
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isScrollbarVertical,
                        int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown) override;
};

//==============================================================================
/** Basis: Hover/Gedrückt, Klick, Tooltip, Tierfarbe. */
class Clickable : public juce::Component,
                  public juce::SettableTooltipClient
{
public:
    Clickable();
    std::function<void()> onClick;
    void setAnimal (Animal a)                    { animal = a; repaint(); }
    Animal getAnimal() const noexcept            { return animal; }
    /** Tooltip über einen Wörterbuch-Schlüssel (schaltet mit der Sprache um). */
    void setTooltipKey (const juce::String& key) { tooltipKey = key; }
    juce::String getTooltip() override           { return tooltipKey.isNotEmpty() ? pb::tr (tooltipKey) : SettableTooltipClient::getTooltip(); }

    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void enablementChanged() override            { repaint(); }

protected:
    bool hover = false, down = false;
    Animal animal = Animal::hummingbird;
    juce::String tooltipKey;
};

//==============================================================================
/** Taste: Text (Schlüssel oder fester Text) und/oder Icon. */
class Button : public Clickable
{
public:
    enum class Style { key, ink, record, ghost, soft };
    Button() = default;
    explicit Button (const juce::String& textKey, Style s = Style::key) : key (textKey), style (s) {}

    void setTextKey (const juce::String& k)      { key = k; text = {}; repaint(); }
    void setText (const juce::String& t)         { text = t; key = {}; repaint(); }
    juce::String getText() const                 { return text.isNotEmpty() ? text : key.isNotEmpty() ? pb::tr (key) : juce::String(); }
    void setStyle (Style s)                      { style = s; repaint(); }
    void setIcon (Icon i, juce::Colour c = colour::keyText, float size = 15.0f) { icon = i; hasIcon = true; iconColour = c; iconSize = size; repaint(); }
    void setIconColour (juce::Colour c)          { iconColour = c; repaint(); }
    void setFontSize (float s)                   { fontSize = s; repaint(); }
    /** Eingerastet (z.B. Metronom an): zarter Tierton als Hintergrund. */
    void setLatched (bool l)                     { if (latched != l) { latched = l; repaint(); } }
    bool isLatched() const noexcept              { return latched; }
    /** Eigenes Zeichnen des Inhalts (Icon-Spalte, Bienen-Icon ...). */
    std::function<void (juce::Graphics&, juce::Rectangle<float> iconArea)> drawExtra;
    float extraWidth = 0.0f;
    /** Zusätzlicher Inhalt über der Taste (z.B. Name + Fortschrittspunkte). */
    std::function<void (juce::Graphics&, juce::Rectangle<float>)> overlay;
    /** Drehendes Icon (Suche läuft). */
    float iconRotation = 0.0f;

    void paint (juce::Graphics&) override;

private:
    juce::String key, text;
    Style style = Style::key;
    Icon icon = Icon::plus;
    bool hasIcon = false, latched = false;
    juce::Colour iconColour { colour::keyText };
    float iconSize = 15.0f, fontSize = 12.5f;
};

//==============================================================================
/** Schalter 42 x 24 (klein 38 x 22) mit Beschriftung rechts (13/700). */
class Toggle : public Clickable
{
public:
    Toggle (const juce::String& labelKey = {}, bool small = false);
    void setValue (bool v, bool notify = false);
    bool getValue() const noexcept               { return value; }
    void setLabelKey (const juce::String& k)     { labelKey = k; repaint(); }
    std::function<void (bool)> onChange;
    /** an Parameter binden (Bool-Parameter). */
    void attach (juce::RangedAudioParameter&);

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::String labelKey;
    bool value = false, small = false;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

//==============================================================================
/** Segmentleiste: Spur #F1F2F4, aktives Segment in der Tinte, übrige #5B6068. Optional Punkte vor dem Text. */
class Segmented : public Clickable
{
public:
    explicit Segmented (juce::StringArray textKeys = {});
    void setOptions (juce::StringArray textKeys) { keys = std::move (textKeys); repaint(); }
    void setSelected (int index, bool notify = false);
    int getSelected() const noexcept             { return selected; }
    void setDots (std::vector<juce::Colour> d)   { dots = std::move (d); repaint(); }
    void setStyle (float radius, float inset, float fontSize) { trackRadius = radius; padding = inset; textSize = fontSize; repaint(); }
    /** Feste Breiten je Segment (sonst gleich breit). */
    void setWidths (std::vector<float> w)        { widths = std::move (w); repaint(); }
    std::function<void (int)> onChange;
    void attach (juce::RangedAudioParameter&);

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> segment (int i) const;
    int segmentAt (juce::Point<float>) const;
    juce::StringArray keys;
    std::vector<juce::Colour> dots;
    std::vector<float> widths;
    int selected = 0, hoverIndex = -1;
    float trackRadius = 8.0f, padding = 3.0f, textSize = 12.5f;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

//==============================================================================
/** Flacher Drehregler: Titel 12/700 oben, Bogen -135..+135 (Spur #E3E6EA, Wert in der Akzentfarbe, 3 px),
    weiße Kappe mit dunklem Zeiger, Wert 13/700 unten. Ziehen hoch/runter, Doppelklick = Standard. */
class Knob : public juce::Slider
{
public:
    explicit Knob (const juce::String& titleKey);
    void setAnimal (Animal a)                    { animal = a; repaint(); }
    std::function<juce::String (double)> format;
    void attach (juce::AudioProcessorValueTreeState&, const juce::String& paramId);
    void paint (juce::Graphics&) override;

private:
    juce::String titleKey;
    Animal animal = Animal::hummingbird;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

//==============================================================================
/** "− Wert +": Knöpfe ohne Rahmen, dazwischen der Wert auf #F4F5F7. */
class Stepper : public juce::Component
{
public:
    Stepper();
    void setText (const juce::String& t)         { value = t; repaint(); }
    std::function<void (int delta)> onStep;
    void setValueWidth (float w)                 { valueWidth = w; resized(); }
    void paint (juce::Graphics&) override;
    void resized() override;
    /** an einen Int-Parameter binden; format macht den Text. */
    void attach (juce::RangedAudioParameter&, int minimum, int maximum, std::function<juce::String (int)> format);

private:
    Button minus, plus;
    juce::String value;
    float valueWidth = 60.0f;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

//==============================================================================
/** Auswahlfeld: Wert + Chevron (weiß mit Rand, oder als Feld #F4F5F7 mit kleinem Label davor). */
class Field : public Clickable
{
public:
    enum class Style { outlined, filled };
    explicit Field (Style s = Style::outlined) : style (s) {}
    void setText (const juce::String& t)         { value = t; repaint(); }
    void setLabelKey (const juce::String& k)     { labelKey = k; repaint(); }
    void setOpen (bool o)                        { open = o; repaint(); }
    void setDot (juce::Colour c)                 { dot = c; hasDot = true; repaint(); }
    void paint (juce::Graphics&) override;

private:
    Style style;
    juce::String value, labelKey;
    bool open = false, hasDot = false;
    juce::Colour dot;
};

//==============================================================================
/** Ebene für Popover: liegt über dem ganzen Fenster, ein Klick daneben schließt. Immer nur ein Popover offen. */
class PopoverLayer : public juce::Component
{
public:
    PopoverLayer();
    /** Popover zeigen; anchor = Bereich in Ebenen-Koordinaten. below = unter dem Anker (sonst darüber),
        alignRight = rechtsbündig. gap = Abstand zum Anker. */
    void show (std::unique_ptr<juce::Component> content, juce::Rectangle<int> anchor, bool below, bool alignRight, int gap = 6,
               std::function<void()> onClose = {});
    void close();
    bool isShowing (const juce::Component* content) const noexcept { return current.get() == content && content != nullptr; }
    juce::Component* getContent() const noexcept { return current.get(); }
    /** Wird beim Schließen zuerst aufgerufen (z.B. getippten Wert übernehmen); gilt nur für das aktuelle Popover. */
    std::function<void()> beforeClose;

    /** Ebene zu einer Komponente (sucht die Fenster-Wurzel). */
    static PopoverLayer* find (juce::Component&);

    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void paint (juce::Graphics&) override;

private:
    std::unique_ptr<juce::Component> current;
    std::function<void()> closeCallback;
};

/** Fenster-Wurzel kennt ihre Popover-Ebene. */
struct PopoverRoot
{
    virtual ~PopoverRoot() = default;
    virtual PopoverLayer& popoverLayer() = 0;
};

/** Popover-Inhalt mit weißer Fläche, Rand und Schatten (Padding 10). */
class PopoverPanel : public juce::Component
{
public:
    static constexpr int shadowMargin = 18;   // Platz für den Schatten rund um die Fläche
    juce::Rectangle<float> panelArea() const { return getLocalBounds().toFloat().reduced ((float) shadowMargin); }
    juce::Rectangle<int> contentArea() const { return getLocalBounds().reduced (shadowMargin + 10); }
    void paint (juce::Graphics& g) override  { drawPopover (g, panelArea()); }
};

//==============================================================================
/** Klavier-Popover für den Grundton: eine Oktave, 7 weiße und 5 schwarze Tasten, beschriftet; Töne der Tonart mit Punkt,
    gewählte Taste in der Tinte (Bee: in Gelb). */
class RootPiano : public juce::Component
{
public:
    RootPiano (Animal, int selectedRoot, int keyRoot, int keyScale, bool large = true);
    std::function<void (int)> onPick;
    /** Bee-Editor: Töne außerhalb der Tonart deaktiviert. */
    bool keyOnly = false;
    /** Gewählte Taste (-1 = keine, bei Mehrfachauswahl verschieden). */
    void setSelected (int r)                     { selected = r; repaint(); }
    void setKey (int root, int scale)            { keyRoot = root; keyScale = scale; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hoverKey = -1; repaint(); }

private:
    int keyAt (juce::Point<float>) const;
    juce::Rectangle<float> whiteKey (int i) const;
    juce::Rectangle<float> blackKey (int i) const;
    Animal animal;
    int selected, keyRoot, keyScale, hoverKey = -1;
    bool large;
};

/** Grundton-Auswahl: Feld mit Wert + Chevron, öffnet das Klavier-Popover; schreibt den Parameter "root". */
class RootPicker : public Field
{
public:
    RootPicker();
    void attach (juce::AudioProcessorValueTreeState&);
    void refresh();
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::AudioProcessorValueTreeState* state = nullptr;
    std::unique_ptr<juce::ParameterAttachment> rootAttachment, scaleAttachment;
};

/** Tonleiter-Auswahl: Dropdown mit den 10 Tonleitern, Haken an der gewählten. */
class ScalePicker : public Field
{
public:
    ScalePicker();
    void attach (juce::AudioProcessorValueTreeState&);
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::AudioProcessorValueTreeState* state = nullptr;
    std::unique_ptr<juce::ParameterAttachment> attachment;
};

/** Liste im Popover (Tonleitern, Raster, Geräte ...): Zeilen 30 hoch, gewählte mit Zartton und Haken. */
class ListPopover : public PopoverPanel
{
public:
    ListPopover (Animal, juce::StringArray items, int selected, int width, std::function<void (int)> onPick);
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override { hoverRow = -1; repaint(); }

private:
    int rowAt (juce::Point<float>) const;
    Animal animal;
    juce::StringArray items;
    int selected, hoverRow = -1;
    std::function<void (int)> pick;
};

//==============================================================================
/** Name einer Tonart, z.B. "C-Dur", "A Dorisch", "C Major". */
juce::String keyName (int root, int scale);
juce::String scaleName (int scale);
/** Akkordname wie im Entwurf: "Am", "H°", "C+", "Gmaj7", "Hm7♭5". */
juce::String chordName (int rootPc, int type);
/** Name einer Akkord-Art (0..11) für Auswahlfelder: "Dur", "Moll", "Vermindert" ... */
juce::String chordTypeLabel (int type);
}
