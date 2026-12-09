#pragma once

/*
    Critter Band: Farben, Schrift und Zeichen-Bausteine des flachen, hellen Looks (Design-Handoff "Critter Band",
    tokens.json). Alle Maße in Design-Pixeln (Fenster 1060 x 720, wird als Ganzes skaliert).

    Drei Tiere mit je eigener Rolle und dezentem Farbakzent:
      0 Hummingbird  Lead / Melodie   (Kanal 1)
      1 Bee          Akkorde          (Kanal 2)
      2 Frog         Drums            (Kanal 10)
*/

#include <juce_gui_basics/juce_gui_basics.h>

namespace cb
{
//==============================================================================
/** Farben der Oberfläche. Hell sind es die Werte des Entwurfs; theme::apply (true) setzt die dunklen Werte
    (Faderhaus-App dunkel: Inhalt #1C1D1F, Karten #27292C, Text #E6E8EB, Beschriftung #ABAEB4). Nur auf dem
    Message-Thread ändern, danach alles neu zeichnen. */
namespace colour
{
    inline juce::Colour text        { 0xff16181b };
    inline juce::Colour keyText     { 0xff2a2e35 };
    inline juce::Colour muted       { 0xff5b6068 };
    inline juce::Colour muted2      { 0xff6b7280 };
    inline juce::Colour card        { 0xffffffff };
    inline juce::Colour cardBorder  { 0xffeceef1 };
    inline juce::Colour track       { 0xfff1f2f4 };
    inline juce::Colour field       { 0xfff4f5f7 };
    inline juce::Colour keyBorder   { 0xffe3e6ea };
    inline juce::Colour keyHover    { 0xfff7f8fa };
    inline juce::Colour keyHoverBorder { 0xffd5d9de };
    inline juce::Colour toggleOff   { 0xffd5d9de };
    inline juce::Colour volOff      { 0xffe3e6ea };
    inline juce::Colour focusRing   { 0xff9aa3ae };
    inline juce::Colour record      { 0xffe5445f };
    inline juce::Colour live        { 0xff0fbf95 };
    inline juce::Colour newText     { 0xff0b7a5e };
    inline juce::Colour newBg       { 0xffe2f6ef };
    inline juce::Colour melodyNote  { 0xff4c9bea };
    inline juce::Colour melodyActive{ 0xff86bdf4 };
    inline juce::Colour chordNote   { 0xfff6c54e };
    inline juce::Colour chordActive { 0xffffd978 };
    inline juce::Colour blackKey    { 0xff2a2e35 };
    inline juce::Colour playhead    { 0xffe5445f };
    inline juce::Colour ledOff      { 0xffa3a7ad };
    inline juce::Colour padBg       { 0xff1f2328 };
    inline juce::Colour padLedOff   { 0xff454b54 };
    inline juce::Colour kick        { 0xffe5445f };
    inline juce::Colour snare       { 0xff1e88e5 };
    inline juce::Colour hihat       { 0xffe0a526 };
    inline juce::Colour bumblebee   { 0xff33c8a8 };
    // dunkler als im Entwurf, damit kleine Texte WCAG AA (4,5:1) erreichen
    inline juce::Colour stripText   { 0xff6e6140 };   // "AKKORD", "Generieren" auf #FBF8F0 (Entwurf #8A7A4E: 4,0:1)
    inline juce::Colour blackKeyOff { 0xffa3a9b2 };   // Tasten außerhalb der Tonart auf #2A2E35 (Entwurf #8C939C: 4,4:1)
    // nur für den dunklen Modus neu (hell: wie bisher fest im Code)
    inline juce::Colour page        { 0xfff3f6fa };   // Fensterhintergrund außerhalb der Karten
    inline juce::Colour shadow      { 0xff101828 };   // Schattenfarbe (Deckkraft setzt der Aufrufer)
    inline juce::Colour scrollThumb { 0xffc9cdd3 };
    inline juce::Colour selectedSoft{ 0xffdcebfb };   // gewählte Taste/Zeile (Hummingbird)
    inline juce::Colour selectedBee { 0xfffce3a0 };   // gewählte Taste/Zeile (Bee)
    inline juce::Colour ink         { 0xff16181b };   // dunkle Flächen (Akkord-Box, Vorschau), in beiden Modi dunkel
}

//==============================================================================
/** Hell / Dunkel (Einstellung "Darstellung": System, Hell, Dunkel; ds::Theme entscheidet, der Editor ruft apply). */
namespace theme
{
    bool isDark() noexcept;
    /** Setzt alle colour::* und die Tier-Stile auf hell oder dunkel. */
    void apply (bool dark);
    /** Farbe je nach Modus (für Stellen mit eigener Farbe). */
    inline juce::Colour pick (juce::Colour light, juce::Colour dark) { return isDark() ? dark : light; }
    /** Beim Anlegen festgehaltene Textfarbe (colour::text, keyText, muted, muted2 aus hell oder dunkel) auf den
        aktuellen Modus umsetzen; andere Farben bleiben. Für Icon-Farben, die Knöpfe beim Aufbau bekommen. */
    juce::Colour live (juce::Colour captured);
}

//==============================================================================
enum class Animal { hummingbird = 0, bee = 1, frog = 2 };
constexpr int numAnimals = 3;

struct AnimalStyle
{
    juce::Colour accent, ink, soft, pageBg;
    const char* nameKey;     // "Hummingbird" / "Bee" / "Frog" (Eigennamen, beide Sprachen gleich)
};

const AnimalStyle& style (Animal);
inline const AnimalStyle& style (int a)   { return style ((Animal) juce::jlimit (0, 2, a)); }

/** Akkord-Qualität (Bee): Farbe, Hell, Körper. 0 Dur, 1 Moll, 2 Vermindert. */
struct QualityStyle { juce::Colour c, light, body; };
const QualityStyle& qualityStyle (int quality);

//==============================================================================
enum class Weight { medium = 500, semiBold = 600, bold = 700, extraBold = 800 };
juce::Font font (float sizePx, Weight = Weight::bold);
/** Manrope mit tabellarischen Ziffern (Zahlen springen nicht). */
juce::Font numberFont (float sizePx, Weight = Weight::bold);

//==============================================================================
// Zeichen-Bausteine

/** Karte: weiß, 1 px Rand #ECEEF1, Radius 16, zarter Schatten. */
void drawCard (juce::Graphics&, juce::Rectangle<float>, float radius = 16.0f);
/** Popover: weiß, Rand, Radius 12, Schatten 0 12 32 rgba(16,24,40,.14). */
void drawPopover (juce::Graphics&, juce::Rectangle<float>);
/** Taste (.key): weiß, Rand #E3E6EA, Radius 8; Hover #F7F8FA / #D5D9DE. */
void drawKey (juce::Graphics&, juce::Rectangle<float>, bool hover, bool down, float radius = 8.0f);
/** Schalter (Spur 42 x 24 bzw. 38 x 22): an = Tinte, aus = #D5D9DE, weißer Knopf. */
void drawToggle (juce::Graphics&, juce::Rectangle<float>, bool on, juce::Colour ink, float knobPos = -1.0f);
/** Nummernkreis 24 px in der Akzentfarbe, Ziffer 12/800: weiß, auf hellen Akzenten (Bee, Frog) dunkel für den Kontrast. */
juce::Colour badgeText (juce::Colour accent);
void drawBadge (juce::Graphics&, juce::Rectangle<float>, int number, juce::Colour accent);
/** Kartenkopf: Nummernkreis + Titel 14/700. */
void drawCardHeader (juce::Graphics&, juce::Rectangle<float> cardInner, int number, const juce::String& title, juce::Colour accent);
/** Chevron nach unten (12 px), gedreht um angle (0 = zu, pi = offen). */
void drawChevron (juce::Graphics&, juce::Rectangle<float>, juce::Colour, float angle = 0.0f, float thickness = 1.6f);
/** Chip (Pille #F1F2F4) mit Punkt, Label und fettem Wert, z.B. "• Latenz 22 ms". */
void drawChip (juce::Graphics&, juce::Rectangle<float>, juce::Colour dot, const juce::String& label, const juce::String& value);
/** Live-LED mit Glow. */
void drawLed (juce::Graphics&, juce::Point<float> centre, float diameter, juce::Colour, bool glow);
/** Einfacher weicher Schatten (Rechteck mit Radius, ohne Blur über Inhalt). */
void drawSoftShadow (juce::Graphics&, juce::Rectangle<float>, float radius, float offsetY, float spread, float alpha);

//==============================================================================
// Icons (Linien-Icons wie im Entwurf, 24er-Raster)
enum class Icon { plug, gear, scan, download, play, pause, metronome, countIn, sliders, window, file, minus, plus, check,
                  chevronLeft, chevronRight, up, down, trash, mic };
void drawIcon (juce::Graphics&, Icon, juce::Rectangle<float>, juce::Colour, float strokeWidth = 1.8f);

//==============================================================================
// Tiere

/** Kolibri wie kolibri.svg (viewBox 120 x 90). wingAngle in Grad (Flügelschlag -20 .. +16), tilt in Grad. */
void drawHummingbird (juce::Graphics&, juce::Rectangle<float> box, float wingAngle = 0.0f, float tilt = 0.0f);
/** Kleine Reiter-Icons (einfarbig, wie in der Kopfzeile). */
void drawHummingbirdIcon (juce::Graphics&, juce::Rectangle<float>);
void drawBeeIcon (juce::Graphics&, juce::Rectangle<float>);
void drawFrogIcon (juce::Graphics&, juce::Rectangle<float>);
/** Logo-Tier (Kreis 44 px). */
void drawAnimalLogo (juce::Graphics&, juce::Rectangle<float> circle, Animal);

/** Biene wie biene-dur.svg (viewBox 64 x 52). wingScale 1 .. 0.4 (Summen). */
void drawBee (juce::Graphics&, juce::Rectangle<float> box, juce::Colour body, float wingScale = 1.0f);

//==============================================================================
// Musik-Texte

/** Notenname nach FL-Studio: 60 = C5, 36 = C3; Deutsch H, Englisch B; Vorzeichen ♯. */
juce::String noteName (int midi);
juce::String pitchClassName (int pc);
/** Text mit echtem Minuszeichen für negative Zahlen. */
juce::String signedText (double value, int decimals, bool plusForPositive = true);
juce::String dbText (float db);
}
